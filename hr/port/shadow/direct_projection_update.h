// UNVERIFIED. The direct (explicit-matrix) projection's lazy update: f_80353bc0 (291 instructions,
// 0x80353bc0..0x8035404c, whole; the class's virtual +0x48 (its vtable's pointer at 0x84c18e38), which
// sead_persp_proj_inline_b calls on the cascade projections (view/frustum.h FrustumSetHooks::derived_update) and
// f_80353810 calls). Test: hr/port/tests/direct_projection_update/.
//
// When P+0xf0 == 1 (direct_projection_set sets it): the 4x4 inverse of P's matrix (P+0x98, rows; the cofactors in the
// code's order, 1 / det by fdiv), unless det == 0 (fcmp; b.eq: the inverse's registers keep what the determinant's
// computation left in them: P's elements and products, and s19 not written (U: the port takes 0)). Then the 8 NDC
// corners (x, y) = (-1, -1), (-1, 1), (1, 1), (1, -1) at z0 (corners 0..3), then at z1 (4..7), w = 1, where with
// the depth mode m = (int8) P+0xb (2: the global mode, the word [[g_84ca5858]]) a = (m < 2, unsigned) ? 1 : 0 and
// b = m == 0 ? -1 : 0, z0 = P+0xa != 0 ? a : b and z1 = P+0xa != 0 ? b : a; each corner through the inverse (rows'
// dot products by fmul / fmadd in x, y, z, w order) and divided by its w (1 / w by fdiv, then fmul). Then P+0xd8 =
// -c0.z, P+0xdc = -c4.z, P+0xe4 = (c2.x - c0.x) / (c1.y - c0.y), P+0xe8 = ((c2.x + c0.x) · 0.5) / (c2.x - c0.x),
// P+0xec = ((c0.y + c1.y) · 0.5) / (c1.y - c0.y), P+0xe0 = 2 · math_atan2f((c1.y - c0.y) · 0.5, -c0.z) (fadd s0, s0)
// when matrix[3][2] (P+0xd0) < -0.5 (b.pl skips on unordered), else 0; P+0xf0 = 0.
//
// Game state read: the projection object (from the capture). math_atan2f 0x85755bc0 (the SDK's) is a hook.
#pragma once

#include <cstdint>

#include "port/shadow/cascade_cameras_bind.h"

namespace hr::port::shadow {

/// Hook: math_atan2f 0x85755bc0 (s0 y, s1 x)
float direct_projection_atan2f(float y, float x);

/// f_80353bc0 (x0 P); `global_depth_mode` is w[[g_84ca5858]] (read only when P+0xb == 2)
void direct_projection_update(ShadowCascadeProjection& p, int32_t global_depth_mode);

}  // namespace hr::port::shadow
