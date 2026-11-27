// Runs hr/port/shadow/sun_shadow_slice_body.cpp's slice_body_build (sun_shadow_slice_body 0x807352f0 with f_80735d70)
// and hr/port/math/mtx44_inverse.cpp (0x802a5b60) on the cases emu.py wrote and compares bitwise: for the slice body
// the whole data region after the call (the body, its lists, polygons and vertex arrays; the region is mapped at the
// emulator's address so the case's pointers hold), for the inverse the 16 words and the result.
// Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/sun_shadow_slice_body/host.cpp
//       hr/port/shadow/sun_shadow_slice_body.cpp hr/port/math/mtx44_inverse.cpp -o <scratch>/ssb
// Run: <scratch>/ssb <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/math/mtx44_inverse.h"
#include "port/shadow/sun_shadow_slice_body.h"

using namespace hr::port;

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x4000;
FILE* f;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, f) != 1) { std::puts("short read"); std::exit(2); }
}
}  // namespace

// The setup's hook declaration is defined by the slice body port; the other hooks are not linked here.
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    uint8_t* data = (uint8_t*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n[2];
    rd(n, 8);
    std::vector<uint8_t> after(kRegion);
    uint32_t bad[2] = {};
    for (uint32_t c = 0; c < n[0]; c++) {
        rd(data, kRegion);
        float v[12], p[16], nf[2];
        shadow::SliceBodyFrame frame;
        rd(v, sizeof v), rd(p, sizeof p), rd(nf, sizeof nf);
        rd(frame.view_inverse, sizeof frame.view_inverse), rd(frame.proj_inverse, sizeof frame.proj_inverse);
        rd(after.data(), kRegion);
        shadow::slice_body_build(*reinterpret_cast<shadow::ShadowBody*>(data), v, p, nf[0], nf[1], frame);
        if (std::memcmp(data, after.data(), kRegion)) {
            if (bad[0]++ < 5) {
                std::printf("slice case %u differs:", c);
                for (size_t i = 0; i < kRegion; i += 4) {
                    uint32_t a, e;
                    std::memcpy(&a, data + i, 4), std::memcpy(&e, &after[i], 4);
                    if (a != e) std::printf(" +%zx %08x/%08x", i, a, e);
                }
                std::printf("\n");
            }
        }
    }
    for (uint32_t c = 0; c < n[1]; c++) {
        float m[16], out[16], ev[16];
        uint32_t ew;
        rd(m, sizeof m), rd(out, sizeof out), rd(ev, sizeof ev), rd(&ew, 4);
        const bool r = math::mtx44_inverse(out, m);
        if (std::memcmp(out, ev, sizeof out) || (uint32_t)r != ew) {
            if (bad[1]++ < 5) {
                std::printf("inverse case %u differs (%u / %u):", c, (unsigned)r, ew);
                for (int i = 0; i < 16; i++) {
                    uint32_t a, e;
                    std::memcpy(&a, &out[i], 4), std::memcpy(&e, &ev[i], 4);
                    if (a != e) std::printf(" [%d] %08x/%08x", i, a, e);
                }
                std::printf("\n");
            }
        }
    }
    std::printf("slice body %u cases, %u differ; mtx44_inverse %u cases, %u differ\n", n[0], bad[0], n[1], bad[1]);
    return bad[0] + bad[1] != 0;
}
