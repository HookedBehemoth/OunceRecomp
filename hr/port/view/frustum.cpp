// sead_persp_proj_inline_b 0x8035a8c0 and f_8035bf10; the overview is in view/frustum.h (verified by line on 2026-11-27).
// Literal form: the registers as locals s0..s31 and the basic blocks B<n> (`tools/re/re --game games/oot fn
// <address>`) as labels where the code branches; one statement per instruction in the float blocks.
#include "port/view/frustum.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/math/a64_arith.h"
#include "port/math/tanf.h"

namespace hr::port::view {

void frustum_projection_body(Frustum& F, float near_z, float far_z, float fovy, float aspect, const float m[4][4],
                             const float offset_in[2], bool corners_call);

// Every float operation is math/a64_arith.h's A64 instruction in the code's operand order (NaN results A64's); a
// unary minus is fneg (the sign bit), as on A64.
using a64::fadd;
using a64::fdiv;
using a64::fmadd;
using a64::fmul;
using a64::fsqrt;
using a64::fsub;

namespace {

/// g_83e60ccc: the scale a normal of infinite length is multiplied by before it is normalized again
const float kOverflowScale = f32_from_bits(0x1f13cd3bu);

/// The world plane normal a non-unit normal is replaced by ([g_84c9e680] = 0x83f05060: (0, 0, 1))
constexpr float kFallbackNormal[3] = {0.0f, 0.0f, 1.0f};

/// F+0x48 + 0xc·i: the near corners then the far corners
float corner(const Frustum& F, int i, int j) { return i < 4 ? F.near_corners[i][j] : F.far_corners[i - 4][j]; }

/// b[F+0x268] (the flags) and b[F+0x269] (the 0..1 depth range), the bytes of Frustum::unk_268
uint8_t flags_byte(const Frustum& F) { return (uint8_t)(F.unk_268 & 0xff); }
void set_flags_byte(Frustum& F, uint32_t b) { F.unk_268 = (uint16_t)((F.unk_268 & 0xff00) | (b & 0xff)); }
void set_depth_byte(Frustum& F, uint32_t b) { F.unk_268 = (uint16_t)((F.unk_268 & 0x00ff) | (b & 0xff) << 8); }

/// The mode the inline matrix updates take: [P+0xb] (ldrsb), or the global word when it is 2 (csel eq)
int32_t matrix_depth_mode(const SeadProjection& P, const FrustumSetConstants& k) {
    const int32_t b = P.depth_mode;
    return b == 2 ? k.depth_mode : b;
}

/// B92..B95 (g_84cb4c80): the perspective matrix from params[5..8] and near / far
void update_perspective(SeadProjection& P, const FrustumSetConstants& k) {
    float s0 = P.params[5], s1 = P.params[6];                              // ldp s0, s1, [x2, #0xac]
    float s2 = 1.0f;
    float s3 = P.params[7], s4 = P.params[8];                              // ldp s3, s4, [x2, #0xb4]
    const bool ne = P.depth_swap != 0;                                     // ldrb w9, [x2, #0xa]; cmp w9, #0
    const int32_t mode = matrix_depth_mode(P, k);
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
void update_ortho(SeadProjection& P, const FrustumSetConstants& k) {
    float s0 = P.params[4], s1 = P.params[5];                              // ldp s0, s1, [x2, #0xa8]
    float s2 = P.params[2], s3 = P.params[3];                              // ldp s2, s3, [x2, #0xa0]
    float s4 = 0.5f;
    const float s6 = -0.5f;
    const bool ne = P.depth_swap != 0;
    const int32_t mode = matrix_depth_mode(P, k);                          // ldrsb w10, [x2, #0xb]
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
void rotate_default(SeadProjection& P) {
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

}  // namespace

// ---- f_8035bf10 ---------------------------------------------------------------------------------------------------

void frustum_ortho_corners(Frustum& F, const float M[4][4], uint32_t w2) {
    float s0 = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0, s5 = 0, s6 = 0, s7 = 0, s8 = 0, s9 = 0, s10 = 0, s11 = 0, s12 = 0,
          s13 = 0, s14 = 0, s15 = 0, s16 = 0, s17 = 0, s18 = 0, s19 = 0, s20 = 0, s21 = 0, s22 = 0, s23 = 0, s24 = 0,
          s25 = 0, s26 = 0, s27 = 0, s28 = 0, s29 = 0, s30 = 0, s31 = 0, fa = 0, fb = 0;
    float k0 = 0, k1 = 0, k2 = 0, k3 = 0;   // sp+0, +4, +8, +0xc
// B0
    s6 = -1.0f;
    if (w2 != 0) goto B16;                                                 // cbnz w2
B1:;
    s0 = M[0][0]; s1 = M[0][1];
    s10 = 1.0f;
    s1 = -s1;
    s0 = fsub(s1, s0);
    s1 = M[0][2]; s2 = M[0][3];
    s0 = fmadd(s1, s6, s0);
    s0 = fadd(s2, s0);
    s1 = M[1][0]; s2 = M[1][1];
    s2 = -s2;
    s1 = fsub(s2, s1);
    s2 = M[1][2]; s3 = M[1][3];
    s1 = fmadd(s2, s6, s1);
    s1 = fadd(s3, s1);
    s2 = M[2][0]; s3 = M[2][1];
    s3 = -s3;
    s2 = fsub(s3, s2);
    s3 = M[2][2]; s4 = M[2][3];
    s2 = fmadd(s3, s6, s2);
    s2 = fadd(s4, s2);
    s3 = M[3][0]; s4 = M[3][1];
    s4 = -s4;
    s3 = fsub(s4, s3);
    s4 = M[3][2]; s5 = M[3][3];
    s3 = fmadd(s4, s6, s3);
    s3 = fadd(s5, s3);
    s3 = fdiv(s10, s3);
    s0 = fmul(s0, s3);
    s4 = fmul(s1, s3);
    s1 = fmul(s2, s3);
    F.near_corners[0][0] = s0; F.near_corners[0][1] = s4;
    F.near_corners[0][2] = s1;
    k0 = s4;
    s3 = M[0][0]; s4 = M[0][1];
    s3 = fsub(s4, s3);
    s4 = M[0][2]; s5 = M[0][3];
    s3 = fmadd(s4, s6, s3);
    s3 = fadd(s5, s3);
    s4 = M[1][0]; s5 = M[1][1];
    s4 = fsub(s5, s4);
    s5 = M[1][2]; s7 = M[1][3];
    s4 = fmadd(s5, s6, s4);
    s4 = fadd(s7, s4);
    s5 = M[2][0]; s7 = M[2][1];
    s5 = fsub(s7, s5);
    s7 = M[2][2]; s16 = M[2][3];
    s5 = fmadd(s7, s6, s5);
    s7 = fadd(s16, s5);
    s5 = M[3][0]; s16 = M[3][1];
    s5 = fsub(s16, s5);
    s16 = M[3][2]; s17 = M[3][3];
    s5 = fmadd(s16, s6, s5);
    s5 = fadd(s17, s5);
    s16 = fdiv(s10, s5);
    s3 = fmul(s3, s16);
    s20 = fmul(s4, s16);
    s4 = fmul(s7, s16);
    F.near_corners[1][0] = s3; F.near_corners[1][1] = s20;
    F.near_corners[1][2] = s4;
    s7 = M[0][0]; s16 = M[0][1];
    s7 = fadd(s7, s16);
    s16 = M[0][2]; s17 = M[0][3];
    s7 = fmadd(s16, s6, s7);
    s7 = fadd(s17, s7);
    s16 = M[1][0]; s17 = M[1][1];
    s16 = fadd(s16, s17);
    s17 = M[1][2]; s18 = M[1][3];
    s16 = fmadd(s17, s6, s16);
    s16 = fadd(s18, s16);
    s17 = M[2][0]; s18 = M[2][1];
    s17 = fadd(s17, s18);
    s18 = M[2][2]; s19 = M[2][3];
    s17 = fmadd(s18, s6, s17);
    s19 = fadd(s19, s17);
    s17 = M[3][0]; s18 = M[3][1];
    s17 = fadd(s17, s18);
    s18 = M[3][2]; s21 = M[3][3];
    s17 = fmadd(s18, s6, s17);
    s17 = fadd(s21, s17);
    s21 = fdiv(s10, s17);
    s17 = fmul(s7, s21);
    s18 = fmul(s16, s21);
    s19 = fmul(s19, s21);
    F.near_corners[2][0] = s17; F.near_corners[2][1] = s18;
    F.near_corners[2][2] = s19;
    s7 = M[0][0]; s16 = M[0][1];
    s7 = fsub(s7, s16);
    s16 = M[0][2]; s21 = M[0][3];
    s7 = fmadd(s16, s6, s7);
    s16 = M[1][0]; s22 = M[1][1];
    s7 = fadd(s21, s7);
    s16 = fsub(s16, s22);
    s22 = M[1][2]; s23 = M[1][3];
    s16 = fmadd(s22, s6, s16);
    s22 = M[2][0]; s24 = M[2][1];
    s16 = fadd(s23, s16);
    s22 = fsub(s22, s24);
    s24 = M[2][2]; s25 = M[2][3];
    s22 = fmadd(s24, s6, s22);
    s24 = M[3][0]; s26 = M[3][1];
    s21 = fadd(s25, s22);
    s24 = fsub(s24, s26);
    s26 = M[3][2]; s27 = M[3][3];
    s6 = fmadd(s26, s6, s24);
    s24 = 1.0f;
    s6 = fadd(s27, s6);
    s6 = fdiv(s10, s6);
    s5 = fmul(s7, s6);
    s7 = fmul(s16, s6);
    s2 = fmul(s21, s6);
    k1 = s7; k2 = s5;
    F.near_corners[3][0] = s5; F.near_corners[3][1] = s7;
    k3 = s2;
    F.near_corners[3][2] = s2;
    if (w2 >= 2u) goto B17;                                                // cmp w2, #2; b.hs
B2:;
    s21 = M[3][0]; s22 = M[3][1];
    s23 = M[0][0]; s25 = M[0][1];
    s26 = M[1][0]; s27 = M[1][1];
    s16 = 1.0f;
    s6 = s1;
    s7 = s0;
    s28 = M[2][0]; s29 = M[2][1];
    s8 = M[1][2]; s9 = M[1][3];
    s2 = s20;
    s5 = s4;
    s22 = -s22;
    s25 = -s25;
    s27 = -s27;
    s29 = -s29;
    s21 = fsub(s22, s21);
    s22 = M[3][2]; s30 = M[3][3];
    s23 = fsub(s25, s23);
    s25 = fsub(s27, s26);
    s26 = fsub(s29, s28);
    s27 = M[2][2]; s28 = M[2][3];
    s21 = fmadd(s22, s24, s21);
    s22 = M[0][2]; s31 = M[0][3];
    s21 = fadd(s30, s21);
    s22 = fmadd(s22, s24, s23);
    s23 = fmadd(s8, s24, s25);
    s25 = fmadd(s27, s24, s26);
    s21 = fdiv(s10, s21);
    s22 = fadd(s31, s22);
    s23 = fadd(s9, s23);
    s27 = fadd(s28, s25);
    s26 = fmul(s22, s21);
    s25 = fmul(s23, s21);
    s27 = fmul(s27, s21);
    F.far_corners[0][0] = s26; F.far_corners[0][1] = s25;
    F.far_corners[0][2] = s27;
    s21 = M[3][0]; s22 = M[3][1];
    s21 = fsub(s22, s21);
    s22 = M[3][2]; s23 = M[3][3];
    s29 = M[1][0]; s30 = M[1][1];
    s31 = M[2][0]; s8 = M[2][1];
    s9 = M[0][2]; s10 = M[0][3];
    s11 = M[1][2]; s12 = M[1][3];
    s21 = fmadd(s22, s24, s21);
    s21 = fadd(s23, s21);
    s22 = M[0][0]; s28 = M[0][1];
    s22 = fsub(s28, s22);
    s28 = fsub(s30, s29);
    s29 = fsub(s8, s31);
    s23 = fdiv(s16, s21);
    s21 = M[2][2]; s30 = M[2][3];
    s22 = fmadd(s9, s24, s22);
    s28 = fmadd(s11, s24, s28);
    s21 = fmadd(s21, s24, s29);
    s22 = fadd(s10, s22);
    s28 = fadd(s12, s28);
    s29 = fadd(s30, s21);
    s21 = fmul(s22, s23);
    s22 = fmul(s28, s23);
    s23 = fmul(s29, s23);
    F.far_corners[1][0] = s21; F.far_corners[1][1] = s22;
    F.far_corners[1][2] = s23;
    s28 = M[3][0]; s29 = M[3][1];
    s8 = M[1][0]; s9 = M[1][1];
    s28 = fadd(s28, s29);
    s29 = M[3][2]; s30 = M[3][3];
    s10 = M[2][0]; s11 = M[2][1];
    s12 = M[0][2]; s13 = M[0][3];
    s14 = M[1][2]; s15 = M[1][3];
    s28 = fmadd(s29, s24, s28);
    s29 = M[0][0]; s31 = M[0][1];
    s28 = fadd(s30, s28);
    s29 = fadd(s29, s31);
    s31 = fadd(s8, s9);
    s8 = fadd(s10, s11);
    s30 = fdiv(s16, s28);
    s28 = M[2][2]; s9 = M[2][3];
    s29 = fmadd(s12, s24, s29);
    s31 = fmadd(s14, s24, s31);
    s28 = fmadd(s28, s24, s8);
    s29 = fadd(s13, s29);
    s31 = fadd(s15, s31);
    s8 = fadd(s9, s28);
    s28 = fmul(s29, s30);
    s29 = fmul(s31, s30);
    s31 = fsub(s4, s27);
    s9 = fsub(s1, s27);
    s4 = s3;
    s30 = fmul(s8, s30);
    s8 = fsub(s0, s26);
    s26 = fsub(s3, s26);
    F.far_corners[2][0] = s28; F.far_corners[2][1] = s29;
    F.far_corners[2][2] = s30;
    s27 = M[0][0]; s10 = M[0][1];
    s13 = M[1][0]; s14 = M[1][1];
    s11 = M[0][2]; s12 = M[0][3];
    s15 = M[1][2]; s0 = M[1][3];
    s27 = fsub(s27, s10);
    s10 = M[2][0]; s1 = M[2][1];
    s13 = fsub(s13, s14);
    s11 = fmadd(s11, s24, s27);
    s13 = fmadd(s15, s24, s13);
    s1 = fsub(s10, s1);
    s10 = M[3][0]; s14 = M[3][1];
    s0 = fadd(s0, s13);
    s10 = fsub(s10, s14);
    s27 = M[2][2]; s14 = M[2][3];
    s1 = fmadd(s27, s24, s1);
    s27 = M[3][2]; s15 = M[3][3];
    s1 = fadd(s14, s1);
    s24 = fmadd(s27, s24, s10);
    s10 = fsub(s20, s25);
    s20 = k0;
    s27 = -fmul(s31, s8);
    s27 = fmadd(s9, s26, s27);
    s9 = -fmul(s10, s9);
    s24 = fadd(s15, s24);
    s25 = fsub(s20, s25);
    s3 = s20;
    s31 = fmadd(s25, s31, s9);
    s9 = fdiv(s16, s24);
    s26 = -fmul(s26, s25);
    s25 = fadd(s12, s11);
    s16 = k1;
    s11 = 0.0f;
    s8 = fmadd(s8, s10, s26);
    s26 = 0.0f;
    s10 = 0.0f;
    s24 = fmul(s0, s9);
    s0 = fmul(s27, s27);
    s20 = fmul(s25, s9);
    s25 = fmul(s1, s9);
    s9 = 0.0f;
    s0 = fmadd(s31, s31, s0);
    F.far_corners[3][0] = s20; F.far_corners[3][1] = s24;
    F.far_corners[3][2] = s25;
    s0 = fmadd(s8, s8, s0);
    s12 = fsqrt(s0);
    s0 = f32_from_bits(0x29cccccdu);
    fa = s12; fb = s0;
    if (fa <= fb) goto B5;
// B3
    s0 = f32_from_bits(0x7f800000u);
    fa = s12; fb = s0;
    if (fa == fb) goto B18;
// B4
    s0 = 1.0f;
    s0 = fdiv(s0, s12);
    s11 = fmul(s31, s0);
    s10 = fmul(s27, s0);
    s9 = fmul(s8, s0);
B5:;
    s0 = fmul(s3, s10);
    F.side_planes[0][0] = s11; F.side_planes[0][1] = s10;
    s1 = fsub(s18, s29);
    s31 = fsub(s19, s30);
    s29 = fsub(s16, s29);
    s12 = s3;
    s27 = -fmul(s29, s31);
    s0 = fmadd(s7, s11, s0);
    s0 = fmadd(s6, s9, s0);
    F.side_planes[0][2] = s9; F.side_planes[0][3] = s0;
    s10 = k2; s9 = k3;
    s0 = fsub(s17, s28);
    s8 = fsub(s10, s28);
    s28 = fsub(s9, s30);
    s30 = 0.0f;
    s27 = fmadd(s1, s28, s27);
    s28 = -fmul(s28, s0);
    s1 = -fmul(s8, s1);
    s28 = fmadd(s31, s8, s28);
    s29 = fmadd(s0, s29, s1);
    s31 = 0.0f;
    s0 = fmul(s28, s28);
    s0 = fmadd(s27, s27, s0);
    s0 = fmadd(s29, s29, s0);
    s8 = fsqrt(s0);
    s0 = f32_from_bits(0x29cccccdu);
    fa = s8; fb = s0;
    if (fa <= fb) goto B8;
// B6
    s0 = f32_from_bits(0x7f800000u);
    fa = s8; fb = s0;
    if (fa == fb) goto B21;
// B7
    s0 = 1.0f;
    s0 = fdiv(s0, s8);
    s31 = fmul(s27, s0);
    s30 = fmul(s28, s0);
    s26 = fmul(s29, s0);
B8:;
    s0 = fmul(s18, s30);
    s1 = fsub(s2, s22);
    F.side_planes[1][0] = s31; F.side_planes[1][1] = s30;
    s0 = fmadd(s17, s31, s0);
    s17 = fsub(s17, s21);
    s0 = fmadd(s19, s26, s0);
    s19 = fsub(s19, s23);
    F.side_planes[1][2] = s26; F.side_planes[1][3] = s0;
    s0 = fsub(s4, s21);
    s26 = fsub(s5, s23);
    s21 = fsub(s18, s22);
    s22 = 0.0f;
    s23 = 0.0f;
    s18 = -fmul(s21, s26);
    s18 = fmadd(s1, s19, s18);
    s19 = -fmul(s19, s0);
    s1 = -fmul(s17, s1);
    s19 = fmadd(s26, s17, s19);
    s21 = fmadd(s0, s21, s1);
    s17 = 0.0f;
    s26 = 0.0f;
    s0 = fmul(s19, s19);
    s0 = fmadd(s18, s18, s0);
    s0 = fmadd(s21, s21, s0);
    s27 = fsqrt(s0);
    s0 = f32_from_bits(0x29cccccdu);
    fa = s27; fb = s0;
    if (fa <= fb) goto B11;
// B9
    s0 = f32_from_bits(0x7f800000u);
    fa = s27; fb = s0;
    if (fa == fb) goto B20;
// B10
    s0 = 1.0f;
    s0 = fdiv(s0, s27);
    s26 = fmul(s18, s0);
    s23 = fmul(s19, s0);
    s22 = fmul(s21, s0);
B11:;
    s0 = fmul(s2, s23);
    s1 = fsub(s9, s25);
    F.side_planes[2][0] = s26; F.side_planes[2][1] = s23;
    s18 = fsub(s12, s24);
    s3 = fsub(s10, s20);
    s2 = fsub(s6, s25);
    s0 = fmadd(s4, s26, s0);
    s4 = fsub(s16, s24);
    s0 = fmadd(s5, s22, s0);
    s5 = fsub(s7, s20);
    F.side_planes[2][2] = s22; F.side_planes[2][3] = s0;
    s0 = -fmul(s18, s1);
    s0 = fmadd(s4, s2, s0);
    s2 = -fmul(s2, s3);
    s1 = fmadd(s1, s5, s2);
    s2 = -fmul(s5, s4);
    s4 = 0.0f;
    s2 = fmadd(s3, s18, s2);
    s3 = fmul(s1, s1);
    s3 = fmadd(s0, s0, s3);
    s3 = fmadd(s2, s2, s3);
    s5 = fsqrt(s3);
    s3 = f32_from_bits(0x29cccccdu);
    fa = s5; fb = s3;
    s3 = 0.0f;
    if (fa <= fb) goto B15;
// B12
    s3 = f32_from_bits(0x7f800000u);
    fa = s5; fb = s3;
    if (fa == fb) goto B19;
// B13
    s3 = 1.0f;
    s5 = fdiv(s3, s5);
B14:;
    s4 = fmul(s0, s5);
    s3 = fmul(s1, s5);
    s17 = fmul(s2, s5);
B15:;
    s0 = fmul(s16, s3);
    F.side_planes[3][0] = s4; F.side_planes[3][1] = s3;
    s0 = fmadd(s10, s4, s0);
    s0 = fmadd(s9, s17, s0);
    F.side_planes[3][2] = s17; F.side_planes[3][3] = s0;
    return;
B16:;
    s6 = 0.0f;
    goto B1;
B17:;
    s24 = 0.0f;
    goto B2;
B18:;
    s0 = kOverflowScale;
    s27 = fmul(s27, s0);
    s1 = fmul(s31, s0);
    s0 = fmul(s8, s0);
    s8 = 1.0f;
    s31 = fmul(s27, s27);
    s31 = fmadd(s1, s1, s31);
    s31 = fmadd(s0, s0, s31);
    s31 = fsqrt(s31);
    s31 = fdiv(s8, s31);
    s11 = fmul(s1, s31);
    s10 = fmul(s27, s31);
    s9 = fmul(s0, s31);
    goto B5;
B19:;
    s4 = 1.0f;
    s3 = kOverflowScale;
    s1 = fmul(s1, s3);
    s0 = fmul(s0, s3);
    s2 = fmul(s2, s3);
    s3 = fmul(s1, s1);
    s3 = fmadd(s0, s0, s3);
    s3 = fmadd(s2, s2, s3);
    s3 = fsqrt(s3);
    s5 = fdiv(s4, s3);
    goto B14;
B20:;
    s0 = kOverflowScale;
    s1 = fmul(s18, s0);
    s18 = fmul(s19, s0);
    s0 = fmul(s21, s0);
    s21 = 1.0f;
    s19 = fmul(s18, s18);
    s19 = fmadd(s1, s1, s19);
    s19 = fmadd(s0, s0, s19);
    s19 = fsqrt(s19);
    s19 = fdiv(s21, s19);
    s26 = fmul(s1, s19);
    s23 = fmul(s18, s19);
    s22 = fmul(s0, s19);
    goto B11;
B21:;
    s0 = kOverflowScale;
    s26 = fmul(s28, s0);
    s1 = fmul(s27, s0);
    s0 = fmul(s29, s0);
    s28 = 1.0f;
    s27 = fmul(s26, s26);
    s27 = fmadd(s1, s1, s27);
    s27 = fmadd(s0, s0, s27);
    s27 = fsqrt(s27);
    s27 = fdiv(s28, s27);
    s31 = fmul(s1, s27);
    s30 = fmul(s26, s27);
    s26 = fmul(s0, s27);
    goto B8;
}

// ---- sead_persp_proj_inline_b 0x8035a8c0 --------------------------------------------------------------------------

void frustum_set(Frustum& F, const float cam[3][4], SeadProjection& P, const FrustumSetConstants& k,
                 FrustumSetHooks& h) {
    float s0 = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0, s5 = 0, s6 = 0, s7 = 0, s8 = 0, s16 = 0, s17 = 0, s18 = 0, s19 = 0,
          s20 = 0, s21 = 0, s22 = 0, s23 = 0, fa = 0, fb = 0;
    float fovy_slot = 0;     // sp+0x14
    float offset[2] = {};    // x29+0x18 (sp+0x118)

    std::memcpy(F.view, cam, sizeof F.view);                               // B0: ldr q0 / stur q0, three rows
// B0
    s0 = cam[2][1]; s3 = cam[2][2];
    s1 = cam[1][1]; s2 = cam[1][2];
    s5 = cam[1][0];
    s4 = cam[2][0];
    s17 = cam[0][2];
    s6 = -fmul(s2, s0);
    s16 = -fmul(s3, s5);
    s18 = fmadd(s1, s3, s6);
    s6 = cam[0][0]; s7 = cam[0][1];
    s16 = fmadd(s2, s4, s16);
    s16 = fmul(s7, s16);
    s19 = fmadd(s6, s18, s16);
    s16 = -fmul(s1, s4);
    s16 = fmadd(s5, s0, s16);
    s19 = fmadd(s17, s16, s19);
    fa = s19; fb = 0.0f;
    if (fa == fb) goto B2;
// B1
    s21 = 1.0f;
    s20 = -s2;
    s19 = fdiv(s21, s19);
    s20 = fmul(s4, s20);
    s21 = -fmul(s17, s0);
    s23 = -fmul(s17, s4);
    s4 = -fmul(s7, s4);
    s22 = -fmul(s17, s1);
    s17 = -fmul(s17, s5);
    s22 = fmadd(s7, s2, s22);
    s21 = fmadd(s7, s3, s21);
    s0 = fmadd(s6, s0, s4);
    s4 = -fmul(s7, s5);
    s7 = cam[2][3];
    s2 = fmadd(s6, s2, s17);
    s1 = fmadd(s6, s1, s4);
    s4 = cam[0][3];
    s20 = fmadd(s5, s3, s20);
    s5 = cam[1][3];
    s3 = fmadd(s6, s3, s23);
    s21 = -fmul(s21, s19);
    s3 = fmul(s3, s19);
    s0 = -fmul(s0, s19);
    s18 = fmul(s18, s19);
    s20 = -fmul(s20, s19);
    s16 = fmul(s16, s19);
    F.inverse_view[2][0] = s16; F.inverse_view[2][1] = s0;
    s22 = fmul(s22, s19);
    s2 = -fmul(s2, s19);
    s1 = fmul(s1, s19);
    s6 = -fmul(s5, s21);
    s17 = -fmul(s5, s3);
    s5 = -fmul(s5, s0);
    F.inverse_view[0][0] = s18; F.inverse_view[0][1] = s21;
    F.inverse_view[1][0] = s20; F.inverse_view[1][1] = s3;
    F.inverse_view[2][2] = s1;
    s6 = fmadd(-s18, s4, s6);
    s17 = fmadd(-s20, s4, s17);
    s4 = fmadd(-s16, s4, s5);
    s6 = fmadd(-s22, s7, s6);
    s17 = fmadd(-s2, s7, s17);
    s0 = fmadd(-s1, s7, s4);
    F.inverse_view[0][2] = s22; F.inverse_view[0][3] = s6;
    F.inverse_view[1][2] = s2; F.inverse_view[1][3] = s17;
    F.inverse_view[2][3] = s0;
B2:;
    // B2: the view as 4x4, transposed (zip1 / zip2 / uzp2), w row (0, 0, 0, 1)
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 3; ++c) F.view44[r][c] = cam[c][r];
        F.view44[r][3] = r == 3 ? 1.0f : 0.0f;
    }

    // B3..B6: the derived type's update (guards taken as done)
    {
        const uint64_t t = P.vtable->runtime_type;                         // ldr x9, [x2]; ldr x9, [x9]
        if (t == k.type_no_update_a) {                                     // B3 -> B4, B5
        } else if (t == k.type_no_update_b) {                              // B73 -> B74 -> B5
        } else if (t == k.type_update) {                                   // B107 -> B108 -> B109
            h.derived_update(reinterpret_cast<uint64_t>(&P), P);
        } else if (const uint64_t o = h.runtime_type(t, P)) {              // B146: blr x9; cbz x0
            h.derived_update(o, P);                                        // B147 -> B109
        }
    }

    // B6..B8, B71, B72, B112, B113, B151: the offset
    {
        const uint64_t fn = P.vtable->get_offset;
        if (fn == k.offset_fields) {
            std::memcpy(offset, &P.params[7], 8);                          // B7: ldur x8, [x2, #0xb4]
        } else if (fn == k.offset_ortho) {                                 // B72
            s0 = P.params[4], s1 = P.params[5];
            s3 = 0.5f;
            s2 = fadd(s1, s0);
            s0 = fsub(s1, s0);
            s2 = fmul(s2, s3);
            s0 = fdiv(s2, s0);
            s1 = P.params[2], s2 = P.params[3];
            s4 = fadd(s2, s1);
            s1 = fsub(s1, s2);
            s3 = fmul(s4, s3);
            s1 = fdiv(s3, s1);
            offset[0] = s0, offset[1] = s1;
        } else if (fn == k.offset_matrix) {
            std::memcpy(offset, &P.params[20], 8);                         // B113: ldr x8, [x2, #0xe8]
        } else {
            h.get_offset(fn, P, offset);                                   // B151
        }
    }

    // B9..B11: F+0x269 = b[P+0xb], or the global mode's low byte when it is 2
    {
        uint32_t b = (uint8_t)P.depth_mode;                                // ldrb w9, [x2, #0xb]
        if (b == 2) b = (uint32_t)k.depth_mode & 0xff;
        set_depth_byte(F, b);
    }

    // B11, B12, B90..B97, B106, B114..B121, B136, B152: the matrix and the device matrix
    {
        bool rotate = false;
        if (P.matrix_dirty == 1) {
            const uint64_t fn = P.vtable->update_matrix;                   // B90
            if (fn == k.matrix_ortho) update_ortho(P, k);                  // B118
            else if (fn == k.matrix_perspective) update_perspective(P, k);   // B92
            else if (fn == k.matrix_explicit) std::memcpy(P.matrix, P.params, 0x40);   // B115
            else h.update_matrix(fn, P);                                   // B152
            P.matrix_dirty = 0, P.device_dirty = 1;                        // B96: strh 0x100
            rotate = true;
        } else if (P.device_dirty == 1) {                                  // B12
            rotate = true;
        }
        if (rotate) {                                                      // B97
            const uint64_t fn = P.vtable->rotate_matrix;
            const int32_t rotation = P.rotation;
            if (fn == k.rotate_default) rotate_default(P);                 // B98..B105
            else h.rotate_matrix(fn, P, rotation);                         // B136
            P.device_dirty = 0;                                            // B106
        }
    }

    // B13..B21 and their out-of-line blocks: near (s1), far (s8), fovy (sp+0x14), aspect (s3)
    {
        uint64_t fn = P.vtable->get_near;
        if (fn == k.near_a || fn == k.near_b) s1 = P.params[0];            // B14
        else if (fn == k.near_matrix) s1 = P.params[16];                   // B86
        else s1 = h.get_near(fn, P);                                       // B144
        fn = P.vtable->get_far;
        if (fn == k.far_a || fn == k.far_b) s8 = P.params[1];              // B16
        else if (fn == k.far_matrix) s8 = P.params[17];                    // B81
        else s8 = h.get_far(fn, P);                                        // B122
        fn = P.vtable->get_fovy;
        if (fn == k.fovy_a) fovy_slot = P.params[2];                       // B18
        else if (fn == k.fovy_zero) fovy_slot = 0.0f;                      // B87
        else if (fn == k.fovy_matrix) fovy_slot = P.params[18];            // B89
        else fovy_slot = h.get_fovy(fn, P);                                // B145
        fn = P.vtable->get_aspect;
        if (fn == k.aspect_a) {
            s3 = P.params[6];                                              // B21
        } else if (fn == k.aspect_ortho) {                                 // B78
            s4 = P.params[4], s3 = P.params[5];
            s3 = fsub(s3, s4);
            s4 = P.params[2], s5 = P.params[3];
            s4 = fsub(s4, s5);
            s3 = fdiv(s3, s4);
        } else if (fn == k.aspect_matrix) {
            s3 = P.params[19];                                             // B111
        } else {
            s3 = h.get_aspect(fn, P);                                      // B150
        }
    }

    frustum_projection_body(F, s1, s8, fovy_slot, s3, P.matrix, offset, false);   // B22..B70: the same code inline
}

// ---- frustum_from_projection 0x80360a60 (= sead_persp_proj_inline_b's B22..B70) ----------------------------------
//
// Generated from sead_persp_proj_inline_b's blocks; frustum_from_projection's are the same instructions (checked by
// symbolic evaluation: the inverse and F+0x269 test (B2, B3 = B28, B29), frustum_corners_set 0x80361370 = B31's
// inline copy after the tangents (up to an fmul's operand order), f_8035bf10 (B29 = B83), the box and the planes
// (B6..B32 = B47..B123)) and tested against 0x80360a60 by tests/frustum_set.

void frustum_from_projection(Frustum& F, float near_z, float far_z, float fovy, float aspect, const float m[4][4],
                             const float offset_in[2]) {
    frustum_projection_body(F, near_z, far_z, fovy, aspect, m, offset_in, true);
}

// corners_call: frustum_from_projection 0x80360a60, whose corners come from frustum_corners_set 0x80361370 (its
// fmul 0x803613a8 is aspect · tan); false: sead_persp_proj_inline_b's inline copy (fmul 0x8035af98: tan · aspect).
// The operand order decides which NaN a product of two NaNs keeps.
void frustum_projection_body(Frustum& F, float near_z, float far_z, float fovy, float aspect, const float m[4][4],
                             const float offset_in[2], bool corners_call) {
    float s0 = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0, s5 = 0, s6 = 0, s7 = 0, s8 = 0, s9 = 0, s10 = 0, s11 = 0, s12 = 0,
          s13 = 0, s14 = 0, s15 = 0, s16 = 0, s17 = 0, s18 = 0, s19 = 0, s20 = 0, s21 = 0, s22 = 0, s23 = 0, s24 = 0,
          s25 = 0, s26 = 0, s27 = 0, s28 = 0, s29 = 0, s30 = 0, s31 = 0, fa = 0, fb = 0;
    float nrm[18] = {};      // sp+0x18: the 6 world normals
    float cor[24] = {};      // sp+0x60: the 8 world corners
    float f44_slot = 0;      // sp+8 (B29 keeps s3 there)
    float det_slot = 0;      // sp+0 (B29 keeps the determinant there)
    uint32_t w2 = 0;
    uint32_t x9 = 0;
    (void)s9, (void)s10, (void)s11, (void)s12, (void)s13, (void)s14, (void)s15;

    // m and offset_in may be F's own F+0x148 / F+0x1e8 (light_local_shadow_update): each row is loaded before it is
    // stored (ldr q / str q), the depth terms read from m after, the offset loaded before it is stored
    float mm[4][4];
    std::memcpy(mm, m, sizeof mm);
    uint64_t offset;
    std::memcpy(&offset, offset_in, 8);
    s1 = near_z, s8 = far_z, s3 = aspect;
    const float fovy_slot = fovy;
    // B22..B26
    s0 = fovy_slot;
    s28 = fsub(s8, s1);
    fa = s8, fb = s1;
    std::memcpy(F.projection, mm, sizeof F.projection);                    // q4, q5, q17, q18 to F+0x148
    F.aspect = s3;
    s3 = 1.0f;
    F.near_z = s1;
    F.far_z = s8;
    F.fovy = s0;
    std::memcpy(F.offset, &offset, 8);                                     // str x9, [x19, #0x1e8]
    if (!(fa == fb)) s3 = fdiv(s3, s28);                                   // B23
    F.inv_depth_range = s3;                                                // B24
    {
        uint32_t w9 = flags_byte(F) & 0xfffffffeu;
        s29 = -0.5f;
        s3 = m[3][2];
        w9 = w9 + (s3 < s29 ? 1u : 0u);                                    // cinc mi
        set_flags_byte(F, w9);
        w9 = w9 & 0xfffffffdu;
        s6 = m[3][2];
        s6 = s6 < s29 ? m[2][3] : m[2][2];                                 // csel x10 (0x2c / 0x28) mi; ldr [x8, x10]
        const uint32_t w10 = s6 > 0.0f ? 2u : 0u;                          // b.gt B126
        set_flags_byte(F, w9 | w10);                                       // B26
    }
    s4 = mm[0][0], s6 = mm[0][1], s7 = mm[0][2], s16 = mm[0][3];
    s5 = mm[1][0], s20 = mm[1][1], s19 = mm[1][2], s21 = mm[1][3];
    s17 = mm[2][0], s25 = mm[2][1], s22 = mm[2][2], s27 = mm[2][3];
    s18 = mm[3][0], s23 = mm[3][1], s26 = mm[3][2], s24 = mm[3][3];
    s30 = m[3][2];
    fa = s30, fb = s29;
    if (!(fa < fb)) goto B82;
    s1 = fmul(s1, s8);                                                     // B27
    s28 = fdiv(s28, s1);
    x9 = 0x2c;
    goto B28;
B82:
    x9 = 0x28;
B28:
    s1 = x9 == 0x2c ? m[2][3] : m[2][2];                                   // ldr s1, [x8, x9] (x8 = P+0xc)
// B28
    s29 = fmul(s19, s17);
    s2 = 1.5f;
    s9 = fmul(s21, s22);
    s31 = fmul(s20, s22);
    s8 = fmul(s21, s25);
    s10 = fmul(s20, s27);
    s12 = fmul(s21, s17);
    s13 = fmul(s20, s17);
    s15 = fmul(s19, s25);
    s30 = fmul(s29, s24);
    s11 = fmul(s10, s18);
    s14 = fmul(s13, s26);
    s1 = fmul(s28, s1);
    s28 = fmul(s5, s27);
    s1 = std::fabs(s1);
    s30 = fmadd(s28, s26, s30);
    fa = s1; fb = s2;
    s2 = fmul(s19, s27);
    s30 = fmadd(s9, s18, s30);
    w2 = (!(fa > fb)) ? 1 : 0;
    s1 = fmul(s2, s23);
    set_depth_byte(F, w2);   // 8035aca8
    s30 = fmul(s6, s30);
    s1 = fmadd(s31, s24, s1);
    s1 = fmadd(s8, s26, s1);
    s1 = fmadd(s4, s1, s30);
    s30 = fmul(s5, s25);
    s11 = fmadd(s30, s24, s11);
    s11 = fmadd(s12, s23, s11);
    s1 = fmadd(s7, s11, s1);
    s11 = fmul(s5, s22);
    s14 = fmadd(s11, s23, s14);
    s14 = fmadd(s15, s18, s14);
    s1 = fmadd(s16, s14, s1);
    s14 = fmul(s15, s24);
    s10 = fmadd(s10, s26, s14);
    s9 = fmadd(s9, s23, s10);
    s1 = fmadd(-s4, s9, s1);
    s9 = fmul(s2, s18);
    s9 = fmadd(s11, s24, s9);
    s9 = fmadd(s12, s26, s9);
    s1 = fmadd(-s6, s9, s1);
    s9 = fmul(s13, s24);
    s9 = fmadd(s28, s23, s9);
    s9 = fmadd(s8, s18, s9);
    s1 = fmadd(-s7, s9, s1);
    s9 = fmul(s31, s18);
    s9 = fmadd(s30, s26, s9);
    s9 = fmadd(s29, s23, s9);
    s0 = fmadd(-s16, s9, s1);
    fa = s0; fb = 0.0f;
    if (fa == fb) goto B30;
// B29
    s12 = -fmul(s23, s17);
    f44_slot = s3;
    s3 = -fmul(s23, s27);
    det_slot = s0;
    s10 = -fmul(s26, s25);
    s15 = -fmul(s26, s27);
    s0 = -fmul(s18, s27);
    s8 = fmadd(s20, s27, -s8);
    s27 = fmadd(s19, s25, -s31);
    s11 = -fmul(s26, s17);
    s14 = -fmul(s26, s5);
    s1 = -fmul(s26, s21);
    s3 = fmadd(s25, s24, s3);
    s12 = fmadd(s25, s18, s12);
    s25 = -fmul(s23, s19);
    s13 = -fmul(s24, s20);
    s10 = fmadd(s22, s23, s10);
    s13 = fmadd(s21, s23, s13);
    s0 = fmadd(s17, s24, s0);
    s28 = fmadd(s21, s17, -s28);
    s30 = fmadd(s20, s17, -s30);
    s31 = -fmul(s18, s21);
    s1 = fmadd(s19, s24, s1);
    s11 = fmadd(s22, s18, s11);
    s26 = fmadd(s20, s26, s25);
    s25 = fmadd(s22, s24, s15);
    s24 = fmadd(s5, s24, s31);
    s31 = fmadd(s19, s18, s14);
    s18 = -fmul(s18, s20);
    s2 = fmadd(s21, s22, -s2);
    s22 = fmadd(s5, s22, -s29);
    s15 = -s16;
    s9 = -s4;
    s14 = fmadd(s5, s23, s18);
    s17 = -fmul(s3, s19);
    s17 = fmadd(s20, s25, s17);
    s23 = fmadd(-s21, s10, s17);
    s17 = fmul(s7, s13);
    s29 = fmadd(s6, s1, s17);
    s17 = -fmul(s0, s7);
    s17 = fmadd(s4, s25, s17);
    s29 = fmadd(s16, s26, s29);
    s26 = -fmul(s26, s4);
    s15 = fmadd(s15, s11, s17);
    s17 = fmul(s16, s31);
    s17 = fmadd(s7, s24, s17);
    s17 = fmadd(s9, s1, s17);
    s1 = -fmul(s0, s20);
    s1 = fmadd(s5, s3, s1);
    s18 = fmadd(-s21, s12, s1);
    s1 = fmul(s21, s11);
    s21 = fmul(s16, s12);
    s1 = fmadd(s19, s0, s1);
    s0 = fmadd(s6, s0, s21);
    s21 = fmul(s16, s10);
    s0 = fmadd(s9, s3, s0);
    s1 = fmadd(-s5, s25, s1);
    s21 = fmadd(s7, s3, s21);
    s3 = -fmul(s11, s20);
    s3 = fmadd(s5, s10, s3);
    s5 = -s6;
    s19 = fmadd(s19, s12, s3);
    s3 = -fmul(s12, s7);
    s3 = fmadd(s6, s11, s3);
    s20 = fmadd(s9, s10, s3);
    s3 = fmul(s16, s22);
    s3 = fmadd(s7, s28, s3);
    s3 = fmadd(s9, s2, s3);
    s9 = fmul(s7, s8);
    s7 = -s7;
    s8 = -fmul(s8, s4);
    s26 = fmadd(s7, s14, s26);
    s2 = fmadd(s6, s2, s9);
    s9 = -fmul(s13, s4);
    s4 = -fmul(s27, s4);
    s6 = fmadd(s5, s25, s21);
    s4 = fmadd(s7, s30, s4);
    s9 = fmadd(s16, s14, s9);
    s21 = fmadd(s5, s31, s26);
    s2 = fmadd(s16, s27, s2);
    s16 = fmadd(s16, s30, s8);
    s4 = fmadd(s5, s22, s4);
    s22 = det_slot;
    s7 = fmadd(s5, s24, s9);
    s16 = fmadd(s5, s28, s16);
    s5 = 1.0f;
    s5 = fdiv(s5, s22);
    s0 = fmul(s0, s5);
    s1 = fmul(s1, s5);
    s6 = fmul(s6, s5);
    s22 = fmul(s23, s5);
    s2 = fmul(s2, s5);
    F.inverse_projection[2][1] = s0;
    s0 = fmul(s7, s5);
    F.inverse_projection[1][0] = s1;
    s1 = fmul(s15, s5);
    F.inverse_projection[0][1] = s6;
    s6 = fmul(s29, s5);
    F.inverse_projection[0][0] = s22;
    F.inverse_projection[0][3] = s2;
    F.inverse_projection[2][2] = s0;
    s0 = fmul(s16, s5);
    F.inverse_projection[1][1] = s1;
    s1 = fmul(s17, s5);
    F.inverse_projection[0][2] = s6;
    F.inverse_projection[2][3] = s0;
    s0 = fmul(s19, s5);
    F.inverse_projection[1][2] = s1;
    s1 = fmul(s3, s5);
    s3 = f44_slot;
    F.inverse_projection[3][0] = s0;
    s0 = fmul(s20, s5);
    F.inverse_projection[1][3] = s1;
    s1 = fmul(s18, s5);
    F.inverse_projection[3][1] = s0;
    s0 = fmul(s21, s5);
    F.inverse_projection[2][0] = s1;
    F.inverse_projection[3][2] = s0;
    s0 = fmul(s4, s5);
    F.inverse_projection[3][3] = s0;
B30:;
    s0 = -0.5f;
    fa = s3; fb = s0;
    if (!(fa < fb)) goto B83;
// B31
    s0 = fovy_slot;
    s0 = math::math_tanf(s0);   // 8035af14
    F.unk_1d8 = s0;
    s0 = F.fovy;
    s1 = 0.5f;
    s0 = fmul(s0, s1);
    s0 = math::math_tanf(s0);   // 8035af28
    s1 = 1.0f;
    s3 = F.offset[0];
    s6 = F.offset[1];
    s4 = 2.0f;
    s7 = F.near_z;
    s18 = F.far_z;
    s16 = -2.0f;
    F.tan_half_fovy = s0;
    s26 = 0.0f;
    s2 = fdiv(s1, s0);
    s25 = f32_from_bits(0x29cccccdu);
    s27 = 0.0f;
    s5 = fmadd(s3, s4, s1);
    s4 = fmadd(s6, s4, s1);
    s3 = fmadd(s3, s16, s1);
    s1 = fmadd(s6, s16, s1);
    s16 = -fmul(s0, s1);
    s6 = fmul(s0, s4);
    F.inv_tan_half_fovy = s2;
    s2 = F.aspect;
    s19 = fmul(s18, s16);
    s4 = fmul(s7, s6);
    s20 = fmul(s18, s6);
    s6 = -s18;
    s1 = -fmul(s0, s2);
    s0 = corners_call ? fmul(s2, s0) : fmul(s0, s2);                       // 0x803613a8 / 0x8035af98
    F.far_corners[1][1] = s20; F.far_corners[1][2] = s6;
    F.far_corners[3][1] = s19; F.far_corners[3][2] = s6;
    s21 = fsub(s4, s19);
    s17 = fmul(s1, s3);
    s2 = fmul(s0, s5);
    s0 = fmul(s7, s16);
    s3 = fmul(s7, s17);
    s16 = fmul(s18, s17);
    s5 = fmul(s18, s2);
    s1 = fmul(s7, s2);
    s2 = -s7;
    s7 = fsub(s18, s7);
    s18 = -fmul(s21, s7);
    s23 = -s7;
    F.near_corners[1][1] = s4; F.near_corners[1][2] = s2;
    F.near_corners[3][1] = s0; F.near_corners[3][2] = s2;
    s17 = fsub(s3, s16);
    F.far_corners[0][0] = s16; F.far_corners[0][1] = s19;
    F.far_corners[0][2] = s6; F.far_corners[1][0] = s16;
    F.far_corners[2][2] = s6; F.far_corners[3][0] = s5;
    s6 = fsub(s0, s19);
    F.near_corners[0][0] = s3; F.near_corners[0][1] = s0;
    F.near_corners[0][2] = s2; F.near_corners[1][0] = s3;
    F.near_corners[2][0] = s1; F.near_corners[2][1] = s4;
    F.near_corners[2][2] = s2; F.near_corners[3][0] = s1;
    F.far_corners[2][0] = s5; F.far_corners[2][1] = s20;
    s19 = -fmul(s7, s17);
    s18 = fmadd(s6, s7, s18);
    s24 = -fmul(s17, s6);
    s22 = fmadd(s7, s17, s19);
    s24 = fmadd(s17, s21, s24);
    s21 = fmul(s22, s22);
    s21 = fmadd(s18, s18, s21);
    s21 = fmadd(s24, s24, s21);
    s28 = fsqrt(s21);
    s21 = 0.0f;
    fa = s28; fb = s25;
    s25 = 0.0f;
    if (fa <= fb) goto B35;
// B32
    s25 = f32_from_bits(0x7f800000u);
    fa = s28; fb = s25;
    if (fa == fb) goto B129;
// B33
    s25 = 1.0f;
    s25 = fdiv(s25, s28);
B34:;
    s27 = fmul(s18, s25);
    s26 = fmul(s22, s25);
    s25 = fmul(s24, s25);
B35:;
    s18 = fmul(s0, s26);
    s22 = fsub(s4, s20);
    F.side_planes[0][0] = s27; F.side_planes[0][1] = s26;
    s18 = fmadd(s3, s27, s18);
    s27 = 0.0f;
    s18 = fmadd(s2, s25, s18);
    F.side_planes[0][2] = s25; F.side_planes[0][3] = s18;
    s25 = fsub(s0, s20);
    s18 = fsub(s1, s5);
    s20 = -fmul(s25, s7);
    s26 = -fmul(s18, s22);
    s24 = fmadd(s22, s7, s20);
    s20 = fmul(s18, s23);
    s25 = fmadd(s18, s25, s26);
    s23 = fmadd(s7, s18, s20);
    s26 = fmul(s23, s23);
    s26 = fmadd(s24, s24, s26);
    s26 = fmadd(s25, s25, s26);
    s28 = fsqrt(s26);
    s26 = f32_from_bits(0x29cccccdu);
    fa = s28; fb = s26;
    s26 = 0.0f;
    if (fa <= fb) goto B38;
// B36
    s21 = f32_from_bits(0x7f800000u);
    fa = s28; fb = s21;
    if (fa == fb) goto B130;
// B37
    s21 = 1.0f;
    s21 = fdiv(s21, s28);
    s27 = fmul(s24, s21);
    s26 = fmul(s23, s21);
    s21 = fmul(s25, s21);
B38:;
    s23 = fmul(s4, s26);
    s16 = fsub(s1, s16);
    F.side_planes[1][0] = s27; F.side_planes[1][1] = s26;
    s24 = 0.0f;
    s19 = fmadd(s7, s16, s19);
    s16 = -fmul(s16, s22);
    s23 = fmadd(s1, s27, s23);
    s17 = fmadd(s17, s22, s16);
    s23 = fmadd(s2, s21, s23);
    s16 = fmul(s19, s19);
    F.side_planes[1][2] = s21; F.side_planes[1][3] = s23;
    s21 = -fmul(s22, s7);
    s23 = 0.0f;
    s21 = fmadd(s22, s7, s21);
    s22 = f32_from_bits(0x29cccccdu);
    s16 = fmadd(s21, s21, s16);
    s16 = fmadd(s17, s17, s16);
    s25 = fsqrt(s16);
    s16 = 0.0f;
    fa = s25; fb = s22;
    s22 = 0.0f;
    if (fa <= fb) goto B42;
// B39
    s22 = f32_from_bits(0x7f800000u);
    fa = s25; fb = s22;
    if (fa == fb) goto B132;
// B40
    s22 = 1.0f;
    s22 = fdiv(s22, s25);
B41:;
    s24 = fmul(s21, s22);
    s23 = fmul(s19, s22);
    s22 = fmul(s17, s22);
B42:;
    s4 = fmul(s4, s23);
    F.side_planes[2][0] = s24; F.side_planes[2][1] = s23;
    s4 = fmadd(s3, s24, s4);
    s4 = fmadd(s2, s22, s4);
    F.side_planes[2][2] = s22; F.side_planes[2][3] = s4;
    s4 = fsub(s3, s5);
    s3 = -fmul(s6, s7);
    s5 = fmadd(s6, s7, s3);
    s3 = fmadd(s7, s4, s20);
    s4 = -fmul(s4, s6);
    s7 = 0.0f;
    s4 = fmadd(s18, s6, s4);
    s6 = fmul(s3, s3);
    s6 = fmadd(s5, s5, s6);
    s6 = fmadd(s4, s4, s6);
    s17 = fsqrt(s6);
    s6 = f32_from_bits(0x29cccccdu);
    fa = s17; fb = s6;
    s6 = 0.0f;
    if (fa <= fb) goto B46;
// B43
    s6 = f32_from_bits(0x7f800000u);
    fa = s17; fb = s6;
    if (fa == fb) goto B131;
// B44
    s6 = 1.0f;
    s16 = fdiv(s6, s17);
B45:;
    s7 = fmul(s5, s16);
    s6 = fmul(s3, s16);
    s16 = fmul(s4, s16);
B46:;
    s0 = fmul(s0, s6);
    F.side_planes[3][0] = s7; F.side_planes[3][1] = s6;
    s0 = fmadd(s1, s7, s0);
    s0 = fmadd(s2, s16, s0);
    F.side_planes[3][2] = s16; F.side_planes[3][3] = s0;
    goto B47;
B129:;
    s26 = 1.0f;
    s25 = kOverflowScale;
    s22 = fmul(s22, s25);
    s18 = fmul(s18, s25);
    s24 = fmul(s24, s25);
    s25 = fmul(s22, s22);
    s25 = fmadd(s18, s18, s25);
    s25 = fmadd(s24, s24, s25);
    s25 = fsqrt(s25);
    s25 = fdiv(s26, s25);
    goto B34;
B130:;
    s26 = 1.0f;
    s21 = kOverflowScale;
    s23 = fmul(s23, s21);
    s24 = fmul(s24, s21);
    s21 = fmul(s25, s21);
    s25 = fmul(s23, s23);
    s25 = fmadd(s24, s24, s25);
    s25 = fmadd(s21, s21, s25);
    s25 = fsqrt(s25);
    s25 = fdiv(s26, s25);
    s27 = fmul(s24, s25);
    s26 = fmul(s23, s25);
    s21 = fmul(s21, s25);
    goto B38;
B131:;
    s7 = 1.0f;
    s6 = kOverflowScale;
    s3 = fmul(s3, s6);
    s5 = fmul(s5, s6);
    s4 = fmul(s4, s6);
    s6 = fmul(s3, s3);
    s6 = fmadd(s5, s5, s6);
    s6 = fmadd(s4, s4, s6);
    s6 = fsqrt(s6);
    s16 = fdiv(s7, s6);
    goto B45;
B132:;
    s23 = 1.0f;
    s22 = kOverflowScale;
    s19 = fmul(s19, s22);
    s21 = fmul(s21, s22);
    s17 = fmul(s17, s22);
    s22 = fmul(s19, s19);
    s22 = fmadd(s21, s21, s22);
    s22 = fmadd(s17, s17, s22);
    s22 = fsqrt(s22);
    s22 = fdiv(s23, s22);
    goto B41;
B83:
    frustum_ortho_corners(F, F.inverse_projection, w2);                    // B83: bl f_8035bf10 (x2 = w2)
    s0 = F.near_corners[1][1];
    s1 = F.near_corners[0][1];
    F.inv_tan_half_fovy = 1.0f;
    s0 = fsub(s0, s1);
    F.unk_1d8 = s0;
    F.tan_half_fovy = s0;
B47:
    // B47: the world box from (+FLT_MAX, -FLT_MAX) over the 8 corners through the inverse view
    s0 = F.inverse_view[0][0], s2 = F.inverse_view[0][1];
    s1 = F.inverse_view[0][2], s17 = F.inverse_view[0][3];
    s3 = F.inverse_view[1][0], s4 = F.inverse_view[1][1];
    s18 = f32_from_bits(0xff7fffffu);
    s5 = F.inverse_view[1][2], s19 = F.inverse_view[1][3];
    s6 = F.inverse_view[2][0], s7 = F.inverse_view[2][1];
    s16 = F.inverse_view[2][2];
    s20 = f32_from_bits(0x7f7fffffu);
    s23 = F.inverse_view[2][3];
    for (int j = 0; j < 3; ++j) F.aabb_min[j] = f32_from_bits(0x7f7fffffu);   // str x8, [x19, #0x250] / #0x258 / #0x260
    for (int j = 0; j < 3; ++j) F.aabb_max[j] = f32_from_bits(0xff7fffffu);
    s24 = s18;
    s25 = s18;
    s21 = s20;
    s22 = s20;
    for (int i = 0; i < 8; ++i) {
        // B51
        s26 = corner(F, i, 0), s29 = corner(F, i, 1);
        s30 = corner(F, i, 2);
// B51
    s27 = fmul(s2, s29);
    s27 = fmadd(s0, s26, s27);
    s27 = fmadd(s1, s30, s27);
    s28 = fadd(s17, s27);
    s27 = fmul(s4, s29);
    s29 = fmul(s7, s29);
    fa = s20; fb = s28;
    s27 = fmadd(s3, s26, s27);
    s26 = fmadd(s6, s26, s29);
    s27 = fmadd(s5, s30, s27);
    s26 = fmadd(s16, s30, s26);
    s27 = fadd(s19, s27);
    s26 = fadd(s23, s26);
    cor[3 * i] = s28, cor[3 * i + 1] = s27, cor[3 * i + 2] = s26;   // + stur s26 at 0x8035b2d4   // 8035b2d0
    if (fa > fb) goto B58;
// B52
    fa = s21; fb = s27;
    if (fa > fb) goto B59;
B53:;
    fa = s22; fb = s26;
    if (fa > fb) goto B60;
B54:;
    fa = s18; fb = s28;
    if (fa < fb) goto B61;
B55:;
    fa = s24; fb = s27;
    if (fa < fb) goto B48;
B56:;
    fa = s25; fb = s26;
    if (!(fa < fb)) goto B50;
B57:;
    s25 = s26;
    F.aabb_max[2] = s26;
    goto B50;
        goto B50;
B58:;
    s20 = s28;
    F.aabb_min[0] = s28;
    fa = s21; fb = s27;
    if (!(fa > fb)) goto B53;
B59:;
    s21 = s27;
    F.aabb_min[1] = s27;
    fa = s22; fb = s26;
    if (!(fa > fb)) goto B54;
B60:;
    s22 = s26;
    F.aabb_min[2] = s26;
    fa = s18; fb = s28;
    if (!(fa < fb)) goto B55;
B61:;
    s18 = s28;
    F.aabb_max[0] = s28;
    fa = s24; fb = s27;
    if (!(fa < fb)) goto B56;
// B62
    goto B48;
B48:;
    s24 = s27;
    F.aabb_max[1] = s27;
    fa = s25; fb = s26;
    if (fa < fb) goto B57;
        goto B50;
    B50:;
    }
// B63
    s18 = F.side_planes[0][0]; s19 = F.side_planes[0][1];
    s17 = 0.0f;
    s21 = F.side_planes[1][0]; s22 = F.side_planes[1][1];
    s20 = fmul(s2, s17);
    s23 = fmul(s4, s17);
    s24 = fmul(s7, s17);
    s25 = fmul(s2, s19);
    s26 = fmul(s4, s19);
    s19 = fmul(s7, s19);
    s20 = fmadd(s0, s17, s20);
    s23 = fmadd(s3, s17, s23);
    s17 = fmadd(s6, s17, s24);
    s24 = fmul(s2, s22);
    s25 = fmadd(s0, s18, s25);
    s26 = fmadd(s3, s18, s26);
    s18 = fmadd(s6, s18, s19);
    s19 = fmul(s4, s22);
    s22 = fmul(s7, s22);
    s24 = fmadd(s0, s21, s24);
    s20 = fadd(s1, s20);
    s17 = fadd(s16, s17);
    s19 = fmadd(s3, s21, s19);
    s21 = fmadd(s6, s21, s22);
    s22 = F.side_planes[0][2];
    s25 = fmadd(s1, s22, s25);
    s26 = fmadd(s5, s22, s26);
    s18 = fmadd(s16, s22, s18);
    s22 = F.side_planes[1][2];
    nrm[0] = s25; nrm[1] = s26;
    s24 = fmadd(s1, s22, s24);
    s19 = fmadd(s5, s22, s19);
    s21 = fmadd(s16, s22, s21);
    s22 = fadd(s5, s23);
    nrm[6] = s20; nrm[7] = s22;
    s20 = -0.0f;
    nrm[2] = s18; nrm[3] = s24;
    nrm[4] = s19; nrm[5] = s21;
    s19 = F.side_planes[2][2];
    s18 = fmul(s2, s20);
    s18 = fmadd(s0, s20, s18);
    s18 = fsub(s18, s1);
    nrm[8] = s17; nrm[9] = s18;
    s17 = fmul(s4, s20);
    s18 = fmul(s7, s20);
    s17 = fmadd(s3, s20, s17);
    s18 = fmadd(s6, s20, s18);
    s17 = fsub(s17, s5);
    s18 = fsub(s18, s16);
    nrm[10] = s17; nrm[11] = s18;
    s17 = F.side_planes[2][0]; s18 = F.side_planes[2][1];
    s20 = fmul(s2, s18);
    s21 = fmul(s4, s18);
    s18 = fmul(s7, s18);
    s20 = fmadd(s0, s17, s20);
    s21 = fmadd(s3, s17, s21);
    s17 = fmadd(s6, s17, s18);
    s20 = fmadd(s1, s19, s20);
    s21 = fmadd(s5, s19, s21);
    s17 = fmadd(s16, s19, s17);
    s18 = F.side_planes[3][0]; s19 = F.side_planes[3][1];
    nrm[12] = s20; nrm[13] = s21;
    s20 = F.side_planes[3][2];
    s2 = fmul(s2, s19);
    s0 = fmadd(s0, s18, s2);
    s2 = -1.0f;
    s0 = fmadd(s1, s20, s0);
    s1 = fmul(s7, s19);
    s1 = fmadd(s6, s18, s1);
    nrm[14] = s17; nrm[15] = s0;
    s0 = fmul(s4, s19);
    s1 = fmadd(s16, s20, s1);
    s0 = fmadd(s3, s18, s0);
    s0 = fmadd(s5, s20, s0);
    nrm[16] = s0; nrm[17] = s1;
    s0 = f32_from_bits(0x29cccccdu);
    s1 = 1.0f;
    for (int i = 0; i < 6; ++i) {
        float* const n = &nrm[3 * i];                                      // x12 = sp+0x18 + x9
        // B64
        s3 = n[0], s4 = n[1];
        s5 = fmul(s4, s4);
        s6 = fmadd(s3, s3, s5);
        s5 = n[2];
        s6 = fmadd(s5, s5, s6);
        s6 = fsqrt(s6);
        fa = s6, fb = s0;
        if (fa <= fb) goto B116;
        s7 = f32_from_bits(0x7f800000u);                                   // B65
        fa = s6, fb = s7;
        if (fa == fb) goto B123;
        s6 = fdiv(s1, s6);                                                 // B66
        goto B67;
    B123:
        s7 = 1.0f;
        s6 = kOverflowScale;
        s4 = fmul(s4, s6);
        s3 = fmul(s3, s6);
        s5 = fmul(s5, s6);
        s6 = fmul(s4, s4);
        s6 = fmadd(s3, s3, s6);
        s6 = fmadd(s5, s5, s6);
        s6 = fsqrt(s6);
        s6 = fdiv(s7, s6);
    B67:
        s3 = fmul(s3, s6);
        s4 = fmul(s4, s6);
        n[0] = s3, n[1] = s4;
        s5 = fmul(s5, s6);
        goto B68;
    B116:
        n[0] = 0.0f, n[1] = 0.0f;                                          // str xzr, [x12]
        s5 = 0.0f;
        s4 = 0.0f;
        s3 = 0.0f;
    B68:
        s4 = fmul(s4, s4);
        n[2] = s5;
        s3 = fmadd(s3, s3, s4);
        s4 = f32_from_bits(0x38d1b717u);
        s3 = fmadd(s5, s5, s3);
        s3 = fsqrt(s3);
        s3 = fadd(s3, s2);
        s3 = std::fabs(s3);
        fa = s3, fb = s4;
        if (!(fa <= fb)) {                                                 // b.hi B117
            n[0] = kFallbackNormal[0], n[1] = kFallbackNormal[1];          // B117
            n[2] = kFallbackNormal[2];
        }
    }
    {
        float x9a = 0, x9b = 0, x10a = 0, x10b = 0, w8a = 0, w9a = 0, w10a = 0;
// B70
    x10a = nrm[3]; x10b = nrm[4];
    s2 = cor[6]; s3 = cor[7];
    x9a = nrm[0]; x9b = nrm[1];
    s0 = cor[0]; s1 = cor[1];
    s4 = cor[12]; s5 = cor[13];
    s6 = cor[2]; s7 = cor[3];
    F.world_planes[1][0] = x10a; F.world_planes[1][1] = x10b;
    x10a = nrm[6]; x10b = nrm[7];
    F.world_planes[0][0] = x9a; F.world_planes[0][1] = x9b;
    w9a = nrm[5];
    s17 = F.world_planes[1][1];
    s16 = F.world_planes[0][0];
    s3 = -fmul(s3, s17);
    s17 = F.world_planes[1][0];
    F.world_planes[2][0] = x10a; F.world_planes[2][1] = x10b;
    x10a = nrm[9]; x10b = nrm[10];
    F.world_planes[1][2] = w9a;
    w9a = nrm[2];
    F.world_planes[3][0] = x10a; F.world_planes[3][1] = x10b;
    x10a = nrm[12]; x10b = nrm[13];
    F.world_planes[0][2] = w9a;
    w9a = nrm[11];
    s2 = fmadd(-s17, s2, s3);
    s3 = F.world_planes[0][1];
    s17 = F.world_planes[2][1];
    F.world_planes[4][0] = x10a; F.world_planes[4][1] = x10b;
    w10a = nrm[8];
    F.world_planes[3][2] = w9a;
    w9a = nrm[14];
    s3 = -fmul(s1, s3);
    s1 = -fmul(s1, s17);
    s17 = F.world_planes[2][0];
    F.world_planes[2][2] = w10a;
    F.world_planes[4][2] = w9a;
    x9a = nrm[15]; x9b = nrm[16];
    w8a = nrm[17];
    s3 = fmadd(-s16, s0, s3);
    F.world_planes[5][0] = x9a; F.world_planes[5][1] = x9b;
    F.world_planes[5][2] = w8a;
    s0 = fmadd(-s17, s0, s1);
    s17 = F.world_planes[3][1];
    s1 = cor[4]; s16 = cor[5];
    s5 = -fmul(s5, s17);
    s17 = F.world_planes[3][0];
    s4 = fmadd(-s17, s4, s5);
    s17 = F.world_planes[4][1];
    s5 = F.world_planes[4][0];
    s1 = -fmul(s1, s17);
    s17 = F.world_planes[1][2];
    s1 = fmadd(-s5, s7, s1);
    s5 = cor[8]; s7 = cor[9];
    s2 = fmadd(-s17, s5, s2);
    s5 = F.world_planes[0][2];
    F.world_planes[1][3] = s2;
    s2 = F.world_planes[5][1];
    s3 = fmadd(-s5, s6, s3);
    s5 = F.world_planes[2][2];
    F.world_planes[0][3] = s3;
    s0 = fmadd(-s5, s6, s0);
    s5 = cor[14];
    s6 = F.world_planes[3][2];
    F.world_planes[2][3] = s0;
    s0 = F.world_planes[5][0];
    s4 = fmadd(-s6, s5, s4);
    s5 = F.world_planes[4][2];
    F.world_planes[3][3] = s4;
    s1 = fmadd(-s5, s16, s1);
    s5 = cor[10]; s6 = cor[11];
    F.world_planes[4][3] = s1;
    s2 = -fmul(s5, s2);
    s0 = fmadd(-s0, s7, s2);
    s2 = F.world_planes[5][2];
    s0 = fmadd(-s2, s6, s0);
    F.world_planes[5][3] = s0;
    }
}

}  // namespace hr::port::view
