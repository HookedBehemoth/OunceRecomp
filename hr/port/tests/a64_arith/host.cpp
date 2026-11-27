// Compares hr/port/math/a64_arith.h with the A64 instructions emulated by emu.py, bitwise.
// Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/a64_arith/host.cpp -o <scratch>/a64_host
// Run: <scratch>/a64_host <cases.bin>
#include <bit>
#include <cstdio>

#include "port/math/a64_arith.h"

using namespace hr::port;

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n, bad = 0, per[8] = {};
    if (std::fread(&n, 4, 1, f) != 1) return 2;
    static const char* names[8] = {"fadd", "fsub", "fmul", "fdiv", "fsqrt", "fmadd", "fminnm", "fmaxnm"};
    for (uint32_t c = 0; c < n; c++) {
        uint32_t w[5];
        if (std::fread(w, sizeof w, 1, f) != 1) return 2;
        const float x = std::bit_cast<float>(w[1]), y = std::bit_cast<float>(w[2]), z = std::bit_cast<float>(w[3]);
        float r = 0;
        switch (w[0]) {
        case 0: r = a64::fadd(x, y); break;
        case 1: r = a64::fsub(x, y); break;
        case 2: r = a64::fmul(x, y); break;
        case 3: r = a64::fdiv(x, y); break;
        case 4: r = a64::fsqrt(x); break;
        case 5: r = a64::fmadd(x, y, z); break;
        case 6: r = a64::fminnm(x, y); break;
        case 7: r = a64::fmaxnm(x, y); break;
        default: return 2;
        }
        per[w[0]]++;
        if (std::bit_cast<uint32_t>(r) != w[4] && bad++ < 10)
            std::printf("case %u %s %08x %08x %08x: engine %08x port %08x\n", c, names[w[0]], w[1], w[2], w[3], w[4],
                        std::bit_cast<uint32_t>(r));
    }
    std::printf("%u cases (fadd %u, fsub %u, fmul %u, fdiv %u, fsqrt %u, fmadd %u, fminnm %u, fmaxnm %u), %u differ\n", n,
                per[0], per[1], per[2], per[3], per[4], per[5], per[6], per[7], bad);
    return bad != 0;
}
