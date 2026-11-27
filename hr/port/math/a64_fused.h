// Verified against the ARM ARM pseudocode (FPNeg with AH = 0, FPMulAdd's operand negation, FPConvert's NaN
// payload) by line on 2026-11-27 with 28c / 28d: 0 deviations.
// The A64 sign-changing forms over a64_arith.h (FPCR.DN = 0, AH = 0: FPNeg flips a NaN's sign bit too):
//   fneg / fabs: the sign bit only;
//   fnmul n, m:     FPNeg(FPMul(n, m));
//   fmsub n, m, a:  FPMulAdd(a, FPNeg(n), m)        = a - n * m, fused;
//   fnmsub n, m, a: FPMulAdd(FPNeg(a), n, m)        = n * m - a, fused;
//   fnmadd n, m, a: FPMulAdd(FPNeg(a), FPNeg(n), m) = -a - n * m, fused.
// The double forms the sun shadow's LiSPSM fit uses (fadd / fsub / fmul / fdiv / fmsub d) and fcvt between the two
// (a NaN keeps its payload, made quiet). Each function is the instruction named, its operands in the instruction's
// order; fcvtzs / scvtf for 32-bit integers. Tested with the ports that use them (tests/sun_shadow_slice_body, tests/sun_shadow_lispsm_fit).
#pragma once

#include <bit>
#include <cmath>
#include <cstdint>

#include "port/math/a64_arith.h"

namespace hr::port::a64 {

inline float fneg(float v) { return std::bit_cast<float>(std::bit_cast<uint32_t>(v) ^ 0x80000000u); }
inline float fabs_(float v) { return std::bit_cast<float>(std::bit_cast<uint32_t>(v) & 0x7fffffffu); }
/// fnmul s, sn, sm
inline float fnmul(float n, float m) { return fneg(fmul(n, m)); }
/// fmsub s, sn, sm, sa
inline float fmsub(float n, float m, float a) { return fmadd(fneg(n), m, a); }
/// fnmsub s, sn, sm, sa
inline float fnmsub(float n, float m, float a) { return fmadd(n, m, fneg(a)); }
/// fnmadd s, sn, sm, sa
inline float fnmadd(float n, float m, float a) { return fmadd(fneg(n), m, fneg(a)); }

// ---- double ----------------------------------------------------------------------------------------------------

inline constexpr uint64_t kDefaultNaN64 = 0x7ff8000000000000ull;
inline bool is_nan(double x) { return (std::bit_cast<uint64_t>(x) & 0x7fffffffffffffffull) > 0x7ff0000000000000ull; }
inline bool is_snan(double x) { return is_nan(x) && !(std::bit_cast<uint64_t>(x) & 0x0008000000000000ull); }
inline double quiet(double x) { return std::bit_cast<double>(std::bit_cast<uint64_t>(x) | 0x0008000000000000ull); }
inline double or_default(double r) { return is_nan(r) ? std::bit_cast<double>(kDefaultNaN64) : r; }
inline bool nans2(double a, double b, double& out) {
    if (is_snan(a)) return out = quiet(a), true;
    if (is_snan(b)) return out = quiet(b), true;
    if (is_nan(a)) return out = a, true;
    if (is_nan(b)) return out = b, true;
    return false;
}
inline double dneg(double v) { return std::bit_cast<double>(std::bit_cast<uint64_t>(v) ^ 0x8000000000000000ull); }
/// fadd d, dn, dm
inline double dadd(double n, double m) { double o; return nans2(n, m, o) ? o : or_default(n + m); }
/// fsub d, dn, dm
inline double dsub(double n, double m) { double o; return nans2(n, m, o) ? o : or_default(n - m); }
/// fmul d, dn, dm
inline double dmul(double n, double m) { double o; return nans2(n, m, o) ? o : or_default(n * m); }
/// fdiv d, dn, dm
inline double ddiv(double n, double m) { double o; return nans2(n, m, o) ? o : or_default(n / m); }
/// fmadd d, dn, dm, da
inline double dmadd(double n, double m, double a) {
    const bool inf_zero = (std::isinf(n) && m == 0.0) || (n == 0.0 && std::isinf(m));
    if (is_nan(a) && !is_snan(a) && inf_zero) return std::bit_cast<double>(kDefaultNaN64);
    if (is_snan(a)) return quiet(a);
    if (is_snan(n)) return quiet(n);
    if (is_snan(m)) return quiet(m);
    if (is_nan(a)) return a;
    if (is_nan(n)) return n;
    if (is_nan(m)) return m;
    return or_default(std::fma(n, m, a));
}
/// fmsub d, dn, dm, da: da - dn * dm, fused
inline double dmsub(double n, double m, double a) { return dmadd(dneg(n), m, a); }
/// fcvtzs w, s (and fcvtzs s, s's 32-bit lane): toward zero, saturating, NaN 0
inline int32_t fcvtzs_w(float s) {
    if (is_nan(s)) return 0;
    if (s >= 2147483648.0f) return INT32_MAX;
    if (s <= -2147483648.0f) return INT32_MIN;
    return static_cast<int32_t>(s);
}
/// scvtf s, w (and scvtf s, s on a 32-bit lane): round to nearest
inline float scvtf_s(int32_t w) { return static_cast<float>(w); }
/// fcvt d, s: a NaN keeps its sign and payload (shifted up), made quiet
inline double fcvt_d(float s) {
    if (!is_nan(s)) return static_cast<double>(s);
    const uint32_t u = std::bit_cast<uint32_t>(s) | 0x00400000u;
    return std::bit_cast<double>((static_cast<uint64_t>(u >> 31) << 63) | 0x7ff0000000000000ull |
                                 (static_cast<uint64_t>(u & 0x007fffffu) << 29));
}
/// fcvt s, d: a NaN keeps its sign and the top of its payload, made quiet
inline float fcvt_s(double d) {
    if (!is_nan(d)) return static_cast<float>(d);
    const uint64_t u = std::bit_cast<uint64_t>(d) | 0x0008000000000000ull;
    return std::bit_cast<float>(static_cast<uint32_t>(u >> 63 << 31) | 0x7f800000u |
                                static_cast<uint32_t>((u >> 29) & 0x007fffffu));
}

}  // namespace hr::port::a64
