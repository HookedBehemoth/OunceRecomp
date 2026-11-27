// Runs hr/port/shadow/sun_shadow_record_refit.cpp (with the ported sun_shadow_lispsm_fit and cascade_planes_build) on
// the cases emu.py wrote: the data region is mapped at the emulator's address, the record's modelled fields are read
// from it, the port runs, the fields are written back over the region before, and the whole region is compared
// bitwise with the engine's after.
// Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/sun_shadow_record_refit/host.cpp
//       hr/port/shadow/sun_shadow_record_refit.cpp hr/port/shadow/sun_shadow_lispsm_fit.cpp
//       hr/port/shadow/cascade_planes_build.cpp hr/port/math/look_at.cpp hr/port/math/mtx44_inverse.cpp -o <scratch>/rr
// Run: <scratch>/rr <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/sun_shadow_lispsm_fit.h"
#include "port/shadow/sun_shadow_record_refit.h"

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
            {0x268, r.planes_proj, 64}, {0x2e8, r.camera_view, 48}, {0x490, &r.planes.plane_count, 4},
            {0x494, r.planes.planes, sizeof r.planes.planes}, {0x614, &r.fit_type, 1}, {0x618, r.fit_offset, 8},
            {0x620, r.fit_scale, 8}};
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
    std::vector<uint8_t> before(kRegion), after(kRegion);
    uint32_t bad = 0, fitted = 0;
    for (uint32_t c = 0; c < n; c++) {
        rd(before.data(), kRegion);
        uint32_t args[5], skip[29];
        rd(args, sizeof args);   // w2, the view offset, a0, a1 (sun_shadow_lispsm_fit's; unused here), depth mode
        rd(skip, sizeof skip);   // the residue and the path mask (unused: the refit's fit is type 1)
        rd(after.data(), kRegion);
        std::memcpy(data, before.data(), kRegion);
        CascadeFitRecord r;
        for (const Field& fl : fields(r)) std::memcpy(fl.p, data + fl.off, fl.n);
        fitted += r.fit_type == 1;
        g_depth = args[4];
        sun_shadow_record_refit(r);
        for (const Field& fl : fields(r)) std::memcpy(data + fl.off, fl.p, fl.n);
        if (std::memcmp(data, after.data(), kRegion) && bad++ < 6) {
            std::printf("case %u (fit byte %u) differs:", c, before[0x614]);
            for (size_t i = 0; i < kRegion; i += 4) {
                uint32_t a, e;
                std::memcpy(&a, data + i, 4), std::memcpy(&e, &after[i], 4);
                if (a != e) std::printf(" +%zx %08x/%08x", i, a, e);
            }
            std::printf("\n");
        }
    }
    std::printf("record refit %u cases (%u with the fit byte 1), %u differ\n", n, fitted, bad);
    return bad != 0;
}
