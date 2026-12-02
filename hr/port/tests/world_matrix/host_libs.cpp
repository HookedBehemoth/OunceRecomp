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

#include "gsys/gsys_ModelUnit.h"

namespace {
constexpr int kBlock = 0x200, kSlots = 9;
FILE* f;
void rd(void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
uint8_t g_data[kBlock * kSlots], g_want[kBlock * kSlots];
std::vector<uint32_t> g_flushes;
}  // namespace

namespace nn::gfx::detail {
void* MapBufferHandle(void* h) { return g_data + kBlock * (reinterpret_cast<uintptr_t>(h) - 1); }
void FlushBufferHandle(void* h, isize, usize) { g_flushes.push_back((uint32_t)(reinterpret_cast<uintptr_t>(h) - 1)); }
void InvalidateBufferHandle(void*, isize, usize) {}
}  // namespace nn::gfx::detail

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0, inexact = 0, refreshed = 0;
    nn::g3d::ShapeMemberTable tab;
    rd(tab.offset, sizeof tab.offset);
    nn::gfx::Buffer slots[kSlots];
    for (int i = 0; i < kSlots; i++) {
        const uint64_t handle = i + 1;
        std::memset(reinterpret_cast<uint8_t*>(&slots[i]) + 1, 0xff, 1);   // (every flush and map of the buffer)
        std::memcpy(reinterpret_cast<uint8_t*>(&slots[i]) + 8, &handle, 8);
    }
    nn::g3d::RingBuffer ring;
    ring.SetSlots(slots, kSlots);
    for (uint32_t c = 0; c < n; c++) {
        nn::g3d::ShapeInstance inst;
        float radius, center[3], mtx[12], keep[4], world[12] = {}, spheres[64] = {};
        rd(inst.rows, 48), rd(inst.scale, 12), rd(&radius, 4), rd(center, 12), rd(mtx, 48), rd(keep, 16);
        inst.flags = get<uint16_t>(), inst.ringIndex = get<uint16_t>(), inst.ring = get<uint16_t>();
        const uint32_t arg = get<uint32_t>();
        inst.dirty = get<uint64_t>();
        const bool hasWorld = get<uint8_t>(), flushed = get<uint8_t>();
        rd(g_data, sizeof g_data);
        inst.pRingBuffer = &ring, inst.pWorldOut = hasWorld ? world : nullptr, inst.pSphere = keep, inst.pSpheresOut = spheres;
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
        check(inst.dirty == dirty, "dirty");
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
