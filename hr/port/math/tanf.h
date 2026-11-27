// Verified against 0x8575c7f0..0x8575c95c, 0x857545f0..0x85754658 and 0x85753b70..0x85753cd4 by line on 2026-11-27:
//   1 deviation fixed (x - x for ±inf / NaN, in math_tanf's B12 and the reduction's B5, was the host's subtraction: x86
//   gives the default NaN 0xffc00000 for inf - inf, A64 0x7fc00000; now a64::fsub). The coefficients and the k·pi/2
//   tables read from the image match. Tested by emulation: hr/port/tests/frustum_set, the tanf cases.
//
// Ports: math_tanf 0x8575c7f0 (92 instructions; the sdk module's libm tanf, 171 callers), its kernel f_857545f0
// (27 instructions, musl's __tandf) and its argument reduction f_85753b70 (90 instructions, musl's __rem_pio2f).
// The reduction's large-argument path (|x| >= 0x4dc90fdb, about 4.2e8) calls f_857528c0 (1177 instructions, musl's
// __rem_pio2_large), ported in math/rem_pio2_large.cpp.
//
// Translation unit: three sdk libm functions (not neighbours of each other). It is musl's tanf: |x| <= pi/4 the
// kernel directly, |x| <= 9pi/4 one subtraction of k·pi/2 (k = 1..4) in double, else the reduction by pi/2; one
// rounding to float at the end. A host libm tanf rounds differently, so ports call this one.
#pragma once

#include <cstdint>

namespace hr::port::math {

/// The engine's tanf: tiny |x| (exponent below 0x73) and ±0 give x; ±inf / NaN give x - x
float math_tanf(float x);

/// f_857545f0 (musl __tandf): tan of a reduced double x, or -1/tan when odd != 0; one rounding to float
float math_tandf(double x, int32_t odd);

/// f_85753b70 (musl __rem_pio2f): *y = x - n·pi/2 in double, returns n
int32_t math_rem_pio2f(float x, double* y);

/// f_857528c0 (musl __rem_pio2_large(x, y, e0, nx, prec)), reached for |x| >= 0x4dc90fdb only: math/rem_pio2_large.cpp
int32_t math_rem_pio2_large(const double* x, double* y, int32_t e0, int32_t nx, int32_t prec);

}  // namespace hr::port::math
