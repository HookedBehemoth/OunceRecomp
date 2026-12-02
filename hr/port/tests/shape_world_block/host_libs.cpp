// The libs/ variant of shape_world_block_write: runs nn::g3d::ShapeObj::CalculateShape (libs/src/g3d/
// g3d_ShapeObj.cpp) on the cases emu.py wrote and compares the eight shape block regions and the map / flush log
// with the engine's. The ShapeObj and its resource are the engine's layouts built from the case's values. Everything
// is copied, nothing computed: the comparison is exact.
// Build and run: LIBS=1 hr/port/tests/run.sh shape_world_block [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/tests/libs_compare.h"
#include "nn/g3d/g3d_ShapeObj.h"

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
    constexpr int kNS = 8;
    g_reg.resize(kNS * kRsz);
    uint32_t n = 0, bad = 0;
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        uint8_t enabled, flags, perView, stride, view, skin, recFlags[kNS], staging[0xc0];
        uint32_t copy, unused;
        uint64_t size;
        float mtx[16];
        rd(&enabled, 1); rd(&flags, 1); rd(&perView, 1); rd(&stride, 1); rd(&view, 1); rd(&copy, 4); rd(&unused, 4);
        rd(&skin, 1); rd(&size, 8); rd(recFlags, sizeof recFlags); rd(mtx, sizeof mtx); rd(staging, sizeof staging);
        rd(g_reg.data(), g_reg.size());
        std::vector<uint8_t> want(g_reg.size());
        rd(want.data(), want.size());
        const std::vector<LogEntry> wantLog = ReadLog();

        nn::g3d::ResShape res;
        res.vertexSkinCount = skin;
        nn::gfx::Buffer slots[kNS];
        for (int s = 0; s < kNS; s++) slots[s] = MakeBuffer(recFlags[s], kNvn0 + s);
        // The engine's ShapeObj: +0x00 the resource, +0x08 the flags, +0x0d per view, +0x0e enabled, +0x0f the view
        // count, +0x20 the shape blocks, +0x50 the user area and +0x58 its size.
        nn::g3d::ShapeObj shape;
        Poke(&shape, 0x00, static_cast<const nn::g3d::ResShape*>(&res));
        Poke(&shape, 0x08, static_cast<uint32_t>(flags));
        Poke(&shape, 0x0d, perView);
        Poke(&shape, 0x0e, enabled);
        Poke(&shape, 0x0f, stride);
        Poke(&shape, 0x20, static_cast<nn::gfx::Buffer*>(slots));
        Poke(&shape, 0x50, static_cast<const void*>(staging));
        Poke(&shape, 0x58, size);
        nn::util::MatrixColumnMajor4x3f world;
        std::memcpy(&world, mtx, sizeof world);

        g_log.clear();
        shape.CalculateShape(view, world, copy);
        if (g_reg != want || g_log != wantLog) {
            if (bad++ < 10) std::printf("case %u differs (log %zu / %zu)\n", ci, g_log.size(), wantLog.size());
        }
    }
    libs_compare::summary(n, bad, 0);
    return bad != 0;
}
