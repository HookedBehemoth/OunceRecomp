// Verified bitwise 2026-11-27: every float operation on math/a64_arith.h in the code's operand order (NaN results
// A64's; x86 gave 0xffc00000 for the default NaN and could pick the other NaN of a commuted product), and the corners'
// aspect · tan fmul in frustum_corners_set's order (0x803613a8) for frustum_from_projection, tan · aspect for the
// inline copy (0x8035af98); tests/frustum_set seeds 1..3 (20000 frustum, 200000 tanf, 20000 projection, 20000
// f_8035bf10 cases): 0 differ.
// Verified against 0x8035a8c0..0x8035bf0c (B0..B21 and their out-of-line blocks; B22..B70 as 0x80360a60's code),
// 0x80360a60..0x80361370, 0x80361370..0x803616c8 and 0x8035bf10..0x8035c640 by line on 2026-11-27: 0 deviations
// fixed. Confirmed: the default classes are told apart by the vtable slot (+0 / +0x20..+0x40 / +0x58 / +0x60) against
// the FrustumSetConstants GOT values below, in that field order; the only difference between frustum_corners_set
// and its inline copy is the operand order of one fmul (0x803613a8 aspect · tan; the port keeps both); with m = F+0x148 and offset = F+0x1e8
// (0x8049f894) every load of m / offset reads either before the overlapping store or the value just stored (the
// same as the original), as the port does. Tested by emulation: hr/port/tests/frustum_set (four sections).
//
// Ports: sead_persp_proj_inline_b 0x8035a8c0 (1422 instructions; 18 callers, among them view_camera_set),
// frustum_from_projection 0x80360a60 (577 instructions; its B0..B32, with frustum_corners_set 0x80361370 (214) inline,
// are sead_persp_proj_inline_b's B22..B70 and its out-of-line blocks: one port) and
// f_8035bf10 (460 instructions; the orthographic corners and side planes, also called by frustum_from_projection
// 0x80360a60 and f_8035e920). Callee ported elsewhere: math_tanf (math/tanf.h).
//
// Translation unit: 0x8035a8c0..0x8035c640, two adjacent functions (view_camera_set 0x8035a410 and f_8035a710 lie
// just below, view/camera_volume). Likely original unit (I): the engine's frustum class (sead's Frustum-like object
// of 0x270 bytes, cull::grid::Frustum) set from a camera matrix and a projection.
//
// sead_persp_proj_inline_b(F, camera, P): F (cull/occluder_build.h's Frustum, exact layout) from the camera's view
// matrix (3x4 rows) and the projection object P:
//   F+0xa8 the view matrix, F+0xd8 its inverse (left as it was when the determinant is ±0), F+0x108 the view as 4x4
//     transposed;
//   P's lazy updates: a derived class's +0x48 virtual (by its runtime type), the matrix (b[P+8] == 1: the
//     perspective / orthographic / explicit-matrix classes inline, else the +0x58 virtual), the device rotation
//     (b[P+9] == 1: rotation 1..5 of the rows and the depth scale / offset, inline or the +0x60 virtual);
//   near / far / fovy / aspect and the offset by P's getters (the default classes' fields read inline);
//   F+0x148 P's matrix, F+0x188 its inverse (left as it was when the determinant is ±0), F+0x1c8.. the scalars,
//     F+0x268 bit 0 perspective (P.matrix[3][2] < -0.5), bit 1 (I: the depth axis' sign), F+0x269 the 0..1 depth
//     range (|(far - near) · m| <= 1.5, m the matrix's depth term);
//   perspective: tan(fovy), tan(fovy / 2) and its inverse, the 8 corners and the 4 side planes from them;
//     orthographic: f_8035bf10 (the corners as the inverse projection of the NDC cube, the side planes);
//   the world box of the 8 corners through the inverse view; the 6 world planes (the side planes and the view
//     z axis both ways, turned into the world and normalized, (0, 0, 1) when not unit length; d through a corner).
//
// The static-init guards on the runtime type objects (g_84cb4d28, g_84c9fea8, g_84c9fec0, g_84cb4d08; their
// std_cxa_guard_acquire / _release blocks) are taken as done: the port reads no guard (they are set at the first
// call of the game's first frame). Exactness: fmadd / fmsub / fnmsub as std::fma, the compares with the A64 flags'
// NaN outcomes (le / pl / hi true on unordered), integer copies of float words kept as copies.
#pragma once

