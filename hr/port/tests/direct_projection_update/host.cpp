// Compares hr/port/shadow/direct_projection_update.cpp (f_80353bc0) with the engine's results from emu.py: P's 0xf8
// bytes after the call. math_atan2f is the stand-in emu.py's hook computes.
// Build and run: hr/port/tests/run.sh direct_projection_update [seed]
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "port/shadow/direct_projection_update.h"

using namespace hr::port::shadow;

namespace hr::port::shadow {
float direct_projection_atan2f(float y, float x) {
    const uint32_t a = std::bit_cast<uint32_t>(y), b = std::bit_cast<uint32_t>(x);
    return std::bit_cast<float>(((a * 31u + b) ^ 0x5bd1e995u) & 0x7f7fffffu);
}
}  // namespace hr::port::shadow

namespace {
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    uint32_t n = 0;
    rd(&n, 4);
    uint32_t bad = 0, shown = 0;
    static_assert(sizeof(ShadowCascadeProjection) == 0xf8);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t mode = 0;
        uint8_t in[0xf8], want[0xf8];
        rd(&mode, 4), rd(in, sizeof in), rd(want, sizeof want);
        ShadowCascadeProjection p;
        std::memcpy(&p, in, sizeof p);
        direct_projection_update(p, (int32_t)mode);
        uint8_t got[0xf8];
        std::memcpy(got, &p, sizeof got);
        if (std::memcmp(got, want, sizeof got)) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u differs (mode %u, +0xa %u, +0xb %d)\n", c, mode, in[0xa], (int8_t)in[0xb]);
                for (size_t i = 0; i < sizeof got; i += 4) {
                    uint32_t g, w;
                    std::memcpy(&g, got + i, 4), std::memcpy(&w, want + i, 4);
                    if (g != w) std::printf("  +%#zx port %08x engine %08x\n", i, g, w);
                }
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad ? 1 : 0;
}
