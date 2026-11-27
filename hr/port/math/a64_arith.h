// The A64 single-precision arithmetic instructions with their NaN results (FPCR.DN = 0, FZ = 0, round to nearest),
// for ports whose inputs may be NaN or produce one. The host computes the value; only the NaN cases differ from the
// host's (x86 gives the negative default NaN 0xffc00000 and its own operand order):
//   a NaN operand: the first signalling NaN in operand order, else the first quiet NaN, made quiet (ARM ARM
//     FPProcessNaNs / FPProcessNaNs3);
//   a NaN produced from non-NaN operands: the default NaN 0x7fc00000;
//   fmadd with a quiet NaN addend and an inf x 0 product: the default NaN (FPMulAdd).
// Each function is the instruction named, its operands in the instruction's order. fminnm / fmaxnm (added
// 2026-11-27, ARM ARM FPMinNum / FPMaxNum over FPMin / FPMax) are covered by tests/a64_arith too.
// Verified against the ARM ARM pseudocode (FPProcessNaN / FPProcessNaNs / FPProcessNaNs3 operand priority: signalling
// before quiet, each in operand order, fmadd's addend first; FPDefaultNaN 0x7fc00000 with DN = 0; FPMulAdd's inf x 0
// with a quiet NaN addend giving the default NaN, a signalling addend taking FPProcessNaNs3) by line on 2026-11-27:
// 0 deviations fixed. Host assumptions: SSE arithmetic (a NaN's bits pass through), no FTZ / DAZ, a correctly rounded
// std::fma. Differential test: tests/a64_arith (the six instructions under unicorn, FPCR 0).
#pragma once

#include <bit>
#include <cmath>
#include <cstdint>

namespace hr::port::a64 {

inline constexpr uint32_t kDefaultNaN = 0x7fc00000u;

inline bool is_nan(float x) { return (std::bit_cast<uint32_t>(x) & 0x7fffffffu) > 0x7f800000u; }
inline bool is_snan(float x) { return is_nan(x) && !(std::bit_cast<uint32_t>(x) & 0x00400000u); }
inline float quiet(float x) { return std::bit_cast<float>(std::bit_cast<uint32_t>(x) | 0x00400000u); }
inline float default_nan() { return std::bit_cast<float>(kDefaultNaN); }
inline float or_default(float r) { return is_nan(r) ? default_nan() : r; }

/// FPProcessNaNs for two operands: true with the result when either is NaN
inline bool nans2(float a, float b, float& out) {
    if (is_snan(a)) return out = quiet(a), true;
    if (is_snan(b)) return out = quiet(b), true;
    if (is_nan(a)) return out = a, true;
    if (is_nan(b)) return out = b, true;
    return false;
}

/// fadd s, sn, sm
inline float fadd(float n, float m) { float o; return nans2(n, m, o) ? o : or_default(n + m); }
/// fsub s, sn, sm
inline float fsub(float n, float m) { float o; return nans2(n, m, o) ? o : or_default(n - m); }
/// fmul s, sn, sm
inline float fmul(float n, float m) { float o; return nans2(n, m, o) ? o : or_default(n * m); }
/// fdiv s, sn, sm
inline float fdiv(float n, float m) { float o; return nans2(n, m, o) ? o : or_default(n / m); }
/// fsqrt s, sn
inline float fsqrt(float n) { return is_nan(n) ? quiet(n) : or_default(std::sqrt(n)); }
/// fmadd s, sn, sm, sa: sa + sn * sm, fused
inline float fmadd(float n, float m, float a) {
    const bool inf_zero = (std::isinf(n) && m == 0.0f) || (n == 0.0f && std::isinf(m));
    if (is_nan(a) && !is_snan(a) && inf_zero) return default_nan();
    if (is_snan(a)) return quiet(a);
    if (is_snan(n)) return quiet(n);
    if (is_snan(m)) return quiet(m);
    if (is_nan(a)) return a;
    if (is_nan(n)) return n;
    if (is_nan(m)) return m;
    return or_default(std::fma(n, m, a));
}

/// FPMinNum / FPMaxNum: a quiet NaN against an operand that is not a quiet NaN becomes +inf (min) / -inf (max), then
/// FPMin / FPMax: FPProcessNaNs (so a signalling NaN wins, quieted), else the smaller / larger, -0 below +0
inline float fminmax_nm(float n, float m, bool max) {
    const float k = max ? -INFINITY : INFINITY;
    const bool qn = is_nan(n) && !is_snan(n), qm = is_nan(m) && !is_snan(m);
    if (qn && !qm) n = k;
    else if (!qn && qm) m = k;
    float o;
    if (nans2(n, m, o)) return o;
    if (n == 0.0f && m == 0.0f) return (std::signbit(n) != max) ? n : m;   // min: -0 if either; max: +0 if either
    return max ? (n > m ? n : m) : (n < m ? n : m);
}
/// fminnm s, sn, sm
inline float fminnm(float n, float m) { return fminmax_nm(n, m, false); }
/// fmaxnm s, sn, sm
inline float fmaxnm(float n, float m) { return fminmax_nm(n, m, true); }

}  // namespace hr::port::a64
