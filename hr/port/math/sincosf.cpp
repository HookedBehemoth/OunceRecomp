// Verified against 0x857513e0 .. 0x85751760 (+ math_round 0x85754d40 via PLT 0x8581d6f0) by exhaustive differential test on 2026-11-27: 0 deviations fixed (all 2^32 inputs, both outputs bitwise, qemu FPCR = 0, port built for aarch64 and for x86-64; hr/port/tests/sincosf/)
// math_sincosf 0x857513e0..0x85751760: the sdk module's libm (likely Arm optimized-routines' sincosf.c with
// TOINT_INTRINSICS, I: the table layout and the branch bounds are that file's). Exactness: every fmadd / fmsub is
// std::fma in double in the code's nesting; the fmul operand order is the code's (all products here are of finite
// non-NaN values, so the order cannot change a bit); the float roundings are the two final fcvt's.
#include "port/math/sincosf.h"

#include <bit>
#include <cmath>
#include <cstdint>

namespace hr::port::math {
namespace {

// abstop12: bits 20..30 of the float (ubfx #20, #11; the sign dropped).
constexpr uint32_t kTopPio4 = 0x3f3;       // <= : |x| < pi/4 (abstop12(pi/4) = 0x3f4)
constexpr uint32_t kTopTiny = 0x397;       // <= : |x| < 2^-12, sin = x, cos = 1
constexpr uint32_t kTop120 = 0x42e;        // <= : |x| < 120, the round() reduction
constexpr uint32_t kTopFinite = 0x7f7;     // <= : finite; above: inf / NaN
constexpr uint32_t kOneBits = 0x3f800000;  // the cos stored on the tiny path (mov w8, #0x3f800000)
constexpr uint32_t kInfBits = 0x7f800000;
constexpr uint32_t kDefaultNaNBits = 0x7fc00000;  // A64's default NaN

/// sincos_t at g_85c7f930 (0x70 bytes) and g_85c7f9a0: the second has the cosine polynomial negated, used when the
/// quadrant's bit 1 is set. Its sign / hpi_inv / hpi words equal the first's and are never read through it.
struct SincosTable {
    double c0, c1, c2, c3, c4;  // +0x30.. cosine polynomial
    double s1, s2, s3;          // +0x58.. sine polynomial
};

// g_85c7f930 +0x00: the sine sign per quadrant (the code reads it from the first table only)
constexpr double kSign[4] = {0x1.0p+0, -0x1.0p+0, -0x1.0p+0, 0x1.0p+0};  // 3ff0.. bff0.. bff0.. 3ff0..
constexpr double kHpiInv = 0x1.45f306dc9c883p-1;  // g_85c7f950 (3fe45f306dc9c883): 2/pi
constexpr double kHpi = 0x1.921fb54442d18p+0;     // g_85c7f958 (3ff921fb54442d18): pi/2

constexpr SincosTable kTable0 = {
    0x1.0000000000000p+0,   // g_85c7f960 3ff0000000000000
    -0x1.ffffffd0c621cp-2,  // g_85c7f968 bfdffffffd0c621c
    0x1.55553e1068f19p-5,   // g_85c7f970 3fa55553e1068f19
    -0x1.6c087e89a359dp-10, // g_85c7f978 bf56c087e89a359d
    0x1.99343027bf8c3p-16,  // g_85c7f980 3ef99343027bf8c3
    -0x1.555545995a603p-3,  // g_85c7f988 bfc555545995a603
    0x1.1107605230bc4p-7,   // g_85c7f990 3f81107605230bc4
    -0x1.994eb3774cf24p-13, // g_85c7f998 bf2994eb3774cf24
};
constexpr SincosTable kTable1 = {
    -0x1.0000000000000p+0,  // g_85c7f9d0 bff0000000000000
    0x1.ffffffd0c621cp-2,   // g_85c7f9d8 3fdffffffd0c621c
    -0x1.55553e1068f19p-5,  // g_85c7f9e0 bfa55553e1068f19
    0x1.6c087e89a359dp-10,  // g_85c7f9e8 3f56c087e89a359d
    -0x1.99343027bf8c3p-16, // g_85c7f9f0 bef99343027bf8c3
    -0x1.555545995a603p-3,  // g_85c7f9f8 bfc555545995a603
    0x1.1107605230bc4p-7,   // g_85c7fa00 3f81107605230bc4
    -0x1.994eb3774cf24p-13, // g_85c7fa08 bf2994eb3774cf24
};

constexpr double kPi63 = 0x1.921fb54442d18p-62;   // g_85b57d60 (3c1921fb54442d18): pi/2 * 2^-62

// g_85c7fa10: 2/pi in fixed point, one word per byte shift (__inv_pio4); read at [i], [i + 4], [i + 8], i < 16.
constexpr uint32_t kInvPio4[24] = {
    0x000000a2, 0x0000a2f9, 0x00a2f983, 0xa2f9836e, 0xf9836e4e, 0x836e4e44, 0x6e4e4415, 0x4e441529,
    0x441529fc, 0x1529fc27, 0x29fc2757, 0xfc2757d1, 0x2757d1f5, 0x57d1f534, 0xd1f534dd, 0xf534ddc0,
    0x34ddc0db, 0xddc0db62, 0xc0db6295, 0xdb629599, 0x6295993c, 0x95993c43, 0x993c4390, 0x3c439041,
};

/// 0x857514fc..0x85751594 (the medium path) and 0x85751660..0x857516f8 (the large path, the same instructions):
/// xs = r * sign, x2 = r * r. The sine polynomial goes to *first, the cosine to *second, in that store order.
void poly(double xs, double x2, const SincosTable& p, float* first, float* second) {
    const double x3 = xs * x2;                    // fmul d3, d1, d0
    const double x4 = x2 * x2;                    // fmul d2, d0, d0
    const double c2 = std::fma(x2, p.c4, p.c3);   // fmadd d4, d0, d5, d4
    const double s1 = std::fma(x2, p.s3, p.s2);   // fmadd d5, d0, d6, d5
    double cs = std::fma(x2, p.c1, p.c0);         // fmadd d6, d0, d7, d6
    const double x5 = x2 * x3;                    // fmul d7, d0, d3
    const double x6 = x2 * x4;                    // fmul d0, d0, d2
    double sn = std::fma(x3, p.s1, xs);           // fmadd d1, d3, d16, d1
    sn = std::fma(x5, s1, sn);                    // fmadd d1, d7, d5, d1
    cs = std::fma(x4, p.c2, cs);                  // fmadd d2, d2, d3, d6
    *first = (float)sn;                           // fcvt s1, d1; str s1
    cs = std::fma(x6, c2, cs);                    // fmadd d0, d0, d4, d2
    *second = (float)cs;                          // fcvt s0, d0; str s0
}

/// 0x85751738: y = x - x into both. With FPCR.DN = 0 a NaN input comes back quieted, inf gives the default NaN
/// +0x7fc00000 (an x86 host's default NaN has the sign set, hence the explicit form). No errno, no call (the source's
/// __math_invalidf is compiled out). U: the engine's FPCR.DN (a64.h assumes 0).
float invalid(float x) {
    const uint32_t b = std::bit_cast<uint32_t>(x);
    if ((b & 0x7fffffffu) > kInfBits) return std::bit_cast<float>(b | 0x00400000u);
    return std::bit_cast<float>(kDefaultNaNBits);
}

}  // namespace

void math_sincosf(float x, float* s, float* c) {
    const uint32_t xi = std::bit_cast<uint32_t>(x);                     // fmov w8, s0
    const double xd = (double)x;                                        // fcvt d9, s0
    const uint32_t top = (xi >> 20) & 0x7ffu;                           // ubfx w9, w8, #20, #11
    if (top <= kTopPio4) {
        const double x2 = xd * xd;                                      // fmul d1, d9, d9
        if (top <= kTopTiny) {
            // ---- 0x85751710..0x85751734 ----
            // top <= 7 (zero or denormal, 0x85751758): fcvt s1, d1 of x2, unused; it only raises underflow. Then the same stores.
            *s = x;                                                     // str s0, [x0]
            *c = std::bit_cast<float>(kOneBits);                        // str w8, [x1]
            return;
        }
        // ---- 0x85751418..0x85751468: |x| < pi/4, no reduction, table g_85c7f960 ----
        const SincosTable& p = kTable0;
        const double x4 = x2 * x2;                                      // fmul d0, d1, d1
        const double c2 = std::fma(x2, p.c4, p.c3);                     // fmadd d2, d1, d2, d4
        const double s1 = std::fma(x2, p.s3, p.s2);                     // fmadd d4, d1, d6, d4
        double cs = std::fma(x2, p.c1, p.c0);                           // fmadd d6, d1, d7, d6
        const double x3 = x2 * xd;                                      // fmul d7, d1, d9
        double sn = std::fma(x3, p.s1, xd);                             // fmadd d3, d7, d3, d9
        const double x5 = x2 * x3;                                      // fmul d7, d1, d7
        const double x6 = x2 * x4;                                      // fmul d1, d1, d0
        cs = std::fma(x4, p.c2, cs);                                    // fmadd d0, d0, d5, d6
        sn = std::fma(x5, s1, sn);                                      // fmadd d3, d7, d4, d3
        cs = std::fma(x6, c2, cs);                                      // fmadd d0, d1, d2, d0
        *s = (float)sn;                                                 // fcvt s3, d3; str s3, [x0]
        *c = (float)cs;                                                 // fcvt s0, d0; str s0, [x1]
        return;
    }
    if (top <= kTop120) {
        // ---- 0x85751488..0x857515a8: n = round(x 2/pi), r = x - n pi/2 ----
        const double t = kHpiInv * xd;                                  // fmul d8, d0, d9
        const int64_t n = (int64_t)std::round(t);                       // bl math_round (frinta); fcvtzs x22, d0
        const double nd = std::round(t);                                // bl math_round again
        const double r = std::fma(-nd, kHpi, xd);                       // fmsub d0, d0, d1, d9: x - nd hpi
        const double xs = r * kSign[n & 3];                             // fmul d1, d0, d1
        const double x2 = r * r;                                        // fmul d0, d0, d0
        // csel on n & 2: kTable1 when set. csel on n & 1: odd n stores the sine polynomial to *c, the cosine to *s.
        const SincosTable& p = (n & 2) ? kTable1 : kTable0;
        if (n & 1) poly(xs, x2, p, c, s);
        else poly(xs, x2, p, s, c);
        return;
    }
    if (top <= kTopFinite) {
        // ---- 0x857515b4..0x8575170c: x 2/pi in 0.64 fixed point, n the nearest quadrant ----
        const uint32_t* arr = &kInvPio4[(xi >> 26) & 15u];              // ubfx w9, w8, #26, #4
        const uint32_t shift = (xi >> 23) & 7u;                         // ubfx w10, w8, #23, #3
        const uint32_t m = ((xi & 0x7fffffu) | 0x800000u) << shift;     // bfxil #0, #23 into 0x800000; lsl
        const uint32_t res0 = m * arr[0];                               // mul w11 (32 bits)
        const uint64_t res2 = (uint64_t)arr[8] * m;                     // umull x9
        uint64_t res = ((uint64_t)res0 << 32) | (res2 >> 32);           // extr x9, x11, x9, #32
        res = (uint64_t)arr[4] * m + res;                               // umaddl x9, w12, w10, x9
        const uint64_t rounded = res + 0x2000000000000000ull;           // add 2^61
        const uint32_t n = (uint32_t)(rounded >> 62);                   // lsr x11, x10, #62
        res -= rounded & 0xc000000000000000ull;                         // and; sub
        const uint32_t q = n + (xi >> 31);                              // add w8, w11, w8, lsr #31
        const double r = (double)(int64_t)res * kPi63;                  // scvtf d0, x9; fmul d0, d0, d1
        const double xs = kSign[q & 3] * r;                             // fmul d1, d1, d0
        const double x2 = r * r;                                        // fmul d0, d0, d0
        // csel on q & 2 picks the table; csel on n & 1 (the quadrant without the sign) swaps as above.
        const SincosTable& p = (q & 2) ? kTable1 : kTable0;
        if (n & 1) poly(xs, x2, p, c, s);
        else poly(xs, x2, p, s, c);
        return;
    }
    // ---- 0x85751738..0x85751754: inf / NaN ----
    const float y = invalid(x);                                         // fsub s0, s0, s0
    *c = y;                                                             // str s0, [x1]
    *s = y;                                                             // str s0, [x0]
}

}  // namespace hr::port::math
