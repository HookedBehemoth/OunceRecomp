// The projection object's lazy matrix update (sead::Projection-like, SeadProjection in view/frustum.h) as the inline
// copy sead_persp_proj_inline_a 0x8025b910 makes it, and f_8025d0c0 0x8025d0c0, which sets up an explicit-matrix
// projection (the env cube face's, pass_env_cube_capture_face 0x80289098). The matrix rules of the default classes
// are shared with sead_persp_proj_inline_b's copy (view/frustum.cpp): the same instructions in the same order
// (perspective 0x8025b9a8..0x8025ba40 = frustum's B92..B95, orthographic 0x8025bb38..0x8025bc04 = B118..B121, the
// device rotation 0x8025ba68..0x8025bb1c and its cases = B98..B105; checked by line, 2026-11-27).
//
// sead_persp_proj_inline_a (P): b[P+8] == 1: the matrix by [[P]+0x58] (0x834a6000 orthographic, 0x834a5cc0
// perspective, 0x834a6400 the explicit copy of params[0..15] inline, else the virtual (P, P+0xc)), then h[P+8] =
// 0x100 (0x8025ba48) and the device matrix; else b[P+9] == 1: the device matrix; the device matrix by [[P]+0x60]
// (0x834a5a20 inline, else the virtual (P, P+0x4c, P+0xc, rotation)), then b[P+9] = 0. Returns P+0xc (the matrix).
// The perspective / orthographic depth terms take [P+0xb] (ldrsb), or the global w[[g_84ca5858]] when it is 2.
//
// f_8025d0c0 (P, m, flip): P's matrix and device matrix (+0xc..+0x8b) zeroed, w[P+8] = 0x02000101 (both dirty, the
// global depth mode), rotation w[g_84e9f6b8], the device depth scale / offset f[g_84d61fcc] / f[g_84e9f6bc], params
// [0..15] = m and +0xd8..+0xef zero (near, far, fovy, aspect, offset of the explicit class: 0), the vtable 0x84c18df0,
// b[P+0xf0] = 1; then by flip (signed): 1 rows (-m1, m0), 2 rows (m1, -m0), 3 rows (-m0, -m1), 4 row 0 = -m0, 5 row 1 =
// -m1 (fneg: the sign bit), others none; b[P+8] = 1, b[P+0xf0] = 1 again (0x8025d1e0).
#pragma once

#include <cstdint>

#include "port/view/frustum.h"

namespace hr::port::view {

/// The explicit-matrix projection class (vtable 0x84c18df0): SeadProjection and its byte +0xf0
struct SeadProjectionMatrix {
    SeadProjection p;
    uint8_t b_f0 = 0;   // +0xf0 (I: a valid flag)
};
static_assert(__builtin_offsetof(SeadProjectionMatrix, b_f0) == 0xf0);

namespace ProjectionCode {
constexpr uint64_t kMatrixOrtho = 0x834a6000, kMatrixPerspective = 0x834a5cc0, kMatrixExplicit = 0x834a6400, kRotateDefault = 0x834a5a20;
constexpr uint64_t kMatrixClassVtable = 0x84c18df0;   // f_8025d0c0's vtable (guest address)
}  // namespace ProjectionCode

/// The virtual calls sead_persp_proj_inline_a makes for classes other than the defaults
struct ProjectionHooks {
    virtual void update_matrix(uint64_t fn, SeadProjection& p) = 0;                    // [[P]+0x58](P, P+0xc)
    virtual void rotate_matrix(uint64_t fn, SeadProjection& p, int32_t rotation) = 0;  // [[P]+0x60](P, P+0x4c, P+0xc, w[P+0x8c])

protected:
    ~ProjectionHooks() = default;
};

/// The vtable slots read (guest code addresses): +0x58 update_matrix, +0x60 rotate_matrix (SeadProjectionVtable's)
/// sead_persp_proj_inline_a 0x8025b910: P's lazy updates; returns P.matrix (P+0xc). global_mode: w[[g_84ca5858]]
float (*projection_matrix(SeadProjection& p, int32_t global_mode, ProjectionHooks& h))[4];

/// The globals f_8025d0c0 reads
struct ProjectionGlobals {
    int32_t rotation = 0;     // w[g_84e9f6b8]
    uint32_t z_scale = 0;     // [g_84d61fcc] (float bits)
    uint32_t z_offset = 0;    // [g_84e9f6bc] (float bits)
};
/// f_8025d0c0 0x8025d0c0 (P, m, flip); vtable: the guest address stored at P+0 (kMatrixClassVtable)
void projection_from_matrix(SeadProjectionMatrix& p, const float m[4][4], int32_t flip, const ProjectionGlobals& g,
                            const SeadProjectionVtable* vtable);

/// The default classes' matrix rules (shared with view/frustum.cpp; see above)
void projection_update_perspective(SeadProjection& p, int32_t global_mode);
void projection_update_ortho(SeadProjection& p, int32_t global_mode);
void projection_rotate_default(SeadProjection& p);

}  // namespace hr::port::view
