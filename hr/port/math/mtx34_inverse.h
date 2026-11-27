// UNVERIFIED (tested inside tests/cascade_record_fit, which runs it as the image's code). mtx34_inverse 0x8035d5a0 (61
// instructions, 0x8035d5a0..0x8035d690, whole; a leaf; 166 callers).
//
// The 3x4 inverse (row-major, rows (x, y, z, t)) by cofactors, float32 with the code's fused forms, A64 NaN results.
// The determinant compared with 0 (b.eq: a NaN determinant is not 0): 0 leaves out untouched and returns false;
// otherwise out = the adjugate times 1 / det, the translation column -(R^-1 · t), and true (cset ne). Every input is
// read before the first store, so out may be m. hr/palette.cpp's mtx34_inverse is a host-arithmetic transcription of
// the same code (its NaN results are x86's). Reads no game state.
#pragma once

namespace hr::port::math {

/// mtx34_inverse (x0 out, x1 m): false (out untouched) when the determinant is 0
bool mtx34_inverse(float out[12], const float m[12]);

}  // namespace hr::port::math
