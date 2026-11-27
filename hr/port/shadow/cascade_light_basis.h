// f_80733620 (cascade_light_basis; 231 instructions, 0x80733620..0x807339bc, whole); f_8356a8f0
// (cascade_light_basis_type2; 76, 0x8356a8f0..0x8356aa1c, whole) with its callees f_8356aa20 (43, whole; inlined in
// f_80733620 as B2..B7), f_8356aad0 (33, whole; f_80733620's B8 / B22) and f_80730ec0 (light_view_look_at; 95, whole);
// f_807339c0 (math/look_at.cpp) native
// Verified against 0x80733620..0x807339bc, 0x8356a8f0..0x8356aa1c, 0x8356aa20..0x8356aacc, 0x8356aad0..0x8356ab50 and
// 0x80730ec0..0x80731038 by line on 2026-11-27: 0 deviations fixed. f_80733620's B24 (the infinite-length up) is
// unreachable: c is a unit vector, 0, a NaN vector or the fallback, never of infinite length. The fadd order of at
// (d + eye here, eye + d in f_80730ec0) is unobservable: at only feeds f_807339c0's compares (unordered either way)
// and eye - at, where a NaN eye component (always quiet) wins over the at component.
// Test: hr/port/tests/cascade_light_basis/ (emu.py runs the engine under unicorn, host.cpp compares).
//
// Defines sun_shadow_cascade_setup.h's hook cascade_light_basis (x0 the fit state F+0x152c, x1 R+0x158, x2 R+0x188,
// x3 the camera view; called when the record's matrix calc type is not kType2).
//
// With x1 non-null and the fit state's +0x70 bit 0 set: the light view is a LookAt camera's matrix (f_807339c0) with
//   eye = the state view's eye, -(R^T t) (fnmul / fmsub / fmadd per axis, the rows' x then y then z products),
//   at  = eye + d, d = -unit(state view row 2),
//   up  = unit(c), c = -unit(camera view row 2); when |d x c| < 2^-23 (b.mi), c = (0, 1, 0) when
//         sqrt(d.x^2 + d.z^2) > |d.y|, else (0, 0, 1) (B22);
// the camera's matrix starts as the identity (g_84c9dee0), which stays when eye == at. Each unit vector: 0 at or under
// 9.09e-14 (g_83e604ac), an infinite length rescaled first (d and c: the loaded row times g_83e60efc = -3.13e-20, the
// negation in the scale; up: g_83e60ccc = +3.13e-20), the squares y, x, z in order.
// Otherwise (x1 null or bit 0 clear): x1 (when non-null) = the state's view. Either way x2 (when non-null) = the
// state's projection (+0x30..+0x6f).
//
// hr/shadows.cpp's sun_light_basis derives the same rotation (z = the light direction, y = the camera's -row 2 made
// orthogonal to z, x = y x z: equal to the LookAt's x = unit(up x z), y = z x x up to rounding) but without the
// translation (the engine's rows carry -(axis . eye), eye from the state view), without the parallel fallback and
// without the pass-through when bit 0 is clear.
//
// f_8356a8f0 (kType2): the same with up = the vector x3 points at ([g_84c9e680]: (0, 0, 1) in the image) in place of
// the camera's row (f_8356aad0 picks (0, 1, 0) / (0, 0, 1) ([g_84c9e518] / [g_84c9e680]) the same way when d is
// parallel to it), at = eye + d added the other way round (fadd eye, d: f_80730ec0), and the same pass-through.
// hr/shadows.cpp has no counterpart (it does not model kType2).
#pragma once

#include "port/shadow/sun_shadow_cascade_setup.h"

namespace hr::port::shadow {

/// f_80730ec0 (x0 out, x1 eye, x2 dir, x3 up): the LookAt view with at = eye + dir and up = unit(up); the matrix
/// starts as the identity (kept when eye == at). Callers f_8356a8f0 and f_80730cc0
void light_view_look_at(float out[12], const float eye[3], const float dir[3], const float up[3]);

// cascade_light_basis (f_80733620) and cascade_light_basis_type2 (f_8356a8f0, x3 the address of the up vector) are
// declared in sun_shadow_cascade_setup.h.

}  // namespace hr::port::shadow
