// Runs hr/port/math/rem_pio2_large.cpp's math_rem_pio2_large on the cases emu.py wrote and compares y[0..3] (the
// words the engine wrote over the random fill, the rest left as they were) and the return value with the engine's,
// bitwise (no NaN arises: the inputs are finite chunks); then scalbn's cases (results bitwise, NaN-class equal).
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
    uint32_t ns;
    long sbad = 0;
    if (std::fread(&ns, 4, 1, f) != 1) return std::printf("short scalbn section\n"), 1;
    for (uint32_t c = 0; c < ns; ++c) {
        uint64_t xb, r;
        int32_t k;
        if (std::fread(&xb, 8, 1, f) != 1 || std::fread(&k, 4, 1, f) != 1 || std::fread(&r, 8, 1, f) != 1)
            return std::printf("short scalbn case %u\n", c), 1;
        double x, y;
        std::memcpy(&x, &xb, 8);
        y = hr::port::math::math_scalbn(x, k);
        uint64_t q;
        std::memcpy(&q, &y, 8);
        const bool nan_e = (r & 0x7ff0000000000000ull) == 0x7ff0000000000000ull && (r & 0xfffffffffffffull);
        const bool nan_p = (q & 0x7ff0000000000000ull) == 0x7ff0000000000000ull && (q & 0xfffffffffffffull);
        if (q != r && !(nan_e && nan_p) && sbad++ < 10)
            std::printf("scalbn %016llx %d: engine %016llx port %016llx\n", (unsigned long long)xb, k,
                        (unsigned long long)r, (unsigned long long)q);
    }
    std::printf("%u cases (prec 0..3: %ld %ld %ld %ld), %ld differ; %u scalbn cases, %ld differ\n", n, per_prec[0],
                per_prec[1], per_prec[2], per_prec[3], bad, ns, sbad);
    return bad != 0 || sbad != 0;
}
