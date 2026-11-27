// Runs hr/port/shadow/sun_shadow_lispsm_fit.cpp's lispsm_fit on the cases emu.py wrote: the data region is mapped
// at the emulator's address (the body's lists, polygons and vertex arrays are the case's own), the record's modelled
// fields are read from it, the port runs, the fields are written back over the region before, and the whole region
// is compared bitwise with the engine's after. Prints the paths the engine took (emu.py's mask) over all cases.
// Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/sun_shadow_lispsm_fit/host.cpp
//       hr/port/shadow/sun_shadow_lispsm_fit.cpp hr/port/math/look_at.cpp hr/port/math/mtx44_inverse.cpp -o <scratch>/lf
// Run: <scratch>/lf <cases.bin> [case index: run only that case]
#include <sys/mman.h>

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/sun_shadow_lispsm_fit.h"

using namespace hr::port::shadow;

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x4000;
FILE* f;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, f) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t g_depth = 0;

struct Field {
    size_t off;
    void* p;
    size_t n;
};
std::vector<Field> fields(CascadeFitRecord& r) {
    return {{0x80, &r.body, sizeof(ShadowBody)}, {0x130, &r.same_point_epsilon, 4}, {0x144, &r.near_distance, 4},
            {0x154, &r.far_distance, 4}, {0x158, r.light_view, 48}, {0x188, r.light_proj, 64},
            {0x1c8, r.warp_view, 48}, {0x1f8, r.warp_proj, 64}, {0x238, r.planes_view, 48},
            {0x268, r.planes_proj, 64}, {0x2e8, r.camera_view, 48}, {0x614, &r.fit_type, 1},
            {0x618, r.fit_offset, 8}, {0x620, r.fit_scale, 8}};
}
}  // namespace

namespace hr::port::shadow {
uint32_t graphics_depth_mode() { return g_depth; }
}  // namespace hr::port::shadow

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    uint8_t* data = (uint8_t*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n;
    rd(&n, 4);
    const long only = argc > 2 ? std::atol(argv[2]) : -1;
    std::vector<uint8_t> before(kRegion), after(kRegion);
    uint32_t bad = 0, counts[16] = {};
    for (uint32_t c = 0; c < n; c++) {
        rd(before.data(), kRegion);
        uint32_t w2, cvo, depth, mask;
        float a0, a1;
        rd(&w2, 4), rd(&cvo, 4), rd(&a0, 4), rd(&a1, 4), rd(&depth, 4);
        LispsmFitResidue res;
        float regs[12];
        rd(regs, sizeof regs);
        res.s14 = regs[0], res.s15 = regs[1], res.s25 = regs[4];  // regs[2] / [3]: s16 / s17, overwritten
        res.s26 = regs[5], res.s27 = regs[6], res.s28 = regs[7], res.s29 = regs[8], res.s30 = regs[9];
        res.s31 = regs[10], res.sp_bc = regs[11];
        rd(res.inverse, sizeof res.inverse);
        rd(&mask, 4);
        rd(after.data(), kRegion);
        if (only >= 0 && c != only) continue;
        for (int b = 0; b < 16; b++) counts[b] += (mask >> b) & 1;
        std::memcpy(data, before.data(), kRegion);
        CascadeFitRecord r;
        for (const Field& fl : fields(r)) std::memcpy(fl.p, data + fl.off, fl.n);
        float cv[12];
        std::memcpy(cv, data + cvo, sizeof cv);
        int32_t x3[2];
        std::memcpy(x3, data + 0x3100, sizeof x3);
        g_depth = depth;
        lispsm_fit(r, cvo == 0x2e8 ? r.camera_view : cv, w2, x3, a0, a1, graphics_depth_mode(), res);
        for (const Field& fl : fields(r)) std::memcpy(data + fl.off, fl.p, fl.n);
        if (std::memcmp(data, after.data(), kRegion)) {
            if (bad++ < 6) {
                std::printf("case %u (w2 %u, mask %#x) differs:", c, w2, mask);
                for (size_t i = 0; i < kRegion; i += 4) {
                    uint32_t a, e;
                    std::memcpy(&a, data + i, 4), std::memcpy(&e, &after[i], 4);
                    if (a != e) std::printf(" +%zx %08x/%08x", i, a, e);
                }
                std::printf("\n");
            }
        }
    }
    std::printf("lispsm fit %u cases, %u differ; paths:", n, bad);
    for (int b = 0; b < 15; b++) std::printf(" %u", counts[b]);
    std::printf("\n");
    return bad != 0;
}
