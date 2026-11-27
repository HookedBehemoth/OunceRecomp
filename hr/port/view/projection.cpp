// sead_persp_proj_inline_a 0x8025b910, f_8025d0c0 0x8025d0c0 and the default classes' matrix rules (view/projection.h).
#include "port/view/projection.h"

#include <cstring>

#include "port/a64.h"
#include "port/math/a64_arith.h"

namespace hr::port::view {

using a64::fadd;
using a64::fdiv;
using a64::fmadd;
using a64::fmul;
using a64::fsub;

namespace {

/// The mode the inline matrix updates take: [P+0xb] (ldrsb), or the global word when it is 2 (csel eq)
int32_t matrix_depth_mode(const SeadProjection& P, int32_t global_mode) {
    const int32_t b = P.depth_mode;
    return b == 2 ? global_mode : b;
}

}  // namespace

/// B92..B95 (g_84cb4c80): the perspective matrix from params[5..8] and near / far
void projection_update_perspective(SeadProjection& P, int32_t global_mode) {
    float s0 = P.params[5], s1 = P.params[6];                              // ldp s0, s1, [x2, #0xac]
    float s2 = 1.0f;
    float s3 = P.params[7], s4 = P.params[8];                              // ldp s3, s4, [x2, #0xb4]
    const bool ne = P.depth_swap != 0;                                     // ldrb w9, [x2, #0xa]; cmp w9, #0
    const int32_t mode = matrix_depth_mode(P, global_mode);
    P.matrix[0][1] = 0.0f;                                                 // str wzr, [x2, #0x10]
    P.matrix[0][3] = 0.0f, P.matrix[1][0] = 0.0f;                          // str xzr, [x2, #0x18]
    P.matrix[1][3] = 0.0f;                                                 // str wzr, [x2, #0x28]
    P.matrix[2][0] = 0.0f, P.matrix[2][1] = 0.0f;                          // stur xzr, [x2, #0x2c]
    s0 = fdiv(s2, s0);
    s3 = fadd(s3, s3);
    s4 = fadd(s4, s4);
    P.matrix[0][2] = s3;
    s1 = fdiv(s0, s1);
    P.matrix[1][1] = s0, P.matrix[1][2] = s4;
    s4 = P.params[0], s3 = P.params[1];                                    // ldp s4, s3, [x2, #0x98]
    s0 = ne ? s3 : s4;
    P.matrix[0][0] = s1;
    s1 = ne ? s4 : s3;
    const float s5 = fsub(s1, s0);
    s2 = fdiv(s2, s5);
    if (mode == 0) {                                                       // B93
        s3 = fadd(s4, s3);
        s3 = -fmul(s3, s2);
        P.matrix[2][2] = s3;
        s3 = -2.0f;
        s1 = fmul(s1, s3);
        s1 = fmul(s1, s2);
        P.matrix[2][3] = fmul(s1, s0);                                     // B94
    } else if (mode == 1) {                                                // B137, B138
        s1 = -fmul(s1, s2);
        P.matrix[2][2] = s1;
        P.matrix[2][3] = fmul(s1, s0);                                     // B94
    }
    P.matrix[3][0] = 0.0f, P.matrix[3][1] = 0.0f;                          // B95: stur xzr, [x2, #0x3c]
    P.matrix[3][2] = -1.0f, P.matrix[3][3] = 0.0f;                         // stur x8 (0xbf800000), [x2, #0x44]
}

/// B118..B121 (g_84cb4c90): the orthographic matrix from params[0..5]
void projection_update_ortho(SeadProjection& P, int32_t global_mode) {
    float s0 = P.params[4], s1 = P.params[5];                              // ldp s0, s1, [x2, #0xa8]
    float s2 = P.params[2], s3 = P.params[3];                              // ldp s2, s3, [x2, #0xa0]
    float s4 = 0.5f;
    const float s6 = -0.5f;
    const bool ne = P.depth_swap != 0;
    const int32_t mode = matrix_depth_mode(P, global_mode);                          // ldrsb w10, [x2, #0xb]
    const float s5 = 2.0f;
    P.matrix[0][1] = 0.0f, P.matrix[0][2] = 0.0f;                          // str xzr, [x2, #0x10]
    P.matrix[1][0] = 0.0f;                                                 // str wzr, [x2, #0x1c]
    P.matrix[1][2] = 0.0f;                                                 // str wzr, [x2, #0x24]
    P.matrix[2][0] = 0.0f, P.matrix[2][1] = 0.0f;                          // stur xzr, [x2, #0x2c]
    float s7 = fadd(s1, s0);
    s0 = fsub(s1, s0);
    s1 = fadd(s3, s2);
    s2 = fsub(s2, s3);
    s3 = fmul(s0, s4);
    s4 = fmul(s2, s4);
    s1 = fmul(s1, s6);
    s2 = fdiv(s5, s2);
    s7 = fmul(s7, s6);
    s0 = fdiv(s5, s0);
    P.matrix[1][1] = s2;
    s1 = fdiv(s1, s4);
    s3 = fdiv(s7, s3);
    P.matrix[0][0] = s0;
    s4 = 1.0f;
    P.matrix[1][3] = s1;
    s2 = P.params[0], s1 = P.params[1];                                    // ldp s2, s1, [x2, #0x98]
    P.matrix[0][3] = s3;
    s0 = ne ? s1 : s2;
    s3 = ne ? s2 : s1;
    s3 = fsub(s3, s0);
    s3 = fdiv(s4, s3);
    if (mode == 0) {                                                       // B119
        P.matrix[2][2] = fmul(s3, -2.0f);
        s0 = fadd(s2, s1);
        s1 = -s3;
        P.matrix[2][3] = fmul(s0, s1);                                     // B120
    } else if (mode == 1) {                                                // B153, B154
        s1 = -s3;
        P.matrix[2][2] = s1;
        P.matrix[2][3] = fmul(s0, s1);                                     // B120
    }
    P.matrix[3][0] = 0.0f, P.matrix[3][1] = 0.0f;                          // B121: stur xzr, [x9, #0x3c]
    P.matrix[3][2] = 0.0f, P.matrix[3][3] = 1.0f;                          // stur x8 (0x3f800000 << 32), [x9, #0x44]
}

/// B98..B105 (g_84cb4c50): the device matrix, rows 0 and 1 by the rotation, row 2 by the depth scale and offset
void projection_rotate_default(SeadProjection& P) {
    float m[4][4];
    std::memcpy(m, P.matrix, sizeof m);                                    // ldur q20 / q18 / q0 / q1
    float (&d)[4][4] = P.device_matrix;
    std::memcpy(d[0], m[0], 16);                                           // stur q20, [x2, #0x4c]
    std::memcpy(d[1], m[1], 16);                                           // stur q18, [x2, #0x5c]
    std::memcpy(d[3], m[3], 16);                                           // stur q1, [x2, #0x7c]
    const int32_t r = P.rotation;                                          // w3 (signed compares)
    if (r == 1) {                                                          // B139, B140
        for (int j = 0; j < 4; ++j) d[0][j] = m[1][j];
        for (int j = 0; j < 4; ++j) d[1][j] = -m[0][j];
    } else if (r == 2) {                                                   // B101, B140
        for (int j = 0; j < 4; ++j) d[0][j] = -m[1][j];
        for (int j = 0; j < 4; ++j) d[1][j] = m[0][j];
    } else if (r == 3) {                                                   // B141, B142
        for (int j = 0; j < 4; ++j) d[0][j] = -m[0][j];
        for (int j = 0; j < 4; ++j) d[1][j] = -m[1][j];
    } else if (r == 4) {                                                   // B143
        for (int j = 0; j < 4; ++j) d[0][j] = -m[0][j];
    } else if (r == 5) {                                                   // B142
        for (int j = 0; j < 4; ++j) d[1][j] = -m[1][j];
    }
    const float s6 = P.device_z_scale, s7 = P.device_z_offset;             // B105
    const float s4 = fmadd(s7, m[3][2], m[2][2]);                          // fmla s4, s7, v1.s[2]
    float s1 = fmul(s6, m[2][3]);
    d[2][0] = fmul(s6, m[2][0]), d[2][1] = fmul(s6, m[2][1]);
    s1 = fmadd(s7, m[3][3], s1);
    d[2][2] = fmul(s4, s6), d[2][3] = s1;
}


float (*projection_matrix(SeadProjection& P, int32_t global_mode, ProjectionHooks& h))[4] {
    bool rotate = false;
    if (P.matrix_dirty == 1) {                                             // ldrb w8, [x0, #8]; cmp #1 (0x8025b920)
        const uint64_t fn = P.vtable->update_matrix;                       // ldr x8, [x8, #0x58]
        if (fn == ProjectionCode::kMatrixOrtho) projection_update_ortho(P, global_mode);                  // 0x8025bb38
        else if (fn == ProjectionCode::kMatrixPerspective) projection_update_perspective(P, global_mode); // 0x8025b9a8
        else if (fn == ProjectionCode::kMatrixExplicit) std::memcpy(P.matrix, P.params, 0x40);            // 0x8025b984
        else h.update_matrix(fn, P);                                       // blr x8 (0x8025bb2c)
        P.matrix_dirty = 0, P.device_dirty = 1;                            // strh 0x100, [x0, #8] (0x8025ba48)
        rotate = true;
    } else if (P.device_dirty == 1) {                                      // ldrb w8, [x0, #9]; cmp #1 (0x8025b92c)
        rotate = true;
    }
    if (rotate) {
        const uint64_t fn = P.vtable->rotate_matrix;                       // ldr x8, [x8, #0x60] (0x8025ba5c)
        if (fn == ProjectionCode::kRotateDefault) projection_rotate_default(P);   // 0x8025ba68..0x8025bb1c
        else h.rotate_matrix(fn, P, P.rotation);                           // blr x8 (0x8025bc14)
        P.device_dirty = 0;                                                // strb wzr, [x0, #9] (0x8025bb20)
    }
    return P.matrix;                                                       // add x0, x0, #0xc
}

void projection_from_matrix(SeadProjectionMatrix& o, const float m[4][4], int32_t flip, const ProjectionGlobals& g,
                            const SeadProjectionVtable* vtable) {
    SeadProjection& P = o.p;
    std::memset(P.matrix, 0, sizeof P.matrix), std::memset(P.device_matrix, 0, sizeof P.device_matrix);   // stur xzr x16
    P.matrix_dirty = 1, P.device_dirty = 1, P.depth_swap = 0, P.depth_mode = 2;   // str w8 (0x02000101), [x0, #8]
    P.rotation = g.rotation;                                               // str w8, [x0, #0x8c]
    std::memset(&P.params[16], 0, 6 * 4);                                  // stp xzr, xzr, [x0, #0xd8]; str xzr, [x0, #0xe8]
    P.vtable = vtable;                                                     // str x8, [x0]
    o.b_f0 = 1;                                                            // strb w8, [x0, #0xf0]
    std::memcpy(&P.device_z_scale, &g.z_scale, 4), std::memcpy(&P.device_z_offset, &g.z_offset, 4);   // stp s0, s1, [x0, #0x90]
    std::memcpy(P.params, m, 0x40);                                        // ldr q / stur q x4 (0x8025d154..0x8025d184)
    auto neg = [](float x) { return f32_from_bits(f32_bits(x) ^ 0x80000000u); };   // fneg
    float* r0 = &P.params[0];
    float* r1 = &P.params[4];
    if (flip == 1) {                                                       // 0x8025d1ec
        for (int j = 0; j < 4; j++) r0[j] = neg(m[1][j]), r1[j] = m[0][j];
    } else if (flip == 2) {                                                // 0x8025d1a4
        for (int j = 0; j < 4; j++) r0[j] = m[1][j], r1[j] = neg(m[0][j]);
    } else if (flip == 3) {                                                // 0x8025d210, then 0x8025d228
        for (int j = 0; j < 4; j++) r0[j] = neg(m[0][j]), r1[j] = neg(m[1][j]);
    } else if (flip == 4) {                                                // 0x8025d244
        for (int j = 0; j < 4; j++) r0[j] = neg(m[0][j]);
    } else if (flip == 5) {                                                // 0x8025d228
        for (int j = 0; j < 4; j++) r1[j] = neg(m[1][j]);
    }
    P.matrix_dirty = 1;                                                    // strb w8, [x0, #8] (0x8025d1e0)
    o.b_f0 = 1;                                                            // strb w8, [x0, #0xf0]
}

}  // namespace hr::port::view
