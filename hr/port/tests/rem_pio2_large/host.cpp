// Runs hr/port/math/rem_pio2_large.cpp's math_rem_pio2_large on the cases emu.py wrote and compares y[0..3] (the
// words the engine wrote over the random fill, the rest left as they were) and the return value with the engine's,
// bitwise (no NaN arises: the inputs are finite chunks).
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/rem_pio2_large/host.cpp
//        hr/port/math/rem_pio2_large.cpp -o <scratch>/rem_pio2_large
// Run: <scratch>/rem_pio2_large <cases.bin>
#include <cstdio>
#include <cstring>

#include "port/math/rem_pio2_large.h"

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 1;
    uint32_t n;
    if (std::fread(&n, 4, 1, f) != 1) return 1;
    long bad = 0, per_prec[4] = {};
    for (uint32_t c = 0; c < n; ++c) {
        int32_t h[3], r;
        double x[14];
        uint64_t y0[4], ye[4], yp[4];
        if (std::fread(h, 4, 3, f) != 3 || std::fread(x, 8, 14, f) != 14 || std::fread(y0, 8, 4, f) != 4 ||
            std::fread(ye, 8, 4, f) != 4 || std::fread(&r, 4, 1, f) != 1)
            return std::printf("short file at case %u\n", c), 1;
        std::memcpy(yp, y0, sizeof yp);
        const int32_t q = hr::port::math::math_rem_pio2_large(x, reinterpret_cast<double*>(yp), h[0], h[1], h[2]);
        ++per_prec[h[2] & 3];
        if (q != r || std::memcmp(yp, ye, sizeof yp)) {
            if (bad++ < 10)
                std::printf("case %u (e0 %d nx %d prec %d): n engine %d port %d; y %016llx %016llx %016llx | %016llx "
                            "%016llx %016llx\n",
                            c, h[0], h[1], h[2], r, q, (unsigned long long)ye[0], (unsigned long long)ye[1],
                            (unsigned long long)ye[2], (unsigned long long)yp[0], (unsigned long long)yp[1],
                            (unsigned long long)yp[2]);
        }
    }
    std::printf("%u cases (prec 0..3: %ld %ld %ld %ld), %ld differ\n", n, per_prec[0], per_prec[1], per_prec[2],
                per_prec[3], bad);
    return bad != 0;
}
