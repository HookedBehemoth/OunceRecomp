// f_80353bc0; the overview is in shadow/direct_projection_update.h.
#include "port/shadow/direct_projection_update.h"

#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"

namespace hr::port::shadow {

using a64::fadd;
using a64::fdiv;
using a64::fmadd;
using a64::fmul;
using a64::fsub;
using a64::fmsub;
using a64::fneg;
using a64::fnmsub;
using a64::fnmul;

void direct_projection_update(ShadowCascadeProjection& p, int32_t global_depth_mode) {
    if (p.dirty_f0 != 1) return;                                        // B0
    // B1: the depths, the corners' z and the determinant
    const float* m = p.matrix;
    const float p0 = m[0], p1 = m[1], p2 = m[2], p3 = m[3], p4 = m[4], p5 = m[5], p6 = m[6], p7 = m[7], p8 = m[8],
                p9 = m[9], p10 = m[10], p11 = m[11], p12 = m[12], p13 = m[13], p14 = m[14], p15 = m[15];
    int32_t mode = p.depth_mode;                                        // ldrsb w8, [x0, #0xb]
    if (mode == 2) mode = global_depth_mode;                            // csel w8, w9, w8, eq
    const float a = static_cast<uint32_t>(mode) < 2u ? 1.0f : 0.0f;     // fcsel lo
    const float b = mode == 0 ? -1.0f : 0.0f;                           // fcsel eq
    const float z0 = p.depth_swap != 0 ? a : b;                         // fcsel s3, s2, s1, ne
    const float z1 = p.depth_swap != 0 ? b : a;                         // fcsel s1, s1, s2, ne
    float s24 = fmul(p10, p5), s8 = fmul(p11, p6), s26 = fmul(p8, p6), s9 = fmul(p8, p7), s10 = fmul(p10, p4),
          s11 = fmul(p10, p7), s12 = fmul(p11, p5), s13 = fmul(p9, p6), s29 = fmul(p9, p7), s25 = fmul(p11, p4);
    float s15 = fmul(p12, s24), s14 = fmul(s8, p12), s17 = fmul(p12, s11);
    float s0 = fmul(p9, p4);
    s15 = fmadd(p13, s26, s15);
    s15 = fmadd(p14, s0, s15);
    s14 = fmadd(p14, s9, s14);
    s17 = fmadd(p14, s25, s17);
    s14 = fmadd(p15, s10, s14);
    float s22 = fmadd(p15, s26, s17);
    s17 = fmul(p8, p5);
    const float sp8 = s17, spc = s0;                                    // stp s17, s0, [sp, #8]
    s15 = fmul(s15, p3);
    s14 = fmadd(s14, p1, s15);
    s15 = fmul(p13, s11);
    s15 = fmadd(p14, s12, s15);
    s15 = fmadd(p15, s13, s15);
    s14 = fmadd(s15, p0, s14);
    s15 = fmul(p12, s29);
    s15 = fmadd(p13, s25, s15);
    s15 = fmadd(p15, s17, s15);
    s14 = fmadd(s15, p2, s14);
    s15 = fmul(p12, s13);
    s15 = fmadd(p13, s10, s15);
    s15 = fmadd(p14, s17, s15);
    s15 = fmul(s15, p3);
    s22 = fmadd(s22, p1, s15);
    s15 = fmul(p13, s8);
    s15 = fmadd(p14, s29, s15);
    s15 = fmadd(p15, s24, s15);
    s22 = fmadd(s15, p0, s22);
    s15 = fmul(s12, p12);
    s15 = fmadd(p13, s9, s15);
    s15 = fmadd(p15, s0, s15);
    s22 = fmadd(s15, p2, s22);
    const float det = fsub(s22, s14);                                   // fsub s0, s22, s14; str s0, [sp, #4]
    // The inverse's registers (rows: x by i25 i24 i23 i22, y by i21 i20 i19 i18, z by i17 i16 i7 i6, w by i5 i4 i3
    // i1). det == 0 (B9): what B1 left in them (s19 not written by this function: U, 0 here)
    float i25 = s25, i24 = s24, i23 = p15, i22 = s22, i21 = p13, i20 = p12, i19 = 0.0f, i18 = p7, i17 = s17, i16 = p6,
          i7 = p5, i6 = p4, i5 = p1, i4 = p3, i3 = p0, i1 = p2;
    if (!(det == 0.0f)) {                                               // b.eq B9
        // B2
        float t14 = fmul(p14, p11);
        float t22 = fmul(p14, p8);
        float t29 = fsub(s12, s29);
        float t12 = fmul(p12, p7);
        float t24 = fsub(s13, s24);
        float t25 = fsub(s9, s25);
        float t26 = fsub(s10, s26);
        float t19 = fmul(t26, p3);
        float t15 = fnmsub(p15, p10, t14);
        t14 = fmul(p13, p11);
        t19 = fmadd(t25, p2, t19);
        float t0 = fnmsub(p15, p9, t14);
        t14 = fmul(p14, p9);
        t14 = fnmsub(p13, p10, t14);
        float t30 = fnmsub(p12, p10, t22);
        t22 = fmul(p12, p11);
        float t31 = fsub(s11, s8);
        float t8 = fmul(p15, p5);
        float t11 = fmul(p13, p6);
        t22 = fnmsub(p15, p8, t22);
        float t27 = fmul(p13, p8);
        t8 = fnmsub(p13, p7, t8);
        t11 = fnmsub(p14, p5, t11);
        float t9 = fmul(t14, p3);
        float t10 = fmul(t30, p7);
        float t13 = fmul(t30, p3);
        t27 = fnmsub(p12, p9, t27);
        float t28 = fmul(p14, p7);
        t9 = fmadd(t0, p2, t9);
        t10 = fmadd(t22, p6, t10);
        t13 = fmadd(t22, p2, t13);
        t28 = fnmsub(p15, p6, t28);
        float t23 = fnmsub(p15, p4, t12);
        t12 = fmul(p14, p4);
        t10 = fmsub(p4, t15, t10);
        t13 = fnmsub(t15, p0, t13);
        t12 = fnmsub(p12, p6, t12);
        float t20 = fmul(p12, p5);
        t20 = fnmsub(p13, p4, t20);
        float t21 = fmul(t14, p7);
        float t18 = fmul(t27, p7);
        t21 = fmadd(t0, p6, t21);
        t18 = fmadd(t22, p5, t18);
        float t16 = fmul(t27, p6);
        float t17 = fnmsub(t15, p5, t21);
        t21 = fmsub(p1, t15, t9);
        t15 = fmul(t11, p3);
        t15 = fmadd(t8, p2, t15);
        const float sp0 = t17;                                          // str s17, [sp]
        t17 = fmul(t12, p3);
        t15 = fmadd(t28, p1, t15);
        t17 = fmadd(t23, p2, t17);
        t9 = fmsub(p0, t28, t17);
        t28 = fmul(t24, p3);
        t17 = fnmsub(t0, p4, t18);
        float t6 = fmadd(t14, p4, t16);
        t18 = fmul(t23, p1);
        t28 = fmadd(t29, p2, t28);
        t18 = fmadd(t8, p0, t18);
        t28 = fmadd(t31, p1, t28);
        t31 = fmsub(p0, t31, t19);
        t19 = fmul(t27, p3);
        t19 = fmadd(t22, p1, t19);
        t0 = fmsub(p0, t0, t19);
        t19 = fmul(t25, p1);
        t19 = fmadd(t29, p0, t19);
        t29 = fmsub(p5, t30, t6);
        t6 = fmul(t27, p2);
        t6 = fmadd(t14, p0, t6);
        t27 = fnmsub(t30, p1, t6);
        t6 = fmul(t12, p1);
        float t5 = fmul(t26, p1);
        t6 = fmadd(t11, p0, t6);
        float t3 = fmadd(t24, p0, t5);
        float t7 = sp8;                                                 // ldp s7, s5, [sp, #8]
        t5 = spc;
        t26 = fmadd(t20, p2, t6);
        t5 = fsub(t7, t5);
        t7 = fnmsub(t20, p3, t18);
        float t4 = fnmsub(t5, p3, t19);
        float t1 = fmadd(t5, p2, t3);
        const float r = fdiv(1.0f, det);                                // fdiv s30, s3, s5
        i25 = fmul(r, sp0), i24 = fmul(r, t21), i23 = fmul(r, t15), i22 = fmul(r, t28);
        i21 = fmul(r, t10), i20 = fmul(r, t13), i19 = fmul(r, t9), i18 = fmul(r, t31);
        i17 = fmul(r, t17), i16 = fmul(r, t0), i7 = fmul(r, t7), i6 = fmul(r, t4);
        i5 = fmul(r, t29), i4 = fmul(r, t27), i3 = fnmul(t26, r), i1 = fnmul(t1, r);
    }
    // B3, B4: the corners through the inverse
    static const float kCornerXY[4][2] = {{-1.0f, -1.0f}, {-1.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, -1.0f}};
    float c[8][3];
    for (int k = 0; k < 8; k++) {
        const float x = kCornerXY[k & 3][0], y = kCornerXY[k & 3][1], z = k < 4 ? z0 : z1, w = 1.0f;
        float rx = fmul(x, i25), ry = fmul(x, i21), rz = fmul(x, i17), rw = fmul(x, i5);
        rw = fmadd(y, i4, rw);
        rx = fmadd(y, i24, rx);
        ry = fmadd(y, i20, ry);
        rz = fmadd(y, i16, rz);
        rw = fmadd(z, i3, rw);
        rx = fmadd(z, i23, rx);
        ry = fmadd(z, i19, ry);
        rz = fmadd(z, i7, rz);
        rw = fmadd(w, i1, rw);
        rx = fmadd(w, i22, rx);
        ry = fmadd(w, i18, ry);
        rz = fmadd(w, i6, rz);
        const float iw = fdiv(1.0f, rw);
        c[k][0] = fmul(iw, rx), c[k][1] = fmul(iw, ry), c[k][2] = fmul(iw, rz);
    }
    // B5..B7
    const float width = fsub(c[2][0], c[0][0]);
    const float cx = fdiv(fmul(fadd(c[2][0], c[0][0]), 0.5f), width);
    p.near_z = fneg(c[0][2]), p.far_z = fneg(c[4][2]);
    const float height = fsub(c[1][1], c[0][1]);
    const float cy = fmul(fadd(c[0][1], c[1][1]), 0.5f);
    p.aspect = fdiv(width, height);
    p.offset[0] = cx;
    p.offset[1] = fdiv(cy, height);
    float fovy = 0.0f;
    if (p14 < -0.5f) {                                                  // fcmp s2, #-0.5; b.pl (unordered: skipped)
        const float h = direct_projection_atan2f(fmul(height, 0.5f), fneg(c[0][2]));
        fovy = fadd(h, h);
    }
    p.fovy = fovy;
    p.dirty_f0 = 0;
}

}  // namespace hr::port::shadow
