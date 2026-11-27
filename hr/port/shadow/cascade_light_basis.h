// UNVERIFIED f_80733620 (cascade_light_basis; 231 instructions, 0x80733620..0x807339bc, whole); with f_807339c0
// (math/look_at.cpp) native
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
#pragma once

#include "port/shadow/sun_shadow_cascade_setup.h"
