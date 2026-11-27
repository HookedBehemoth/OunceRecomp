// Verified against 0x807352f0..0x80735d6c, 0x80735d70..0x80736420 and math_mtx44_inverse 0x802a5b60..0x802a5e1c on
// 2026-11-27 (coverage-driven: reached 1274 / 1277; unreached read by line: 0x80735d4c..0x80735d54, the math_sqrtf
// call, unreachable; hooks, NaN ops, widths read): 1 deviation fixed (the list count's add w8, w8, #1 at
// 0x80735de0.. was a signed int32 overflow, now wraps).
// sun_shadow_slice_body 0x807352f0 (672 instructions, 0x807352f0..0x80735d6c, whole) with
// shadow_body_box_faces f_80735d70 (429, 0x80735d70..0x80736420, whole); math_mtx44_inverse 0x802a5b60 native
// (math/mtx44_inverse.cpp); math_sqrtf 0x83c61d40 unreachable (B42: fsqrt of a value > 0 that is not NaN).
// Test: hr/port/tests/sun_shadow_slice_body/ (emu.py runs the engine under unicorn, host.cpp compares).
//
// Defines sun_shadow_cascade_setup.h's hook sun_shadow_slice_body (x0 R+0x80, x1 the camera view, x2 its projection,
// s0 near, s1 far). Callers: sun_shadow_cascade_setup only (f_80735d70 also from f_807329e0).
//
// The camera's frustum slice [near, far] as a convex body (ShadowBody, R+0x80):
//   B0: the NDC depths z0 = (p11 - p10·near) / (p15 - p14·near), z1 the same with far (fmsub, fdiv); the corners
//     (-1, -1), (1, -1), (1, 1), (-1, 1) at z0, then at z1; math_mtx44_inverse(proj) into the frame; the view's 3x4
//     inverse by cofactors (det = V2·c02 + (V0·c00 + V1·c01), fused) unless det == 0 (b.eq: NaN goes on);
//   B2..B3: each corner through the inverse projection, every element divided by w first (w = M15 + (M14 z +
//     (M12 x + M13 y))), into body +0x4c + 0xc·i;
//   B4..B41: the diameter (+0xac): the largest of the 28 squared corner distances ((dy², then dx², then dz², fused),
//     NaN never taken, 0 when none is above 0), its square root when above 0 (the max over corner 0's seven first,
//     then the 21 others; the extra conditional store of B16..B37 writes the same value);
//   B41: each corner through the view's inverse (t + (r2 z + (r0 x + r1 y)), fused);
//   f_80735d70: the box's six faces (0123, 7654, 0374, 5621, 6732, 1045) appended to lists[current ^ 1] (each polygon
//     zeroed over its capacity, then four vertices; an index at or past a capacity takes slot 0), then current
//     flipped (bit 0 only) and the old list's count cleared.
// A singular projection or view leaves the frame's slots as they were (math_mtx44_inverse writes nothing; B43 skips
// the cofactors): the port takes those slots as SliceBodyFrame; the setup hook passes zeros. I: with S the setup's
// sp, the slots are S-0x144..S-0x115 (view) and S-0x110..S-0xd1 (proj). Last writers before the call: on the
// light basis path f_80733620 (sp = S-0x110) the proj slots are its look-at object (sp+0 [x8] the vtable+0x10 pointer,
// sp+8..0x37 the look-at's 3x4 result, sp+0x38 / 0x3c s15 / s8) when it reaches 0x807337ac..0x80733850, while the
// view slots lie below its frame and its callees (libc_memcpy, sead_look_at_camera_update) use no stack: the residue
// of the setup's caller; on the kType2 path f_8356a8f0 -> sun_shadow_light_look_at f_80730ec0 (sp = S-0x150) the view
// slots are its sp+0xc..0x3b (look-at result words 1..11, then the low word of [sp+0x38]) and the proj slots its
// sp+0x40..0x7f (0x80730f18..0x80730fd4's stores).
//
// hr/shadows.cpp's slice_corners (0x80735318..0x80735cc8) derives the same corners with host arithmetic (x86 NaN
// results), returns false (no corners) on a singular projection or view where the engine goes on with the frame's
// residue, takes hr/sky.cpp's inverse4 for math_mtx44_inverse, and has no diameter and no faces (f_80735d70).
#pragma once

#include "port/shadow/depth_shadow_types.h"

namespace hr::port::shadow {

/// The frame slots read when an inverse is singular (the stack residue at the call; zeros from the setup hook)
struct SliceBodyFrame {
    float view_inverse[12] = {};          // sp+0x4c..+0x7b, in the frame's order: r1 r2 r5 r6 r0 r10 r9 r4 r8 r3 r7 r11
    float proj_inverse[16] = {};          // sp+0x80..+0xbf: the 4x4 inverse, row-major
};

/// f_80735d70 (x0 the body): the box faces of the body's corners, then the list flip
void shadow_body_box_faces(ShadowBody& body);

/// sun_shadow_slice_body 0x807352f0 on the body itself (the hook sun_shadow_slice_body passes record.body and zeros)
void slice_body_build(ShadowBody& body, const float camera_view[12], const float camera_proj[16], float near_distance,
                      float far_distance, const SliceBodyFrame& frame);

}  // namespace hr::port::shadow
