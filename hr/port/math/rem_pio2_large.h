// UNVERIFIED (tested by emulation: hr/port/tests/rem_pio2_large; line verification pending)
//
// Ports: f_857528c0 (1177 instructions, musl's __rem_pio2_large; called by math_rem_pio2f f_85753b70 for
// |x| >= 0x4dc90fdb, and by f_85752500 / f_85753ce0, the double and long double reductions), scalbn 0x8575b9a0
// (48 instructions, musl's scalbn) and math_floor 0x85754c00 (2 instructions: frintm d0, d0).
//
// Translation unit: sdk libm (musl). The function is musl's __rem_pio2_large compiled with contraction: the sums
// x[j]·f[..] and PIo2[k]·q[..] are fmadd chains (j and k ascending, from +0.0), the 24-bit split z - 2^24·fw and the
// trim z - 8·floor(z / 8) are fmadd with the negated constant; the rest (the distill's z = q[j-1] + fw, the
// compressions) are plain fadd / fsub in musl's order. Tables: init_jk g_85b55cb0 {3, 4, 4, 6}, ipio2 g_85c7fb50
// (int32, 24 bits each), PIo2 g_85c80618 (8 doubles). The float to int conversions are fcvtzs (toward zero,
// saturating).
#pragma once

#include <cstdint>

namespace hr::port::math {

/// f_857528c0 (x, y, e0, nx, prec): y[0..] = the 24-bit chunks x[0..nx-1] (scaled by 2^e0) reduced by pi/2 in
/// prec + 1 parts' precision (prec 0: y[0]; 1 / 2: y[0], y[1]; 3: y[0..2]); returns n & 7
int32_t math_rem_pio2_large(const double* x, double* y, int32_t e0, int32_t nx, int32_t prec);

/// scalbn 0x8575b9a0 (musl): x · 2^n through at most three multiplications (2^1023 twice, or 2^-969 twice, then
/// 2^n with n clamped)
double math_scalbn(double x, int32_t n);

}  // namespace hr::port::math
