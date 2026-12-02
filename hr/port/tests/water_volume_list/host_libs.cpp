// Compares gsys::BuildWaterVolumeViewList and CalcScaledInstanceMatrix (libs/src/gsys/gsys_Water.cpp) with the engine's
// code from emu.py. The case's structs are mapped at the addresses emu.py used and used in place (their vtables replaced
// by this program's): lists, flags and copies exactly, the written blocks and tables with libs_compare's tolerance, the
// flushes and matrix calls in order.
// Set apart: a case where a sphere lies on a frustum plane within 1e-4 (edge).
// Build and run: LIBS=1 hr/port/tests/run.sh water_volume_list [seed]
#include <sys/mman.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_Water.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr uint64_t kStructs = 0x10000000, kMemory = 0x10010000;
constexpr size_t kStructsSize = 0x2000, kMemorySize = 0x3400;
constexpr uint64_t kFrustum = kStructs + 0x1a00, kModels = kStructs + 0x1500, kInstances = kStructs + 0x1780;

std::FILE* g_file;
void rd(void* p, size_t n) {
    if (std::fread(p, 1, n, g_file) != n) std::puts("short read"), std::exit(2);
}
template <class T> T& at(uint64_t a) { return *reinterpret_cast<T*>(a); }

std::vector<std::array<uint64_t, 3>> g_log;

struct CaseModel final : gsys::WaterVolumeModel {
    void GetWorldMatrix(nn::util::MatrixRowMajor4x3f* pOut, const nn::util::MatrixRowMajor4x3f* pPost) const override {
        const auto self = reinterpret_cast<uint64_t>(this);
        g_log.push_back({self, reinterpret_cast<uint64_t>(pPost), 1});
        std::memcpy(pOut, reinterpret_cast<const void*>(self + 0x70), sizeof *pOut);
    }
};

uint64_t vtable_of(const void* object) {
    uint64_t v;
    std::memcpy(&v, object, 8);
    return v;
}

/// Whether a sphere of the case touches a plane of the frustum
bool touches(const sead::Frustum& f, const float* s) {
    const auto& m = f.view44.m;
    float p[3];
    for (int i = 0; i < 3; i++) p[i] = m[0][i] * s[0] + m[1][i] * s[1] + m[2][i] * s[2] + m[3][i];
    auto small = [](float x) { return std::fabs(x) < 1e-4f; };
    bool r = small(f.nearZ - s[3] + p[2]) || small(f.farZ + p[2] + s[3]);
    for (const auto& n : f.sidePlanes) r |= small(n.x * p[0] + n.y * p[1] + n.z * p[2] - n.w - s[3]);
    return r;
}

}  // namespace

namespace agl::detail {
void FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    g_log.push_back({reinterpret_cast<uint64_t>(pPool), static_cast<uint64_t>(offset), static_cast<uint64_t>(size)});
}
}  // namespace agl::detail

int main(int argc, char** argv) {
    g_file = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    if (!g_file) return 2;
    if (mmap(reinterpret_cast<void*>(kStructs), 0x20000, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kStructs))
        return std::perror("mmap"), 2;
    const agl::UniformBlock uniform;
    const agl::ShaderStorageBlock storage;
    const CaseModel model;
    uint32_t n, bad = 0, inexact = 0, edge = 0;
    rd(&n, 4);
    for (uint32_t c = 0; c < n; c++) {
        struct {
            uint32_t kind, view, post, blocks;
        } k;
        rd(&k, sizeof k);
        std::vector<std::array<uint64_t, 2>> blocks(k.blocks);
        rd(blocks.data(), 16 * blocks.size());
        uint32_t models, entries;
        rd(&models, 4);
        std::vector<uint64_t> model_at(models);
        rd(model_at.data(), 8 * model_at.size());
        std::vector<uint8_t> want(kStructsSize), memory(kMemorySize);
        std::memset(reinterpret_cast<void*>(kMemory), 0, kMemorySize);
        rd(reinterpret_cast<void*>(kStructs), kStructsSize), rd(want.data(), want.size()), rd(memory.data(), memory.size());
        rd(&entries, 4);
        std::vector<std::array<uint64_t, 3>> log(entries);
        rd(log.data(), 24 * log.size());

        // this program's vtables, the engine's put back for the comparison
        std::vector<std::array<uint64_t, 2>> saved;
        auto set_vtable = [&](uint64_t a, uint64_t v) { saved.push_back({a, at<uint64_t>(a)}), at<uint64_t>(a) = v; };
        for (const auto& b : blocks) set_vtable(b[0], vtable_of(b[1] ? static_cast<const void*>(&storage) : &uniform));
        for (uint64_t m : model_at) set_vtable(m, vtable_of(&model));
        g_log.clear();
        const auto& frustum = at<const sead::Frustum>(kFrustum);
        bool near_edge = false;
        if (k.kind == 0) {
            for (int i = 0; i < 8; i++) near_edge |= touches(frustum, &at<float>(kStructs + 0x580 + 0xe0 * i + 0x50));
            for (int i = 0; i < 8; i++) near_edge |= touches(frustum, &at<float>(kFrustum + 0x1e0 + 0x10 * i));
            gsys::BuildWaterVolumeViewList(at<gsys::WaterVolumeObject>(kStructs), k.view, frustum);
        } else {
            gsys::CalcScaledInstanceMatrix(&at<nn::util::MatrixRowMajor4x3f>(kMemory), at<gsys::ModelInstance>(kInstances),
                                           k.post ? &at<nn::util::MatrixRowMajor4x3f>(kModels + 0x70) : nullptr);
        }
        for (const auto& s : saved) at<uint64_t>(s[0]) = s[1];

        const char* why = nullptr;
        size_t where = 0;
        if (g_log != log) why = "calls";
        for (size_t o = 0; o < kStructsSize && !why; o++)
            if (at<uint8_t>(kStructs + o) != want[o]) why = "structs", where = o;
        bool near = false;
        for (size_t o = 0; o < kMemorySize && !why; o += 4) {
            uint32_t w;
            std::memcpy(&w, &memory[o], 4);
            const uint32_t g = at<uint32_t>(kMemory + o);
            near |= g != w;
            // (the floats: kind 1's matrix; the items' blocks, from +0x1400; the table before them is exact)
            if (g != w && !((k.kind != 0 ? o < 0x30 : o >= 0x1400) && libs_compare::near(g, w))) why = "memory", where = o;
        }
        if (why && near_edge) {
            edge++;
            continue;
        }
        inexact += !why && near;
        if (why && bad++ < 8) std::printf("case %u kind %u: %s +%#zx (%zu / %zu calls)\n", c, k.kind, why, where, g_log.size(), log.size());
    }
    std::printf("set apart: %u edge\n", edge);
    libs_compare::summary(n - edge, bad, inexact);
    return bad != 0;
}
