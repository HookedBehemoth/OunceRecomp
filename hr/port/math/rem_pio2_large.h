// Verified against 0x857528c0..0x85753b6c, 0x8575b9a0..0x8575ba60 and 0x85754c00 by line on 2026-11-27: 0 deviations
//   fixed. Every fmadd is a std::fma here and nothing else fuses: the x·f sums (0x85752b5c..0x85752bc0, 0x85752bf0, and
//   the recompute's 0x857533cc..0x85753408, 0x85753438), the PIo2·q sums (0x857536d0..0x8575370c, 0x8575374c), the
//   24-bit split fw·(-2^24) + z (0x85752d18.., 0x85752e38, 0x857534b0) and the trim floor(z/8)·(-8) + z (0x85752e6c);
//   there is no fmsub / fnmsub. The 8-wide unrolled loops (recompute, carry, the zero OR, the q scale, the sums, the
//   prec-3 compressions) and the nx <= 0 / short (jk + nx <= 3) blocks read by line: the same order and operands as
//   the scalar loops. The tables (init_jk, ipio2 690 words, PIo2) equal the image.
//   NaN: none can reach the outputs. Every operand is a finite 24-bit chunk or derived from them (no x - x, 0/0,
//   inf - inf, 0·inf); all three callers return before the call for an inf / NaN argument (0x85753c18, 0x857525d4,
//   0x85753ef0), so the host's default NaN never arises.
//   Reach from tanf (nx = 1, prec 0, e0 5..104): all 834072613 inputs |x| >= 0x4dc90fdb run through this port give
//   jz <= 5, so the jz >= 7 / 8 unrolled loops are not reached from tanf.
//   C: fq is zeroed (the engine reads its stack only for jz < 0, which no input reaches); f[] / ipio2 indices past the
//   arrays (nx <= 0 with a recompute; jv + jz >= 690) are outside the callers' range (the engine reads its stack / the
//   data after the table there).
//   Tested by emulation: hr/port/tests/rem_pio2_large.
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
