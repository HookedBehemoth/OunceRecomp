// UNVERIFIED. math_powf 0x85751000 (whole) with its callees inline; see the header.
#include "port/math/powf.h"

#include <bit>
#include <cmath>
#include <cstdint>

#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"

namespace hr::port::math {
namespace {

using namespace hr::port::a64;

// g_85c7f808: per sub-interval (1/c, 32 · log2 c)
struct Log2Entry { double inv_c, log2_c; };
constexpr Log2Entry kLog2Table[16] = {
    {0x1.661ec79f8f3bep+0, -0x1.efec65b963019p+3}, {0x1.571ed4aaf883dp+0, -0x1.b0b6832d4fca4p+3},
    {0x1.49539f0f010b0p+0, -0x1.7418b0a1fb77bp+3}, {0x1.3c995b0b80385p+0, -0x1.39de91a6dcf7bp+3},
    {0x1.30d190c8864a5p+0, -0x1.01d9bf3f2b631p+3}, {0x1.25e227b0b8ea0p+0, -0x1.97c1d1b3b7af0p+2},
    {0x1.1bb4a4a1a343fp+0, -0x1.2f9e393af3c9fp+2}, {0x1.12358f08ae5bap+0, -0x1.960cbbf788d5cp+1},
    {0x1.0953f419900a7p+0, -0x1.a6f9db6475fcep+0}, {0x1.0000000000000p+0, 0x0.0p+0},
    {0x1.e608cfd9a47acp-1, 0x1.338ca9f24f53dp+1},  {0x1.ca4b31f026aa0p-1, 0x1.476a9543891bap+2},
    {0x1.b2036576afce6p-1, 0x1.e840b4ac4e4d2p+2},  {0x1.9c2d163a1aa2dp-1, 0x1.40645f0c6651cp+3},
    {0x1.886e6037841edp-1, 0x1.88e9c2c1b9ff8p+3},  {0x1.767dcf5534862p-1, 0x1.ce0a44eb17bccp+3},
};
constexpr double kA0 = 0x1.27616c9496e0bp+3;    // g_85c7f808 + 0x100
constexpr double kA1 = -0x1.71969a075c67ap+3;   // + 0x108
constexpr double kA2 = 0x1.ec70a6ca7baddp+3;    // + 0x110
constexpr double kA3 = -0x1.7154748bef6c8p+4;   // + 0x118
constexpr double kA4 = 0x1.71547652ab82bp+5;    // + 0x120

// g_85c80a10: 2^(i/32) with the exponent's low bits taken off, as bit patterns
constexpr uint64_t kExp2Table[32] = {
    0x3ff0000000000000ull, 0x3fefd9b0d3158574ull, 0x3fefb5586cf9890full, 0x3fef9301d0125b51ull,
    0x3fef72b83c7d517bull, 0x3fef54873168b9aaull, 0x3fef387a6e756238ull, 0x3fef1e9df51fdee1ull,
    0x3fef06fe0a31b715ull, 0x3feef1a7373aa9cbull, 0x3feedea64c123422ull, 0x3feece086061892dull,
    0x3feebfdad5362a27ull, 0x3feeb42b569d4f82ull, 0x3feeab07dd485429ull, 0x3feea47eb03a5585ull,
    0x3feea09e667f3bcdull, 0x3fee9f75e8ec5f74ull, 0x3feea11473eb0187ull, 0x3feea589994cce13ull,
    0x3feeace5422aa0dbull, 0x3feeb737b0cdc5e5ull, 0x3feec49182a3f090ull, 0x3feed503b23e255dull,
    0x3feee89f995ad3adull, 0x3feeff76f2fb5e47ull, 0x3fef199bdd85529cull, 0x3fef3720dcef9069ull,
    0x3fef5818dcfba487ull, 0x3fef7c97337b9b5full, 0x3fefa4afa2a490daull, 0x3fefd0765b6e4540ull,
};
constexpr double kC0 = 0x1.c6af84b912394p-20;   // g_85c80a10 + 0x130
constexpr double kC1 = 0x1.ebfce50fac4f3p-13;   // + 0x138
constexpr double kC2 = 0x1.62e42ff0c52d6p-6;    // + 0x140

constexpr uint64_t kOverflowBound = 0x40afffffffd1d571ull;   // g_85b58070 (about 4096 - 2^-20)
constexpr uint64_t kUnderflowBound = 0xc0b2c00000000000ull;  // -4800 (mov / movk at 0x85751204)
constexpr uint64_t kBigTop = 0x40af800000000000ull;          // 4032: |ylogx| at or above leaves for the bounds

/// math_round 0x85754d40: frinta d0, d0 (half away from zero; a NaN quieted)
double frinta(double d) { return is_nan(d) ? quiet(d) : std::round(d); }

/// fcvtzs x, d: toward zero, saturating, NaN 0
int64_t fcvtzs_x(double d) {
    if (is_nan(d)) return 0;
    if (d >= 9223372036854775808.0) return INT64_MAX;
    if (d <= -9223372036854775808.0) return INT64_MIN;
    return static_cast<int64_t>(d);
}

/// f_85750a70 (sign_bias, s0 = v): v · (sign_bias == 0 ? v : -v)
float xflow(uint32_t sign_bias, float v) { return fmul(v, sign_bias == 0 ? v : fneg(v)); }

/// f_85750ac0 (s0 = x): (x - x) / (x - x)
float invalid(float x) {
    const float d = fsub(x, x);
    return fdiv(d, d);
}

/// B3..B4 / B13..B14 / B19..B20: x positive normal (bits ix), y finite non-zero
float pow_core(uint32_t ix, float y, uint32_t sign_bias) {
    // B3 0x85751050..0x857510d4: log2(x) · 32 · y
    const double yd = fcvt_d(y);                                        // fcvt d1, s1
    const uint32_t tmp = ix - 0x3f330000u;                              // add w8, w9, #-0x3f330000
    const uint32_t i = (tmp >> 19) & 0xf;                               // ubfx w10, w8, #0x13, #4
    const uint32_t top = tmp & 0xff800000u;
    const uint32_t iz = ix - top;
    const int32_t k = static_cast<int32_t>(top) >> 18;                  // asr w8, w8, #0x12
    const double z = fcvt_d(std::bit_cast<float>(iz));                  // fcvt d3, s3
    const double r = dmadd(z, kLog2Table[i].inv_c, -1.0);               // fmadd d0, d3, d0, d4
    const double y0 = dadd(kLog2Table[i].log2_c, static_cast<double>(k));   // scvtf d3, w8; fadd d2, d2, d3
    const double r2 = dmul(r, r);                                       // fmul d3, d0, d0
    const double p0 = dmadd(kA0, r, kA1);                               // fmadd d4, d4, d0, d5
    const double p1 = dmadd(kA2, r, kA3);                               // fmadd d5, d5, d0, d6
    double q = dmadd(kA4, r, y0);                                       // fmadd d0, d7, d0, d2
    const double r4 = dmul(r2, r2);                                     // fmul d6, d3, d3
    q = dmadd(p1, r2, q);                                               // fmadd d0, d5, d3, d0
    q = dmadd(p0, r4, q);                                               // fmadd d0, d4, d6, d0
    const double ylogx = dmul(q, yd);                                   // fmul d8, d0, d1
    if ((std::bit_cast<uint64_t>(ylogx) & 0x7fff800000000000ull) >= kBigTop) {   // b.hs B13 (unsigned)
        // B13: fcmp d8, bound; b.le B19 (le false on unordered: overflow)
        const double ob = std::bit_cast<double>(kOverflowBound);
        if (!(ylogx <= ob)) return xflow(sign_bias, std::bit_cast<float>(0x70000000u));   // B14: f_85750a90
        // B19: fcmp d8, -4800; b.hi B4 (hi false on unordered: underflow)
        if (!(ylogx > std::bit_cast<double>(kUnderflowBound)))
            return xflow(sign_bias, std::bit_cast<float>(0x10000000u));                    // B20: f_85750a60
    }
    // B4 0x857510d8..0x85751130: 2^(ylogx / 32)
    const double kd = frinta(ylogx);                                    // bl math_round (d9)
    const int64_t ki = fcvtzs_x(frinta(ylogx));                         // bl math_round; fcvtzs x8, d0
    const double rr = dsub(ylogx, kd);                                  // fsub d0, d8, d9
    const uint64_t t0 = kExp2Table[static_cast<uint64_t>(ki) & 0x1f];   // and x9, x8, #0x1f; ldr x9, [x10, x9, lsl #3]
    const uint32_t e = static_cast<uint32_t>(ki) + sign_bias;           // add w8, w8, w19 (32-bit, zero-extended)
    const uint64_t t = t0 + (static_cast<uint64_t>(e) << 47);           // add x8, x9, x8, lsl #47
    double zz = dmadd(kC0, rr, kC1);                                    // fmadd d2, d2, d0, d3
    const double rr2 = dmul(rr, rr);                                    // fmul d3, d0, d0
    double yy = dmadd(kC2, rr, 1.0);                                    // fmadd d0, d4, d0, d5
    yy = dmadd(zz, rr2, yy);                                            // fmadd d0, d2, d3, d0
    yy = dmul(yy, std::bit_cast<double>(t));                            // fmul d0, d0, d1
    return fcvt_s(yy);                                                  // fcvt s0, d0
}

}  // namespace

float math_powf(float x, float y) {
    uint32_t ix = std::bit_cast<uint32_t>(x);
    const uint32_t iy = std::bit_cast<uint32_t>(y);
    // B0: |y| == 1
    if ((iy & 0x7fffffffu) == 0x3f800000u) {
        if (!(iy >> 31)) return x;                                      // B11: tbz w8, #31, B5 (s0 untouched)
        return fdiv(1.0f, x);                                           // B12: f_8571f880 (s0 = 1, s1 = x)
    }
    // B1: x not positive normal, or y zero / inf / NaN
    const bool x_odd = ix + 0x80800000u >= 0x81000000u;                 // add w11, w9, w10; cmp w11, w10 (hs)
    const uint32_t ty = 0x1000000u + (iy << 1);                         // add w13, w12, w8, lsl #1
    const bool special = x_odd ? ty <= 0x1000000u : true;               // ccmp w13, w12, #0, hs; b.ls (nzcv 0: ls)
    uint32_t sign_bias = 0;
    if (!special) return pow_core(ix, y, 0);                            // B2 -> B3
    // B6
    const uint32_t y2 = iy << 1;
    if (y2 - 1 >= 0xfeffffffu) {                                        // b.hs B26: y zero, inf or NaN
        uint32_t w8;
        if (y2 == 0) {
            w8 = (ix << 1) ^ 0x800000u;                                 // B34
        } else if (ix == 0x3f800000u) {
            w8 = y2 ^ 0x800000u;                                        // B28
        } else {
            // B36
            const uint32_t x2 = ix << 1;
            if (x2 > 0xff000000u || y2 >= 0xff000001u) return fadd(x, y);   // b.hi / b.hs B40
            if (x2 == 0x7f000000u) return 1.0f;                         // B38
            // B39
            const bool below_one = (x2 >> 24) < 0x7f;                   // cset lo
            const bool y_neg = static_cast<int32_t>(iy) < 0;            // cset lt
            const float yy = fmul(y, y);                                // fmul s0, s1, s1
            return (below_one != y_neg) ? 0.0f : yy;                    // fcsel s0, s1 (= +0), s0, ne
        }
        // B35: fadd s0, s0, s1; cmn w8, #0x800000; fcsel s0, 1.0, s0, ls
        const float sum = fadd(x, y);
        const uint64_t wide = static_cast<uint64_t>(w8) + 0x800000u;
        const bool carry = wide > 0xffffffffull;
        const bool zero = (wide & 0xffffffffu) == 0;
        return (!carry || zero) ? 1.0f : sum;
    }
    // B7
    if ((ix << 1) - 1 >= 0xfeffffffu) {                                 // b.hs B29: x zero, inf or NaN
        const float x2 = fmul(x, x);                                    // fmul s0, s0, s0
        float r = x2;
        if (ix >> 31) {                                                 // B30
            const uint32_t e = (iy >> 23) & 0xff;
            const uint32_t w10 = e - 0x97;
            const bool lo = static_cast<uint64_t>(w10) + 0x18u <= 0xffffffffull;   // cmn w10, #0x18; b.lo (C clear)
            if (!lo) {                                                  // B31
                const uint32_t m = 1u << (0x96 - e);
                const bool integer = ((m - 1) & iy) == 0;               // tst w11, w8
                const bool eq = integer ? (m & iy) == 0 : true;         // ccmp w9, #0, #4, eq
                r = eq ? x2 : fneg(x2);                                 // fcsel s0, s0, s1, eq
            }
        }
        if (!(iy >> 31)) return r;                                      // B32: tbz w8, #31, B5
        return fdiv(1.0f, r);                                           // B33
    }
    float xs = x;
    if (ix >> 31) {                                                     // B8: tbnz w9, #31, B15
        // B15: x negative
        const uint32_t e = (iy >> 23) & 0xff;
        if (e < 0x7f) return invalid(x);                                // b.lo B22: f_85750ac0
        if (e <= 0x96) {                                                // B16: b.ls B21
            const uint32_t m = 1u << (0x96 - e);
            if ((m - 1) & iy) return invalid(x);                        // B21: b.eq B23 else B22
            if (m & iy) sign_bias = 0x10000;                            // B23 -> B24
        }
        ix &= 0x7fffffffu;                                              // B17 / B24
    }
    // B9 / B17 / B24: a subnormal |x| is scaled by 2^23 (B10)
    if ((ix >> 23) == 0) {
        xs = fmul(xs, std::bit_cast<float>(0x4b000000u));               // fmul s0, s0, s2
        ix = (std::bit_cast<uint32_t>(xs) & 0x7fffffffu) - 0x0b800000u; // and; add w9, w8, #-0xb800000
    }
    return pow_core(ix, y, sign_bias);
}

}  // namespace hr::port::math
