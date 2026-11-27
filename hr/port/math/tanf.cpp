// math_tanf 0x8575c7f0, f_857545f0, f_85753b70; the overview is in math/tanf.h (verified by line on 2026-11-27).
// The B<n> names are the basic blocks `tools/re/re --game games/oot fn <address>` prints.
#include "port/math/tanf.h"

#include <cmath>

#include "port/a64.h"
#include "port/math/a64_arith.h"

namespace hr::port::math {

namespace {

// f_857545f0's coefficients (doubles in the image)
constexpr double kT0 = 0x1.5554d3418c99fp-2;    // g_85b58130
constexpr double kT1 = 0x1.112fd38999f72p-3;    // g_85b58500
constexpr double kT2 = 0x1.b54c91d865afep-5;    // g_85b585e8
constexpr double kT3 = 0x1.91df3908c33cep-6;    // g_85b58420
constexpr double kT4 = 0x1.85dadfcecf44ep-9;    // g_85b58868
constexpr double kT5 = 0x1.362b9bf971bcdp-7;    // g_85b57f58

// the k·pi/2 tables of math_tanf, each (-v, +v): index 1 (+v) for a negative x
constexpr double kPio2x1[2] = {-0x1.921fb54442d18p+0, 0x1.921fb54442d18p+0};   // g_85b57380
constexpr double kPio2x2[2] = {-0x1.921fb54442d18p+1, 0x1.921fb54442d18p+1};   // g_85b55090
constexpr double kPio2x3[2] = {-0x1.2d97c7f3321d2p+2, 0x1.2d97c7f3321d2p+2};   // g_85b56f40
constexpr double kPio2x4[2] = {-0x1.921fb54442d18p+2, 0x1.921fb54442d18p+2};   // g_85b54100

// f_85753b70's constants
constexpr double kInvPio2 = 0x1.45f306dc9c883p-1;     // g_85b59050
constexpr double kToInt = 0x1.8p52;                   // 0x4338000000000000
constexpr double kNegPio2_1 = -0x1.921fb5p+0;         // g_85b58bd8
constexpr double kNegPio2_1t = -0x1.110b4611a6263p-26;   // g_85b584f8
constexpr double kNegPio4 = -0x1.921fb6p-1;           // g_85b58de8
constexpr double kPio4 = 0x1.921fb6p-1;               // g_85b58398

}  // namespace

float math_tandf(double x, int32_t odd) {
    const double z = x * x;                         // fmul d1, d0, d0
    double r = std::fma(z, kT5, kT4);
    const double s = x * z;                         // d5
    const double t = std::fma(z, kT3, kT2);
    const double w = z * z;                         // d4
    const double u = std::fma(z, kT1, kT0);
    r = std::fma(w, r, t);
    double y = std::fma(s, u, x);
    const double sw = s * w;
    y = std::fma(sw, r, y);
    if (odd != 0) y = -1.0 / y;                     // B1 (cbz w0)
    return (float)y;                                // B2: fcvt s0, d0
}

int32_t math_rem_pio2f(float x, double* y) {
    const uint32_t bits = f32_bits(x);                                     // w19
    const uint32_t ix = bits & 0x7fffffffu;
    if (ix <= 0x4dc90fdau) {                                               // B0: b.hi B4
        const double xd = (double)x;                                       // B1
        double fn = std::fma(xd, kInvPio2, kToInt);
        fn = fn + -kToInt;
        int32_t n = fcvtzs_w(fn);
        double r = std::fma(fn, kNegPio2_1, xd);
        r = std::fma(fn, kNegPio2_1t, r);
        *y = r;
        double step;
        if (r < kNegPio4) {                                                // b.mi B9
            step = -1.0;
            n = (int32_t)((uint32_t)n - 1);
        } else if (r > kPio4) {                                            // B2: b.gt B10
            n = (int32_t)((uint32_t)n + 1);
            step = 1.0;
        } else {
            return n;                                                      // B3
        }
        fn = fn + step;                                                    // B11
        r = std::fma(fn, kNegPio2_1, xd);
        r = std::fma(fn, kNegPio2_1t, r);
        *y = r;
        return n;
    }
    const uint32_t e = ix >> 23;                                           // B4
    if (e >= 0xff) {                                                       // B5: inf / NaN
        *y = (double)a64::fsub(x, x);                                       // fsub s0, s0, s0; fcvt d0, s0
        return 0;
    }
    const int32_t e0 = (int32_t)e - 0x96;                                  // B6
    double tx = (double)f32_from_bits(ix - ((uint32_t)e0 << 23));
    double ty = 0;
    int32_t n = math_rem_pio2_large(&tx, &ty, e0, 1, 0);
    if (bits >> 31) {                                                      // tbnz w19, #31
        *y = -ty;                                                          // B8
        return (int32_t)(0u - (uint32_t)n);
    }
    *y = ty;                                                               // B7
    return n;
}

float math_tanf(float x) {
    const uint32_t bits = f32_bits(x);                                     // w9
    const uint32_t ix = bits & 0x7fffffffu;                                // w8
    const int idx = (int32_t)bits < 0 ? 1 : 0;                             // cmp w9, #0; csel lt
    if (ix <= 0x3f490fdau) {                                               // B0: b.hi B3
        if ((ix >> 23) > 0x72u) return math_tandf((double)x, 0);           // B1 -> B6
        return x;                                                          // B2: (the fmul / fadd only raise flags)
    }
    if (ix <= 0x407b53d1u) {                                               // B3
        const double xd = (double)x;                                       // B4
        if (ix <= 0x4016cbe3u) return math_tandf(kPio2x1[idx] + xd, 1);    // B5
        return math_tandf(kPio2x2[idx] + xd, 0);                           // B10
    }
    if (ix <= 0x40e231d5u) {                                               // B7
        const double xd = (double)x;                                       // B8
        if (ix <= 0x40afeddfu) return math_tandf(kPio2x3[idx] + xd, 1);    // B9
        return math_tandf(kPio2x4[idx] + xd, 0);                           // B13
    }
    if ((ix >> 23) >= 0xffu) return a64::fsub(x, x);                       // B11 -> B12: inf: the default NaN
    double y = 0;                                                          // B14
    const int32_t n = math_rem_pio2f(x, &y);
    return math_tandf(y, n & 1);
}

}  // namespace hr::port::math
