// Verified against 0x857513e0 .. 0x85751760 (+ math_round 0x85754d40 via PLT 0x8581d6f0) by exhaustive differential test on 2026-11-27: 0 deviations fixed (all 2^32 inputs, both outputs bitwise, qemu FPCR = 0, port built for aarch64 and for x86-64; hr/port/tests/sincosf/)
// The engine's single-precision sine and cosine, math_sincosf 0x857513e0..0x85751760 (the sdk module's libm
// sincosf), with its callee math_round 0x85754d40 (frinta, reached through the PLT stub 0x8581d6f0). It is the Arm
// optimized-routines sincosf: |x| < pi/4 a polynomial in double with the table g_85c7f960, |x| < 120 a reduction by
// pi/2 with round(), larger finite |x| a 2/pi multiply in fixed point with the 24-word table g_85c7fa10; one rounding
// to float per output. A host libm sincosf rounds differently, so ports call this one.
#pragma once

namespace hr::port::math {

/// The engine's sincosf: *s = sin x, *c = cos x. Zero and denormal inputs give *s = x, *c = 1; inf / NaN give a NaN
/// in both (see sincosf.cpp for which NaN). No errno, no call besides round().
void math_sincosf(float x, float* s, float* c);

}  // namespace hr::port::math
