// gsys::SetModelWorldMatrixFull (with gsys::RefreshRingCopies, libs/src/gsys/gsys_ModelUnit.cpp) against the engine's
// model_world_matrix_set_full (emu.py): the world matrix and spheres, the instance's words, every ring block and the
// order of the flushed slots. The instance's words and flushes are exact; the floats within a relative 1e-4 of the sum
// of the terms' sizes (the engine fuses its products). The engine flushes a copy once per other copy it reads.
// Build and run: LIBS=1 hr/port/tests/run.sh world_matrix [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_ModelInstance.h"

namespace {
constexpr int kBlock = 0x200, kSlots = 9;
FILE* f;
void rd(void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
uint8_t g_data[kBlock * kSlots], g_want[kBlock * kSlots];
std::vector<uint32_t> g_flushes;
}  // namespace

namespace gsys {
u32 GetMemoryPoolFlags(const agl::detail::MemoryPool& pool) { return pool.GetNvnFlags(); }
void FlushMappedRange(const agl::detail::MemoryPool&, u64 offset, u64) { g_flushes.push_back((uint32_t)(offset / kBlock)); }
void InvalidateMappedRange(const agl::detail::MemoryPool&, u64, u64) {}
}

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, inexact = 0, refreshed = 0;
    nn::g3d::ShapeMemberTable tab;
    rd(tab.offset, sizeof tab.offset);
    agl::detail::MemoryPool pool;
    pool.InitializeMapped(nullptr, nvn::MemoryPoolFlags_CpuCached);
    agl::UniformBlock block;
    block.SetSize(0x180), block.SetElementCount(1), block.SetCpuAddress(g_data), block.SetMemoryPool(&pool);
    for (uint32_t c = 0; c < n; c++) {
        gsys::ModelInstance inst;
        float radius, center[3], mtx[12], keep[4], world[12] = {}, spheres[64] = {};
        rd(inst.matrix.m, 48), rd(&inst.scale, 12), rd(&radius, 4), rd(center, 12), rd(mtx, 48), rd(keep, 16);
        inst.flags = get<uint16_t>(), inst.index = get<uint16_t>(), inst.ring = get<uint16_t>();
        const uint32_t arg = get<uint32_t>();
        inst.outdated = get<uint64_t>();
        const bool hasWorld = get<uint8_t>(), flushed = get<uint8_t>();
        rd(g_data, sizeof g_data);
        inst.pUniformBlock = &block, inst.pWorldMatrix = hasWorld ? world : nullptr, inst.pWorldSphere = keep;
        inst.pConditionalBlock = reinterpret_cast<gsys::InstanceConditionalBlock*>(spheres);
        g_flushes.clear();
        gsys::SetModelWorldMatrixFull(radius, inst, center, mtx, arg, tab);

        float wantWorld[12], wantSpheres[64];
        rd(wantWorld, 48), rd(wantSpheres, 256);
        const char* what = "";
        bool ok = true;
        auto check = [&](bool b, const char* w) { if (!b && ok) ok = false, what = w; };
        auto near = [&](const void* a, const void* b) {
            float x, y;
            std::memcpy(&x, a, 4), std::memcpy(&y, b, 4);
            if (std::memcmp(a, b, 4) == 0) return true;
            inexact++;
            return std::fabs(x - y) < 1e-4f;   // (terms up to 5 * 4 * 2 each)
        };
        for (int i = 0; i < 12; i++) check(near(&world[i], &wantWorld[i]), "world");
        for (int i = 0; i < 64; i++) check(near(&spheres[i], &wantSpheres[i]), "spheres");
        const uint64_t dirty = get<uint64_t>();
        check(inst.outdated == dirty, "dirty");
        check(inst.flags == get<uint16_t>(), "flags");
        check(inst.ring == get<uint16_t>(), "ring");
        rd(g_want, sizeof g_want);
        for (size_t i = 0; i < sizeof g_want; i += 4)
            if (std::memcmp(g_data + i, g_want + i, 4) != 0) {
                const uint32_t o = (uint32_t)(i % kBlock);
                const bool computed = (o - tab.offset[0] < 0x30) || (o - tab.offset[7] < 0xc);
                check(computed && near(g_data + i, g_want + i), "blocks");
            }
        std::vector<uint32_t> flushes(get<uint32_t>());
        for (auto& x : flushes) x = get<uint32_t>();
        check(!flushed ? flushes.empty() : flushes == g_flushes, "flushes");
        refreshed += g_flushes.size() > 3;
        if (!ok && bad++ < 10) std::printf("case %u: %s differs\n", c, what);
    }
    std::printf("%u cases, %u differ\nbitwise: %u floats not equal; %u refreshes\n", n, bad, inexact, refreshed);
    return bad != 0;
}
