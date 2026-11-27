// UNVERIFIED. The cascade records' per-view fit after the light basis: f_80732900 (cascade_records_fit; 51
// instructions, 0x80732900..0x807329cc, whole), f_807329e0 (cascade_record_fit; 342, 0x807329e0..0x80732f38, whole),
// f_83566090 (record_box_merge; 36, whole), and the body clips f_83566c90 (28), f_83566d00 (71), f_83566e20 (101),
// f_83566fc0 (136) (whole). Test: hr/port/tests/cascade_record_fit/.
// Callers: view_slots_shadow_bind 0x803594d0 (x0 F, per view before the cascade cameras are bound) and one more bl.
//
// f_80732900 (x0 F): for each cascade k < F+0x250 (signed, from 1; the count read once) f_807329e0 (R_k, F+0x408 /
// F+0x310, F+0x428 / F+0x310 (sdiv: a zero divisor gives 0), s0, s1), R_0 = [F+0x390] (not clamped), R_k =
// [F+0x390] + 0x628 · (k < F+0x388 ? k : 0); s0 = F+0x2d0 for k = 0, else +0; s1 = F+0x2f0 for the last k, else +0
// (fcsel eq).
//
// f_807329e0 (x0 R, w1, w2, s0, s1):
//  1. VP = light_proj (R+0x188) times light_view (R+0x158, rows (x, y, z, t) with (0, 0, 0, 1) below): row i =
//     fadd((0, 0, 0, p[i][3]), fmla(fmla(fmul(view row 0, p[i][0]), view row 1, p[i][1]), view row 2, p[i][2])) (the
//     zero lanes' fadd makes -0 +0). The union box R+0x478 = (FLT_MAX ×3, -FLT_MAX ×3).
//  2. For k = 0..5: when boxes[k] is not empty (no min > max; b.le / b.gt, so NaN counts as not empty), the record's box
//     function (R+0x48, a pointer to member; a hook) maps it into a box reset to (FLT_MAX ×3, -FLT_MAX ×3), merged into
//     boxes[6 + k] by f_83566090; then boxes[6 + k] is merged into the union (min: when the union's > (b.gt), max:
//     when the union's < (b.mi); NaN keeps the union's).
//  3. When the union is not empty (no min > max, NaN not empty): fit type R+0x614 == 1:
//     f_83566e20 (body, union, mtx34_inverse (light_view), 0xfe); else f_83566d00 (body, union,
//     math_mtx44_inverse (VP') in place, 0xff) with VP' = step 1's product recomputed. The inverses' outputs when
//     singular are the stack's earlier contents (U: the port's scratch starts at 0 and holds the last box function
//     output at its first 6 floats, as the engine's sp+0x10 does).
//  4. The body's current polygon list (lists[current < 2 ? current : 0]) word +0 <= 0 (signed): shadow_body_box_faces.
//  5. R+0x614 bit 0 clear: f_83566c90 (body, VP).
//  6. sun_shadow_lispsm_fit (R, R+0x2e8, w2' = (R+0x70 == 2 ? 2 : R+0x70 == 1), &{w1, w2}, s0, s1).
//  7. R+0x2a8 = B times (planes_proj (R+0x268) times light_view) (the same product form; B's rows by fmul + 3 fmla
//     over the product's rows), B by the depth mode [[g_84ca5858]]: 0: g_83f499fc (z · 0.5 + 0.5), 1: g_83f499bc (z
//     kept), else [g_84ca7930] (a hook; the identity 0x83f1ba58 in the image).
//
// f_83566fc0 (x0 body, x1 8 corners, w2 mask): for face k = 0..5 with mask bit k, corners (a, b, c) =
// (0 1 5) (3 7 6) (0 3 2) (5 6 7) (4 7 3) (1 2 6) (g_83f49914): n = unit(unit(Pc - Pa) × unit(Pb - Pa)); when
// |n| > 0 (b.le skips, also a NaN) and |n·n - 1| <= 1.1920929e-6 (b.ls; NaN skips): d = n · Pa, the plane (n, d),
// negated whole when n · (P0 + P6) / 2 > d (ordered), into f_835671e0 (body, plane) (the hook shadow_body_clip).
// f_83566d00 (body, box, 4x4 m, mask & 0xff): the box's corners (min, min, min), (max, min, min), (max, min, max),
// (min, min, max), then the same at max y, each through m with the divide (every m element divided by w first), into
// f_83566fc0. f_83566e20: the same with a 3x4 and no divide. f_83566c90 (body, m): f_83566d00 (body, (-1 ×3, 1 ×3),
// math_mtx44_inverse (m) (singular: the stack's contents, U; the port's are 0), 0xff).
//
// Game state read (hr takes it from captures): F+0x250, +0x2d0, +0x2f0, +0x310, +0x388, +0x390, +0x408, +0x428; per
// record the fields above (light_view / light_proj / planes_proj, boxes, R+0x48, +0x70, +0x614, the body's lists and
// current, camera_view for the fit) and the depth mode. The box function's, the body clip's and the LiSPSM fit's
// reads are their own.
#pragma once

