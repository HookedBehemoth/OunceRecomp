// Compares hr/port/math/powf.cpp's math_powf with the engine's results from emu.py: every case's result bitwise
// (NaN sign and payload included). No masks.
// Build and run: hr/port/tests/run.sh powf [seed]
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "port/math/powf.h"

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n;
    if (std::fread(&n, 4, 1, f) != 1) return 2;
    uint32_t bad = 0, shown = 0;
    for (uint32_t c = 0; c < n; c++) {
        uint32_t v[3];
        if (std::fread(v, 4, 3, f) != 3) return 2;
        const uint32_t r = std::bit_cast<uint32_t>(
            hr::port::math::math_powf(std::bit_cast<float>(v[0]), std::bit_cast<float>(v[1])));
        if (r != v[2]) {
            if (shown++ < 20) std::printf("case %u: x %08x y %08x port %08x engine %08x\n", c, v[0], v[1], r, v[2]);
            bad++;
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
