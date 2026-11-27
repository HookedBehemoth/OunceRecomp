// Verified against 0x80733be0..0x80734f50, 0x80734f60..0x807350c4, 0x807350e0..0x807352e8 and 0x834a6160..0x834a6244
// on 2026-11-27 (coverage-driven: reached 1521 / 1524; unreached read by line: 0x80734d2c..0x80734d34, the
// math_sqrtf call, unreachable: its fsqrt operand is lo·hi, and b.lt B47 at 0x80734a14 leaves on a NaN or negative
// product, so the fsqrt is never NaN; hooks, NaN ops, widths read): 0 deviations. The type table
// [g_84ca2d48] = 0x83f0f780 holds (0, 1, 2) in the image; the depth word is ldr w9, [[g_84ca5858]] (0x80733fbc),
// cmp w9, #1 (b.eq: the row (0, 0, 0.5, 0.5)); f_834a6160 takes it when byte obj+0xb == 2 (B45 stores 2 at
// sp+0x16b). I confirmed: on B60 (det == 0, 0x8073415c) s16 = c02 and s17 = CV[2] (0x80734124) hold, s25..s31
// are sun_shadow_body_nearest's or the entry's, s14 / s15 and sp+0xbc / sp+0x218.. the entry's; the type-0
// caller f_807329e0 calls this first and writes none of them, so they are its callers' residue (U past that;
// libc_memcpy is an SDK import, so its SIMD use is not readable: the port assumes it leaves v16..v31).
// sun_shadow_lispsm_fit 0x80733be0 (1245 instructions, 0x80733be0..0x80734f54, whole) with
// sun_shadow_body_nearest 0x80734f60 (90, whole), shadow_body_light_box f_807350e0 (131, whole) and the frustum matrix
// f_834a6160 (58, whole) as sead_persp_proj_inline_a 0x8025b910 dispatches it for this call's projection object;
// math_mtx44_inverse (math/mtx44_inverse.cpp) and sead_look_at_camera_update (math/look_at.cpp) ported;
// math_sqrtf (B49) unreachable (the root of a value that is not NaN and not below 0).
// Test: hr/port/tests/sun_shadow_lispsm_fit/ (emu.py runs the engine under unicorn, host.cpp compares).
//
// Defines sun_shadow_cascade_setup.h's hook sun_shadow_lispsm_fit. Callers: sun_shadow_cascade_setup (w2 1, x3
// &g_83f4990c, 0, 0), sun_shadow_record_refit f_807318b0 (the same) and f_807329e0 (w2 = R+0x70 == 2 ? 2 : R+0x70 == 1, x3 its sp+0x10).
// The type is [g_84ca2d48][w2] when w2 <u 3, else [..][0]; the table holds 0, 1, 2.
//
// Type 0 (the LiSPSM warp; B22..B52, B60, B61): L = unit(-camera view row 2) (0 at or under 9.09e-14, the
// infinite-length rescale by -3.13e-20); the body's nearest view-space point (sun_shadow_body_nearest on a copy of
// the view); the view's 3x4 inverse (cofactors; det == 0 leaves the registers: B25's CV[2] / c02, the nearest's
// last-vertex registers, else the entry's: I); the light point L through the light view and projection and its unit post-projection xy (exit to the plain fit at or under the
// epsilon or not above 0); a LookAt from the origin toward (x, 0·inv, y) with up (0, 1, 0) to R+0x1c8; the body's
// box through the light view and H (the y/z-swapped LookAt times the light projection; f_807350e0); the inverse of
// M (LookAt times the light projection product) at sp+0x218 (singular: the frame's residue, I); the camera direction
// through it (unit, exits as above); the nearest point through the view inverse, the light view and H; the n
// (B42..B44: n = d/(z1-z0)·(z0+sqrt(max(z0, near+|a0|)·min(z1, far-|a1|))) with the far / near distances R+0x144 /
// R+0x154); the frustum (n, n+d, ±1) times the translation to the near plane to R+0x1f8; then the new light
// projection (each product with its zero terms fused as the engine does), and the plain fit below on it. Any exit
// before B45 runs the plain fit on the record's light projection.
// Types 1 and 2 (the plain box fit, B1..B21, B53..B59): the body's current polygon list through the light view and
// projection (each element over w first), min / max per axis (NaN never taken); none or an empty axis (min > max)
// writes nothing. Type 2 with the fit byte R+0x614 bit 0: the box's x / y centred on the body's diameter (R+0x12c)
// and R+0x618 / R+0x620 the offset / scale, the offsets snapped to x3's texel grid (x3[0] / 2, x3[1] / 2;
// floor through fcvtzs). Else R+0x618 0, R+0x620 1, R+0x61c 0, R+0x624 1. The scale-offset rows times the light
// projection, then the depth row ([[g_84ca5858]] == 1: (0, 0, 0.5, 0.5); else (0, 0, 1, 0)) to R+0x268, and the
// light view copied to R+0x238.
//
// hr/shadows.cpp derives the n (0x80734104..0x80734a1c) and the warp itself in host arithmetic; it has no fallback
// to the plain fit, no snap, no depth-mode row, and no box offset / scale (R+0x618..).
#pragma once