#include <cstdint>

#include "port/shadow/depth_shadow_types.h"

namespace hr::port::shadow {

// ---- hooks ----------------------------------------------------------------------------------------------------

/// The record's box function: the pointer to member R+0x48 {code, adj} called on R + (adj >> 1) (virtual when adj
/// bit 0: the code [[this] + code]) with (x1 out (preset to FLT_MAX ×3, -FLT_MAX ×3), x2 box): f_83566170 (fit type
/// 1) or f_83566350 (shadow/sun_shadow_cascade_setup.h kFitBoxFn / kPlainBoxFn), not ported
void record_box_fn(CascadeFitRecord& r, float out[6], const float box[6]);
/// [g_84ca7930]: the bias table for a depth mode other than 0 / 1 (the identity 0x83f1ba58 in the image)
const float* shadow_tex_bias_default();

// ---- the ports ------------------------------------------------------------------------------------------------

/// A 4x4 p times a 3x4 v (with (0, 0, 0, 1) below) as the code forms it (f_807329e0, ubo_shadow_cascade_write): per
/// row i and lane l, fadd(l == 3 ? p[i][3] : 0, fmla(fmla(fmul(v[0][l], p[i][0]), v[1][l], p[i][1]), v[2][l], p[i][2]))
/// (the zero lanes' fadd makes -0 +0); out may alias p
void proj_times_view(float out[16], const float p[16], const float v[12]);
/// f_83566090 (x0 R, x1 box, w2 k): box merged into boxes[6 + (k < 6 ? k : 0)]
void record_box_merge(CascadeFitRecord& r, const float box[6], uint32_t k);
/// f_83566fc0 (x0 body, x1 the 8 corners, w2 the face mask)
void shadow_body_clip_faces(ShadowBody& body, const float corners[8][3], uint32_t mask);
/// f_83566d00 (x0 body, x1 box, x2 4x4, w3 mask)
void shadow_body_clip_box_projected(ShadowBody& body, const float box[6], const float m[16], uint8_t mask);
/// f_83566e20 (x0 body, x1 box, x2 3x4, w3 mask)
void shadow_body_clip_box_affine(ShadowBody& body, const float box[6], const float m[12], uint8_t mask);
/// f_83566c90 (x0 body, x1 the 4x4 whose inverse maps the unit cube)
void shadow_body_clip_frustum(ShadowBody& body, const float m[16]);
/// f_807329e0 (x0 R, w1 / w2 the fit's pair, s0 / s1 the near / far offsets)
void cascade_record_fit(CascadeFitRecord& r, int32_t w1, int32_t w2, float s0, float s1);
/// f_80732900 (x0 F)
void cascade_records_fit(SunShadowView& f);

}  // namespace hr::port::shadow
