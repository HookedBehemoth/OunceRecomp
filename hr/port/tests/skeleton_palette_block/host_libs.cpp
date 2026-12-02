// The libs/ variant of the skeleton's matrix palette block write: runs nn::g3d::SkeletonObj::CalculateMtxBlock
// (libs/src/g3d/g3d_SkeletonObj.cpp, with nn::util::MatrixMultiply / MatrixConvert) on the cases emu.py wrote and
// compares the three copies' regions (word for word, floats within libs_compare's tolerance: the engine fuses the
// products) and the map / flush log with the engine's.
// Build and run: LIBS=1 hr/port/tests/run.sh skeleton_palette_block [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/tests/libs_compare.h"
#include "nn/g3d/g3d_SkeletonObj.h"

namespace {

constexpr int kRsz = 0x400;
constexpr uint64_t kNvn0 = 0x1000;

struct LogEntry {
    uint32_t kind;
    uint64_t nvn, off, size;
    bool operator==(const LogEntry&) const = default;
};
std::vector<LogEntry> g_log;
std::vector<uint8_t> g_reg;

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

FILE* g_in;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, g_in) != 1) std::exit(2);
}

std::vector<LogEntry> ReadLog() {
    uint32_t n;
    rd(&n, 4);
    std::vector<LogEntry> log(n);
    for (auto& e : log) { rd(&e.kind, 4); rd(&e.nvn, 8); rd(&e.off, 8); rd(&e.size, 8); }
    return log;
}

}  // namespace

namespace nn::gfx::detail {
void* MapBufferHandle(void* pHandle) {
    g_log.push_back({0, Id(pHandle), 0, 0});
    const uint64_t k = Id(pHandle) - kNvn0;
    if (k * kRsz >= g_reg.size()) std::abort();
    return g_reg.data() + kRsz * k;
}
void FlushBufferHandle(void* pHandle, isize offset, usize size) { g_log.push_back({2, Id(pHandle), (uint64_t)offset, size}); }
void InvalidateBufferHandle(void* pHandle, isize offset, usize size) { g_log.push_back({1, Id(pHandle), (uint64_t)offset, size}); }
}  // namespace nn::gfx::detail

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_in = std::fopen(argv[1], "rb");
    if (!g_in) return 2;
    constexpr int kNC = 3, kNBone = 8, kNEnt = 9;
    g_reg.resize(kNC * kRsz);
    // Values up to 100 in both factors, sums of three products: absolute rounding near 1e-3 where a row cancels.
    libs_compare::absolute = 1e-3f;
    uint32_t n = 0, bad = 0, inexact = 0;
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        uint64_t blockSize;
        uint32_t copy;
        uint16_t smooth, rigid;
        int16_t m2b[kNEnt];
        nn::util::MatrixRowMajor4x3f inv[kNEnt];
        nn::util::MatrixColumnMajor4x3f world[kNBone];
        uint8_t recFlags[kNC];
        rd(&blockSize, 8); rd(&copy, 4); rd(&smooth, 2); rd(&rigid, 2); rd(m2b, sizeof m2b); rd(inv, sizeof inv);
        rd(world, sizeof world); rd(recFlags, sizeof recFlags);
        rd(g_reg.data(), g_reg.size());
        std::vector<uint8_t> want(g_reg.size());
        rd(want.data(), want.size());
        const std::vector<LogEntry> wantLog = ReadLog();

        nn::g3d::ResSkeleton res;
        res.matrixToBone = m2b;
        res.inverseModel = inv;
        res.smoothCount = smooth;
        res.rigidCount = rigid;
        nn::gfx::Buffer bufs[kNC];
        for (int c = 0; c < kNC; c++) bufs[c] = MakeBuffer(recFlags[c], kNvn0 + c);
        nn::g3d::SkeletonObj skel;
        skel.Initialize(&res, world, nullptr, nullptr, bufs, blockSize);

        g_log.clear();
        skel.CalculateMtxBlock(static_cast<s32>(copy));
        std::vector<uint32_t> got(g_reg.size() / 4), exp(g_reg.size() / 4);
        std::memcpy(got.data(), g_reg.data(), g_reg.size());
        std::memcpy(exp.data(), want.data(), want.size());
        const int r = g_log == wantLog ? libs_compare::compare_floats(got, exp) : 2;
        if (r == 1) inexact++;
        if (r == 2 && bad++ < 10) std::printf("case %u differs (smooth %u, rigid %u, log %zu / %zu)\n", ci, smooth, rigid,
                                             g_log.size(), wantLog.size());
    }
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
