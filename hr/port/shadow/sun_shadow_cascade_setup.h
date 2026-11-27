// Verified against 0x80733120..0x80733614 (sun_shadow_cascade_setup, whole) by line on 2026-11-27: 0 deviations fixed
// sun_shadow_cascade_setup 0x80733120 (312 instructions, 0x80733120..0x80733618, whole)
// Test: hr/port/tests/sun_shadow_cascade_setup/ (emu.py runs the engine under unicorn, host.cpp compares).
//
// Translation unit: 0x80731040..0x80733620 (sun_shadow_view_update, cascade_planes_build 0x80731c40 (ported:
// cascade_planes_build.cpp), sun_shadow_cascade_ranges 0x80732f40 (verified), this function).
//
// One cascade record R (CascadeFitRecord) from the camera's view and projection: the near / far distances, the light
// basis (a hook), the frustum slice body (a hook), the copies of the camera matrices, the cull planes and the
// light-space boxes' reset. With the fit state's +0x70 byte 1: the LiSPSM fit (a hook) on the copies, then the planes
// of the camera slice [near, far] (its NDC z through the fitted projection) with the light direction -row 2 of the
// basis (unit, extruded), and the extreme corners of the basis-transformed NDC box. Otherwise: the planes of the light
// basis' own box (z -1..1, no light). The class functions the record carries (+0x38 the sphere function, +0x48 the
// box function) follow the same choice.
//
// Ported as cascade_record_setup on typed field models; shadow/sun_shadow_cascade_ranges.h keeps its untyped hook
// declaration (sun_shadow_cascade_setup), which an adapter maps here.
#pragma once

#include <cstdint>

#include "port/shadow/depth_shadow_types.h"

namespace hr::port::shadow {

// ---- hooks ----------------------------------------------------------------------------------------------------

/// f_80733620 (x0 the fit state, x1 R+0x158, x2 R+0x188, x3 the camera view): the light basis, when the record's
/// matrix calc type is not kType2. Ported: shadow/cascade_light_basis.cpp (README row 28a)
void cascade_light_basis(const CascadeFitState& state, float light_view[12], float light_proj[16],
                         const float camera_view[12]);
/// f_8356a8f0 (x0 the fit state, x1 R+0x158, x2 R+0x188, x3 [g_84c9e680]): the light basis for kType2; x3 is the
/// address of the up vector ((0, 0, 1) in the image). Ported: shadow/cascade_light_basis.cpp (README row 28b)
void cascade_light_basis_type2(const CascadeFitState& state, float light_view[12], float light_proj[16],
                               uint64_t g_84c9e680);
/// sun_shadow_slice_body 0x807352f0 (x0 R+0x80, x1 view, x2 proj, s0 near, s1 far): the slice body. Ported:
/// shadow/sun_shadow_slice_body.cpp (README row 28c; the singular-inverse frame residue passed as zeros, I)
void sun_shadow_slice_body(CascadeFitRecord& record, const float camera_view[12], const float camera_proj[16],
                           float near_distance, float far_distance);
/// sun_shadow_lispsm_fit 0x80733be0 (x0 R, x1 R+0x2e8, w2 1, x3 &g_83f4990c (an int32 1), d0 = d1 = 0): the plain box
/// fit of the light projection (type [g_84ca2d48][1] = 1) into R+0x238 / R+0x268 and R+0x618..0x627. Ported:
/// shadow/sun_shadow_lispsm_fit.cpp (README row 28d; hook left: graphics_depth_mode, [[g_84ca5858]]; the type-0
/// singular residue passed as zeros, I)
void sun_shadow_lispsm_fit(CascadeFitRecord& record, float* camera_view, uint32_t w2, const int32_t* x3, float s0,
                           float s1);

// ---- constants --------------------------------------------------------------------------------------------------

/// The class functions' code addresses (adrp + add; adj 0): R+0x38 the sphere function, R+0x48 the box function
constexpr uint64_t kFitSphereFn = 0x83566120u;        // fit type 1
constexpr uint64_t kFitBoxFn = 0x83566170u;
constexpr uint64_t kPlainSphereFn = 0x83566530u;      // otherwise
constexpr uint64_t kPlainBoxFn = 0x83566350u;
/// g_83f4990c's value (sun_shadow_lispsm_fit's x3 points at it)
inline constexpr int32_t kLispsmFitArg = 1;
/// g_83e604ac / g_83e60efc: the light direction's zero length and its infinite-length rescale (negating)
constexpr uint32_t kLightDirEpsilonBits = 0x29cccccdu;
constexpr uint32_t kLightDirRescaleBits = 0x9f13cd3bu;

/// sun_shadow_cascade_setup (x0 R, x1 the fit state, x2 the camera view (3x4), x3 its projection (4x4), s0 near,
/// s1 far, s2 F's same-point epsilon). g_84c9e680 is that global's value (kType2's basis hook only).
void cascade_record_setup(CascadeFitRecord& r, const CascadeFitState& state, const float camera_view[12],
                          const float camera_proj[16], float near_distance, float far_distance, float epsilon,
                          uint64_t g_84c9e680);

}  // namespace hr::port::shadow