#include <cstdint>

#include "port/cull/occluder_build.h"

namespace hr::port::view {

using Frustum = cull::grid::Frustum;

/// P's virtual table (guest code addresses; the port compares them with the image's defaults)
struct SeadProjectionVtable {
    uint64_t runtime_type = 0;      // +0x00: the derived-type check (called with the type object [g_84cb4d20])
    uint64_t unk_08[3] = {};        // +0x08
    uint64_t get_near = 0;          // +0x20
    uint64_t get_far = 0;           // +0x28
    uint64_t get_fovy = 0;          // +0x30
    uint64_t get_aspect = 0;        // +0x38
    uint64_t get_offset = 0;        // +0x40: (P, out 8 bytes)
    uint64_t derived_update = 0;    // +0x48: called on the derived-type object
    uint64_t unk_50 = 0;            // +0x50
    uint64_t update_matrix = 0;     // +0x58: (P, P+0xc)
    uint64_t rotate_matrix = 0;     // +0x60: (P, P+0x4c, P+0xc, rotation)
};
static_assert(__builtin_offsetof(SeadProjectionVtable, rotate_matrix) == 0x60);

/// The projection object P (game logic: the camera's projection; exact layout to +0xf0)
struct SeadProjection {
    const SeadProjectionVtable* vtable = nullptr;   // +0x00
    uint8_t matrix_dirty = 0;       // +0x08: 1: the matrix is computed again (then 0, and device_dirty 1)
    uint8_t device_dirty = 0;       // +0x09: 1: the device matrix is computed again (then 0)
    uint8_t depth_swap = 0;         // +0x0a: != 0: the inline updates take near and far the other way (I)
    int8_t depth_mode = 0;          // +0x0b: 2: the global depth mode (FrustumSetConstants::depth_mode) instead
    float matrix[4][4] = {};        // +0x0c: the projection matrix (rows)
    float device_matrix[4][4] = {}; // +0x4c: the matrix rotated for the device and its depth scaled
    int32_t rotation = 0;           // +0x8c: the device rotation (1..5 the inline cases, else none)
    float device_z_scale = 0;       // +0x90 (I: row 2 becomes scale · (row 2 + offset · row 3))
    float device_z_offset = 0;      // +0x94
    /// +0x98..+0xef by class. Perspective (the default getters): [0] near, [1] far, [2] fovy, [5] 1 / tan(fovy / 2)
    /// (I), [6] aspect, [7..8] the offset. Orthographic: [0] near, [1] far, [2] top, [3] bottom, [4] left,
    /// [5] right. Explicit matrix: [0..15] the matrix, [16] near, [17] far, [18] fovy, [19] aspect, [20..21] the
    /// offset.
    float params[22] = {};
};
static_assert(__builtin_offsetof(SeadProjection, matrix) == 0xc);
static_assert(__builtin_offsetof(SeadProjection, rotation) == 0x8c);
static_assert(__builtin_offsetof(SeadProjection, params) == 0x98);
static_assert(sizeof(SeadProjection) == 0xf0);

/// The guest values the function compares with (the contents of the GOT entries named) and the depth mode word
struct FrustumSetConstants {
    uint64_t type_no_update_a = 0;  // g_84cb4cc8: a runtime_type known not to derive (no +0x48 call)
    uint64_t type_no_update_b = 0;  // g_84cb4cd0: another one
    uint64_t type_update = 0;       // g_84cb4cd8: a runtime_type known to derive (+0x48 called on P)
    uint64_t offset_fields = 0;     // g_84cb4c78: get_offset returning params[7..8]
    uint64_t offset_ortho = 0;      // g_84cb4c88: get_offset from the orthographic bounds
    uint64_t offset_matrix = 0;     // g_84cb4cb8: get_offset returning params[20..21]
    uint64_t matrix_ortho = 0;      // g_84cb4c90: update_matrix, orthographic (inline)
    uint64_t matrix_perspective = 0;   // g_84cb4c80: update_matrix, perspective (inline)
    uint64_t matrix_explicit = 0;   // g_84cb4cc0: update_matrix copying params[0..15]
    uint64_t rotate_default = 0;    // g_84cb4c50: rotate_matrix (inline)
    uint64_t near_a = 0, near_b = 0, near_matrix = 0;     // g_84cb4c58, g_84ca9d00: params[0]; g_84cb4c98: [16]
    uint64_t far_a = 0, far_b = 0, far_matrix = 0;        // g_84cb4c60, g_84ca9d08: params[1]; g_84cb4ca0: [17]
    uint64_t fovy_a = 0, fovy_zero = 0, fovy_matrix = 0;  // g_84cb4c68: params[2]; g_84ca9d18: 0; g_84cb4ca8: [18]
    uint64_t aspect_a = 0, aspect_ortho = 0, aspect_matrix = 0;   // g_84cb4c70: [6]; g_84ca9d10: from the bounds;
                                                                  // g_84cb4cb0: [19]
    int32_t depth_mode = 0;         // w[[g_84ca5858]] (w[0x84e9f6c0]): the global depth mode
};

/// The calls the function makes through P's virtuals (when not one of the defaults above)
struct FrustumSetHooks {
    /// [[P]+0](P, [g_84cb4d20]): the derived-type object, or 0
    virtual uint64_t runtime_type(uint64_t fn, SeadProjection& p) = 0;
    /// [[obj]+0x48](obj): obj is P (as a guest / host address) or runtime_type's result
    virtual void derived_update(uint64_t object, SeadProjection& p) = 0;
    /// [[P]+0x40](P, out): 8 bytes into out
    virtual void get_offset(uint64_t fn, SeadProjection& p, float out[2]) = 0;
    /// [[P]+0x58](P, P+0xc)
    virtual void update_matrix(uint64_t fn, SeadProjection& p) = 0;
    /// [[P]+0x60](P, P+0x4c, P+0xc, rotation)
    virtual void rotate_matrix(uint64_t fn, SeadProjection& p, int32_t rotation) = 0;
    /// [[P]+0x20 / +0x28 / +0x30 / +0x38](P), in this order
    virtual float get_near(uint64_t fn, SeadProjection& p) = 0;
    virtual float get_far(uint64_t fn, SeadProjection& p) = 0;
    virtual float get_fovy(uint64_t fn, SeadProjection& p) = 0;
    virtual float get_aspect(uint64_t fn, SeadProjection& p) = 0;

protected:
    ~FrustumSetHooks() = default;
};

/// sead_persp_proj_inline_b 0x8035a8c0 (F, camera, P)
void frustum_set(Frustum& f, const float camera[3][4], SeadProjection& p, const FrustumSetConstants& k,
                 FrustumSetHooks& h);

/// frustum_from_projection 0x80360a60 (near, far, fovy, aspect, F, m, offset): F from a projection matrix and its
/// scalars, the inverse view F+0xd8 taken as set: F+0x148 m, F+0x188 its inverse (left as it was when the
/// determinant is ±0), F+0x1c8.. the scalars and the offset, F+0x268 / F+0x269, the corners and side planes
/// (perspective: frustum_corners_set 0x80361370's code; orthographic: f_8035bf10), the world box and planes. The same
/// code as sead_persp_proj_inline_b's B22..B70, which calls it. m and offset may be F's own F+0x148 / F+0x1e8
/// (light_local_shadow_update does).
void frustum_from_projection(Frustum& f, float near_z, float far_z, float fovy, float aspect, const float m[4][4],
                             const float offset[2]);

/// f_8035bf10 (F, M, w2): the 8 corners as M · (±1, ±1, z, 1) / w, z the near depth (-1, or 0 when w2 != 0) and the
/// far depth (1, or 0 when w2 >= 2), and the 4 side planes through them. M is F's inverse projection (F+0x188); the
/// callers pass F+0x269 (0 or 1).
void frustum_ortho_corners(Frustum& f, const float m[4][4], uint32_t w2);

}  // namespace hr::port::view
