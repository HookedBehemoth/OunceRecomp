// Verified against 0x85750910 .. 0x857509e8 (+ tails 0x85750aa0, 0x85750ac0) by exhaustive differential test on 2026-11-27: 0 deviations fixed (all 2^32 inputs bitwise, qemu FPCR = 0; hr/port/tests/logf/)
// The engine's single-precision natural log, math_logf 0x85750910..0x857509e8 (the sdk module's libm logf, reached
// through the PLT stub 0x83c61db0), with its error tails f_85750aa0 (division by zero) and f_85750ac0 (invalid).
// It is the Arm optimized-routines logf: a 16-entry table of (1/c, log c) at g_85c7e6a0, a degree-3 polynomial in
// double precision, one rounding to float at the end. A host libm logf rounds differently, so ports call this one.
#pragma once

namespace hr::port::math {

/// The engine's logf: log(1) = +0, log(±0) = -inf, log(+inf) = +inf, a negative or NaN input NaN (see logf.cpp for
/// which NaN); denormal inputs are scaled by 2^23 first.
float math_logf(float x);

}  // namespace hr::port::math