#include <cstdint>

#include "port/shadow/depth_shadow_types.h"

namespace hr::port::shadow {

/// The registers and frame slots the type-0 path reads without writing them first (only on a singular inverse)
struct LispsmFitResidue {
    /// The entry's s14 s15 s25 s26 s27 s28 s29 s30 s31 (B60: the view inverse's other elements when det == 0; its
    /// s16 / s17 slots hold B25's c02 / CV[2] there, and s25..s31 are sun_shadow_body_nearest's last vertex
    /// registers when it reached one, so the entry's are read only when it reached none)
    float s14 = 0, s15 = 0, s25 = 0, s26 = 0, s27 = 0, s28 = 0, s29 = 0, s30 = 0, s31 = 0;
    float sp_bc = 0;                       // sp+0xbc: the view inverse's row 2 translation
    float inverse[16] = {};                // sp+0x218: math_mtx44_inverse's output (left as it was when singular)
};

/// sun_shadow_body_nearest 0x80734f60 (x0 the body, x1 a 3x4 view): the body's view-space vertices nearest the
/// viewer (greatest z), averaged over those within tol (body +0xb0 = R+0x130) of the running best; (-FLT_MAX ×3)
/// for an empty list
void shadow_body_nearest(const ShadowBody& body, float tol, const float view[12], float out[3]);

/// f_807350e0 (x0 the body, x1 the box (min xyz, max xyz; updated), x2 a 4x4, x3 a 3x4): the body's current list
/// through x3 then x2 (each element over w), the box grown by it (NaN never taken)
void shadow_body_light_box(const ShadowBody& body, float box[6], const float proj[16], const float view[12]);

/// f_834a6160 for an object with the flags +0xa 0 and +0xb 2: sead's frustum matrix (near, far, top, bottom, left,
/// right); depth_mode is [[g_84ca5858]] (0: -1..1, 1: 0..1, else +0x28 / +0x2c stay 0)
void frustum_proj_matrix(float near, float far, float top, float bottom, float left, float right,
                         uint32_t depth_mode, float out[16]);

/// sun_shadow_lispsm_fit 0x80733be0 (x0 R, x1 the camera view, w2 the type index, x3 the snap's texel pair, s0 / s1
/// the near / far margins); depth_mode [[g_84ca5858]]
void lispsm_fit(CascadeFitRecord& r, const float camera_view[12], uint32_t w2, const int32_t x3[2], float s0, float s1,
                uint32_t depth_mode, const LispsmFitResidue& residue);

// ---- hooks ----------------------------------------------------------------------------------------------------

/// [[g_84ca5858]] (the word at 0x84e9f6c0): the graphics depth mode, 1 for the 0..1 clip range (sun_shadow_lispsm_fit
/// reads it through the hook sun_shadow_lispsm_fit)
uint32_t graphics_depth_mode();

}  // namespace hr::port::shadow
