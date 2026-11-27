// Verified against the ARMv8 pseudocode on 2026-11-27: 0 deviations fixed. fcvtzs_w(float) and frecpe_f32 bitwise over
// all 2^32 inputs, fcvtzs_w(double) over 2e8 samples, fmax_a64 / fmin_a64 / fmaxv4 over 1e8 samples (NaN / zero / denormal
// mixes) against qemu-aarch64 with FPCR = 0 (work/re-scratch/p2/verify/a64/)
// The A64 operations the ports need where C++ does not do them the same way: the saturating float to integer
// conversions (fcvtzs), the NaN-propagating fmax / fmaxv, and the reciprocal estimate (frecpe).
//
// The ports are compiled with -ffp-contract=off (hr/port/meson.build): a product and a sum stay two roundings unless
// the port writes std::fma, which it does exactly where the engine code has fmadd / fmla.
//
// U: the engine's FPCR (flush-to-zero, default-NaN) is not known; these helpers follow FPCR = 0 (denormals kept,
// NaNs propagated). Only a denormal or NaN operand can tell the difference.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace hr::port {

/// fcvtzs w, s: toward zero, saturating; NaN gives 0
inline int32_t fcvtzs_w(float v) {
    if (std::isnan(v)) return 0;
    if (v >= 2147483648.0f) return std::numeric_limits<int32_t>::max();
    if (v <= -2147483648.0f) return std::numeric_limits<int32_t>::min();
    return (int32_t)v;
}

/// fcvtzs w, d: toward zero, saturating; NaN gives 0
inline int32_t fcvtzs_w(double v) {
    if (std::isnan(v)) return 0;
    if (v >= 2147483648.0) return std::numeric_limits<int32_t>::max();
    if (v <= -2147483649.0) return std::numeric_limits<int32_t>::min();
    return (int32_t)v;
}

inline uint32_t f32_bits(float v) {
    uint32_t u;
    std::memcpy(&u, &v, 4);
    return u;
}

inline float f32_from_bits(uint32_t u) {
    float v;
    std::memcpy(&v, &u, 4);
    return v;
}

/// The A64 NaN rule of a two-operand instruction with FPCR.DN = 0: a signalling NaN first (operand order), then a
/// quiet NaN (operand order); the result is that NaN made quiet
inline bool a64_nan2(float a, float b, float& out) {
    const uint32_t ua = f32_bits(a), ub = f32_bits(b);
    const bool na = std::isnan(a), nb = std::isnan(b);
    if (!na && !nb) return false;
    const bool sa = na && !(ua & 0x400000u), sb = nb && !(ub & 0x400000u);
    if (sa) out = f32_from_bits(ua | 0x400000u);
    else if (sb) out = f32_from_bits(ub | 0x400000u);
    else if (na) out = a;
    else out = b;
    return true;
}

/// fmax s: NaN-propagating; max(-0, +0) is +0
inline float fmax_a64(float a, float b) {
    float n;
    if (a64_nan2(a, b, n)) return n;
    if (a == 0.0f && b == 0.0f) return std::signbit(a) && std::signbit(b) ? -0.0f : 0.0f;
    return a > b ? a : b;
}

/// fmin s: NaN-propagating; min(-0, +0) is -0
inline float fmin_a64(float a, float b) {
    float n;
    if (a64_nan2(a, b, n)) return n;
    if (a == 0.0f && b == 0.0f) return std::signbit(a) || std::signbit(b) ? -0.0f : 0.0f;
    return a < b ? a : b;
}

/// fmaxv s, v.4s: the architecture's pairwise reduction, max(max(v0, v1), max(v2, v3))
inline float fmaxv4(const float v[4]) { return fmax_a64(fmax_a64(v[0], v[1]), fmax_a64(v[2], v[3])); }

/// frecpe s (single precision, ARMv8.0 without FEAT_RPRES; FPCR.FZ = 0, round to nearest): the ARM ARM's
/// FPRecipEstimate with RecipEstimate's 8-bit table formula
inline float frecpe_f32(float x) {
    const uint32_t u = f32_bits(x);
    const uint32_t sign = u & 0x80000000u;
    const uint32_t abs = u & 0x7fffffffu;
    if (abs > 0x7f800000u) return f32_from_bits(u | 0x400000u);          // NaN: quieted
    if (abs == 0x7f800000u) return f32_from_bits(sign);                   // infinity: zero
    if (abs == 0) return f32_from_bits(sign | 0x7f800000u);               // zero: infinity
    if (abs < 0x00200000u) return f32_from_bits(sign | 0x7f800000u);      // |x| < 2^-128: overflow to infinity
    int32_t exp = (int32_t)(abs >> 23);
    uint64_t fraction = (uint64_t)(abs & 0x7fffffu) << 29;                // 52 bits
    if (exp == 0) {
        if (!(fraction >> 51 & 1)) {
            exp = -1;
            fraction = (fraction & ((1ull << 50) - 1)) << 2;
        } else {
            fraction = (fraction & ((1ull << 51) - 1)) << 1;
        }
    }
    const uint32_t scaled = 0x100u | (uint32_t)(fraction >> 44 & 0xff);  // UInt('1':fraction<51:44>)
    int32_t result_exp = 253 - exp;
    // RecipEstimate: a = 2a + 1, b = 2^19 / a, r = (b + 1) / 2
    const uint32_t a = scaled * 2 + 1;
    const uint32_t b = (1u << 19) / a;
    const uint32_t estimate = (b + 1) / 2;
    fraction = (uint64_t)(estimate & 0xff) << 44;
    if (result_exp == 0) {
        fraction = (1ull << 51) | (fraction >> 1);
    } else if (result_exp == -1) {
        fraction = (1ull << 50) | (fraction >> 2);
        result_exp = 0;
    }
    return f32_from_bits(sign | ((uint32_t)result_exp & 0xff) << 23 | (uint32_t)(fraction >> 29));
}

}  // namespace hr::port
