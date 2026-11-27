// Verified against 0x802a5b60..0x802a5e1c on 2026-11-27 (coverage-driven: reached 176 / 176; every arithmetic
// instruction's operands compared with the listing mechanically; hooks none, NaN ops, widths read): 0 deviations.
// The adjugate's operand order is observable only through out[14] (fnmul s2, s6, s1): every other output is
// fmul(1/det, x) with a NaN det whenever an intermediate is NaN.
// math_mtx44_inverse 0x802a5b60 (176 instructions, 0x802a5b60..0x802a5e1c, whole; a leaf)
// Test: hr/port/tests/sun_shadow_slice_body/ (alone and inside sun_shadow_slice_body).
//
// The general 4x4 inverse (row-major) by 2x2 cofactors, float32 with the code's fused multiply-adds, A64 NaN results.
// The determinant (B0) compared with 0 (b.eq: a NaN determinant is not 0): 0 leaves out untouched and returns false;
// otherwise out = the adjugate times 1 / det and true (cset ne). 17 callers, among them sun_shadow_slice_body,
// sun_shadow_lispsm_fit and sky_draw. hr/sky.cpp's inverse4 is a transcription of the same code with host arithmetic
// (its NaN results are x86's).
#pragma once

namespace hr::port::math {

/// math_mtx44_inverse (x0 out, x1 m): false (out untouched) when the determinant is 0
bool mtx44_inverse(float out[16], const float m[16]);

}  // namespace hr::port::math
