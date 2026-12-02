// The libs/ variant of host.cpp: runs nn::g3d::MaterialObj::CalculateMaterial(bufferIndex) (libs/src/g3d/
// g3d_MaterialObj.cpp, with ResShaderParam's plain copy) on the cases emu.py wrote and compares with the engine's
// ubo_material_copy_write: the dirty state's masks, flags and copy bits, the four mapped buffers' bytes and the
// map / flush log. The material, its shading resource and parameter table are the engine's layouts built from the
// case's values. The cases carry no converters, so every value is copied: the comparison is exact.
// Build and run: LIBS=1 hr/port/tests/run.sh material_copy_write [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/g3d/g3d_MaterialObj.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr int kNB = 4, kDsz = 0x400;
constexpr uint64_t kNvn0 = 0x5000;

struct LogEntry {
    uint32_t kind;
    uint64_t a, b, c;
    bool operator==(const LogEntry&) const = default;
};
std::vector<LogEntry> g_log;
uint8_t g_dst[kNB * kDsz];

uint64_t Id(void* pHandle) { return reinterpret_cast<uintptr_t>(pHandle); }

template <typename T>
void Poke(void* pObject, size_t offset, const T& value) {
    std::memcpy(static_cast<uint8_t*>(pObject) + offset, &value, sizeof value);
}

nn::gfx::Buffer MakeBuffer(uint8_t flags, uint64_t nvn) {
    nn::gfx::Buffer b;
    Poke(&b, 1, flags);
    Poke(&b, 8, nvn);
    return b;
}

}  // namespace

namespace nn::gfx::detail {
void* MapBufferHandle(void* pHandle) {
    g_log.push_back({0, Id(pHandle), 0, 0});
    if (Id(pHandle) - kNvn0 >= (uint64_t)kNB) std::abort();
    return g_dst + kDsz * (Id(pHandle) - kNvn0);
}
void FlushBufferHandle(void* pHandle, isize offset, usize size) { g_log.push_back({1, Id(pHandle), (uint64_t)offset, size}); }
void InvalidateBufferHandle(void*, isize, usize) { std::abort(); }
}  // namespace nn::gfx::detail

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    uint32_t n = 0, bad = 0;
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        uint32_t copy, nparams;
        uint64_t block_size;
        int32_t copy_count, words, unk18;
        uint8_t flags, copy_dirty, table_null, x_null;
        uint16_t always;
        rd(&copy, 4); rd(&block_size, 8); rd(&copy_count, 4); rd(&words, 4); rd(&unk18, 4); rd(&flags, 1);
        rd(&copy_dirty, 1); rd(&always, 2); rd(&nparams, 4); rd(&table_null, 1); rd(&x_null, 1);
        uint32_t shared[4], copies[32], smask[2];
        rd(shared, sizeof shared); rd(copies, sizeof copies); rd(smask, sizeof smask);
        std::vector<int32_t> offs(64);
        std::vector<nn::g3d::ResShaderParam> params(64);
        for (uint32_t i = 0; i < 64; i++) {
            uint16_t vo;
            uint8_t t;
            rd(&offs[i], 4); rd(&vo, 2); rd(&t, 1);
            params[i].SetOffset(vo);
            params[i].SetType(static_cast<nn::g3d::ResShaderParam::Type>(t));
        }
        uint8_t vals[kDsz], bflags[kNB];
        rd(vals, sizeof vals); rd(bflags, sizeof bflags); rd(g_dst, sizeof g_dst);
        uint32_t e_shared[4], e_copies[32];
        uint8_t e_fl[2], e_dst[kNB * kDsz];
        rd(e_shared, sizeof e_shared); rd(e_copies, sizeof e_copies); rd(e_fl, 2); rd(e_dst, sizeof e_dst);
        uint32_t nlog;
        rd(&nlog, 4);
        std::vector<LogEntry> e_log(nlog);
        for (auto& e : e_log) { rd(&e.kind, 4); rd(&e.a, 8); rd(&e.b, 8); rd(&e.c, 8); }

        nn::g3d::ResShaderParamTable table;
        table.Initialize(params.data(), static_cast<u16>(nparams));
        const nn::g3d::ResShaderParamTable* pTable = x_null ? nullptr : &table;
        nn::g3d::ResMaterial res;
        res.Initialize(table_null ? nullptr : &pTable, offs.data(), smask, always);
        nn::gfx::Buffer bufs[kNB];
        for (int k = 0; k < kNB; k++) bufs[k] = MakeBuffer(bflags[k], kNvn0 + k);

        // The engine's MaterialObj: +0x00 the shading, +0x10 the dirty state, +0x40 the buffers, +0x48 the values,
        // +0x60 the block size, +0x68 the converters' user pointer.
        nn::g3d::MaterialObj mat;
        Poke(&mat, 0x00, &res);
        nn::g3d::MaterialDirtyState dirty;
        dirty.pSharedMask = shared;
        dirty.pCopyMasks = copies;
        dirty.copyCount = copy_count;
        dirty.wordCount = words;
        dirty.activeCount = unk18;
        dirty.flags = flags;
        dirty.copyDirtyMask = copy_dirty;
        Poke(&mat, 0x10, dirty);
        Poke(&mat, 0x40, static_cast<const nn::gfx::Buffer*>(bufs));
        Poke(&mat, 0x48, static_cast<uint8_t*>(vals));
        Poke(&mat, 0x60, block_size);
        Poke(&mat, 0x68, reinterpret_cast<const void*>(uintptr_t{0x1234}));
        g_log.clear();
        mat.CalculateMaterial(static_cast<s32>(copy));

        nn::g3d::MaterialDirtyState after;
        std::memcpy(&after, reinterpret_cast<const uint8_t*>(&mat) + 0x10, sizeof after);
        const bool ok = !std::memcmp(shared, e_shared, sizeof shared) && !std::memcmp(copies, e_copies, sizeof copies) &&
                        after.flags == e_fl[0] && after.copyDirtyMask == e_fl[1] &&
                        !std::memcmp(g_dst, e_dst, sizeof g_dst) && g_log == e_log;
        if (!ok && bad++ < 10) {
            std::printf("case %u differs (copy %u, params %u, masks %d, flags %d, dst %d, log %zu / %zu)\n", ci, copy,
                        nparams, !std::memcmp(copies, e_copies, sizeof copies),
                        after.flags == e_fl[0] && after.copyDirtyMask == e_fl[1], !std::memcmp(g_dst, e_dst, sizeof g_dst),
                        g_log.size(), e_log.size());
        }
    }
    libs_compare::summary(n, bad, 0);
    return bad != 0;
}
