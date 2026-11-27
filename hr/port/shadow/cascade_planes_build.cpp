// UNVERIFIED cascade_planes_build 0x80731c40 (816 instructions, 0x80731c40..0x807328fc, whole); see the header
#include "port/shadow/cascade_planes_build.h"

#include <bit>
#include <cmath>

namespace hr::port::shadow {

namespace {

/// A unit vector and the length it was divided by (B11..B14 and its five copies)
struct Unit {
    float x, y, z, len;
};

/// (x, y, z) / |.| with the engine's guards: the length's square as fma(z, z, fma(x, x, y·y)); at or below
/// kPlaneEpsilon all zero (length 0; NaN passes on, b.ls); an infinite length rescales by kPlaneRescaleDown first and
/// reports sqrt(rescaled)·kPlaneRescaleUp
Unit plane_unit(float x, float y, float z) {
    const float len = std::sqrt(std::fma(z, z, std::fma(x, x, y * y)));
    if (len <= kPlaneEpsilon) return {0.0f, 0.0f, 0.0f, 0.0f};                  // b.ls; movi
    if (len == std::bit_cast<float>(0x7f800000u)) {                           // fmov s23, w15; b.eq
        x *= kPlaneRescaleDown; y *= kPlaneRescaleDown; z *= kPlaneRescaleDown;
        const float l = std::sqrt(std::fma(z, z, std::fma(x, x, y * y)));
        const float r = 1.0f / l;
        return {x * r, y * r, z * r, l * kPlaneRescaleUp};
    }
    const float r = 1.0f / len;
    return {x * r, y * r, z * r, len};
}

/// fma(nz, pz, fma(nx, px, ny·py)): every dot product of the function has this order
float plane_dot(float nx, float ny, float nz, float px, float py, float pz) {
    return std::fma(nz, pz, std::fma(nx, px, ny * py));
}

/// Plane i, or plane 0 at or past kMaxCascadePlanes (cmp #0x18; csel lo)
float* plane_slot(cull::ShadowCascadePlanes& out, uint64_t i) {
    return out.planes[i < uint64_t(kMaxCascadePlanes) ? i : 0];
}

}  // namespace

void cascade_planes_build(cull::ShadowCascadePlanes& out, const float view[12], const float proj[16],
                          const float* light, uint32_t extrude, float z0, float z1) {
    // The registers of 0x80731c54..0x80732184, transcribed instruction by instruction: the inverse of proj (4x4,
    // cofactors; a zero determinant leaves the cofactor sums in the registers, as the engine does), the inverse of the
    // 3x4 view, and the eight NDC corners through both. stk is the frame (sp + 4·i).
    float s0 = z0, s1 = z1, s2 = 0, s3 = 0, s4 = 0, s5 = 0, s6 = 0, s7 = 0, s8 = 0, s9 = 0, s10 = 0,
          s11 = 0, s12 = 0, s13 = 0, s14 = 0, s15 = 0, s16 = 0, s17 = 0, s18 = 0, s19 = 0, s20 = 0, s21 = 0, s22 = 0,
          s23 = 0, s24 = 0, s25 = 0, s26 = 0, s27 = 0, s28 = 0, s29 = 0, s30 = 0, s31 = 0;
    float stk[0xb0 / 4] = {};

    // -- B0: the determinant of proj
    s7 = proj[6]; s17 = proj[7];                                           // 80731c54
    s20 = proj[8]; s25 = proj[9];                                          // 80731c58
    s4 = proj[4]; s16 = proj[5];                                           // 80731c5c
    s30 = s7 * s20;                                                        // 80731c60
    s21 = proj[10]; s28 = proj[11];                                        // 80731c64
    s26 = proj[14]; s27 = proj[15];                                        // 80731c68
    s11 = s7 * s28;                                                        // 80731c6c
    s22 = proj[12]; s23 = proj[13];                                        // 80731c70
    s29 = s4 * s28;                                                        // 80731c74
    s24 = s17 * s21;                                                       // 80731c78
    s31 = s16 * s21;                                                       // 80731c7c
    s3 = proj[0]; s2 = proj[1];                                            // 80731c80
    s12 = s17 * s25;                                                       // 80731c84
    s9 = s4 * s25;                                                         // 80731c88
    s10 = s17 * s20;                                                       // 80731c8c
    s5 = proj[2]; s6 = proj[3];                                            // 80731c90
    s13 = s16 * s20;                                                       // 80731c94
    s15 = s7 * s25;                                                        // 80731c98
    stk[15] = s1; stk[16] = s0;                                            // 80731c9c
    s19 = s30 * s27;                                                       // 80731ca0
    s18 = s11 * s23;                                                       // 80731ca4
    s14 = s13 * s26;                                                       // 80731ca8
    s19 = std::fma(s29, s26, s19);                                         // 80731cac
    s18 = std::fma(s31, s27, s18);                                         // 80731cb0
    s19 = std::fma(s24, s22, s19);                                         // 80731cb4
    s18 = std::fma(s12, s26, s18);                                         // 80731cb8
    s19 = s2 * s19;                                                        // 80731cbc
    s18 = std::fma(s3, s18, s19);                                          // 80731cc0
    s19 = s16 * s28;                                                       // 80731cc4
    s8 = s19 * s22;                                                        // 80731cc8
    s8 = std::fma(s9, s27, s8);                                            // 80731ccc
    s8 = std::fma(s10, s23, s8);                                           // 80731cd0
    s18 = std::fma(s5, s8, s18);                                           // 80731cd4
    s8 = s4 * s21;                                                         // 80731cd8
    s14 = std::fma(s8, s23, s14);                                          // 80731cdc
    s14 = std::fma(s15, s22, s14);                                         // 80731ce0
    s18 = std::fma(s6, s14, s18);                                          // 80731ce4
    s14 = s15 * s27;                                                       // 80731ce8
    s19 = std::fma(s19, s26, s14);                                         // 80731cec
    s19 = std::fma(s24, s23, s19);                                         // 80731cf0
    s18 = std::fma(-s3, s19, s18);                                         // 80731cf4
    s19 = s11 * s22;                                                       // 80731cf8
    s19 = std::fma(s8, s27, s19);                                          // 80731cfc
    s19 = std::fma(s10, s26, s19);                                         // 80731d00
    s18 = std::fma(-s2, s19, s18);                                         // 80731d04
    s19 = s13 * s27;                                                       // 80731d08
    s19 = std::fma(s29, s23, s19);                                         // 80731d0c
    s19 = std::fma(s12, s22, s19);                                         // 80731d10
    s18 = std::fma(-s5, s19, s18);                                         // 80731d14
    s19 = s31 * s22;                                                       // 80731d18
    s19 = std::fma(s9, s26, s19);                                          // 80731d1c
    s19 = std::fma(s30, s23, s19);                                         // 80731d20
    s0 = std::fma(-s6, s19, s18);                                          // 80731d24
    stk[19] = s0;                                                          // 80731d2c
    if (!(s0 == 0.0f)) {                                                    // fcmp s0, #0.0; b.eq B7
        // -- B1: the inverse's cofactors / det
        s13 = -(s22 * s28);                                                    // 80731d34
        s19 = -(s26 * s28);                                                    // 80731d38
        s8 = -(s23 * s28);                                                     // 80731d3c
        s14 = -(s26 * s17);                                                    // 80731d40
        s12 = std::fma(s16, s28, -s12);                                        // 80731d44
        s28 = -(s27 * s16);                                                    // 80731d48
        s10 = -(s26 * s20);                                                    // 80731d4c
        s11 = std::fma(s17, s21, -s11);                                        // 80731d50
        s24 = -s3;                                                             // 80731d54
        s15 = -s6;                                                             // 80731d58
        s0 = std::fma(s20, s27, s13);                                          // 80731d5c
        s13 = -(s23 * s20);                                                    // 80731d60
        s18 = std::fma(s25, s27, s8);                                          // 80731d64
        s8 = -(s26 * s25);                                                     // 80731d68
        s1 = std::fma(s7, s27, s14);                                           // 80731d6c
        s14 = std::fma(s17, s23, s28);                                         // 80731d70
        s28 = std::fma(s7, s25, -s31);                                         // 80731d74
        s19 = std::fma(s21, s27, s19);                                         // 80731d78
        s10 = std::fma(s21, s22, s10);                                         // 80731d7c
        s13 = std::fma(s25, s22, s13);                                         // 80731d80
        s25 = -(s22 * s17);                                                    // 80731d84
        s8 = std::fma(s21, s23, s8);                                           // 80731d88
        s21 = std::fma(s4, s21, -s30);                                         // 80731d8c
        s25 = std::fma(s4, s27, s25);                                          // 80731d90
        s27 = -(s23 * s7);                                                     // 80731d94
        s31 = std::fma(s16, s26, s27);                                         // 80731d98
        s26 = -(s26 * s4);                                                     // 80731d9c
        s27 = std::fma(s17, s20, -s29);                                        // 80731da0
        s26 = std::fma(s7, s22, s26);                                          // 80731da4
        s22 = -(s22 * s16);                                                    // 80731da8
        s30 = -(s0 * s5);                                                      // 80731dac
        s29 = s5 * s14;                                                        // 80731db0
        s22 = std::fma(s4, s23, s22);                                          // 80731db4
        s23 = std::fma(s16, s20, -s9);                                         // 80731db8
        s20 = -(s18 * s7);                                                     // 80731dbc
        s30 = std::fma(s3, s19, s30);                                          // 80731dc0
        s20 = std::fma(s16, s19, s20);                                         // 80731dc4
        s29 = std::fma(s2, s1, s29);                                           // 80731dc8
        s9 = s6 * s26;                                                         // 80731dcc
        s20 = std::fma(-s17, s8, s20);                                         // 80731dd0
        stk[18] = s20;                                                         // 80731dd4
        s9 = std::fma(s5, s25, s9);                                            // 80731dd8
        s20 = std::fma(s15, s10, s30);                                         // 80731ddc
        s15 = s6 * s13;                                                        // 80731de0
        s30 = std::fma(s24, s1, s9);                                           // 80731de4
        s9 = -(s0 * s16);                                                      // 80731de8
        s16 = -(s10 * s16);                                                    // 80731dec
        s9 = std::fma(s4, s18, s9);                                            // 80731df0
        s16 = std::fma(s4, s8, s16);                                           // 80731df4
        s9 = std::fma(-s17, s13, s9);                                          // 80731df8
        s17 = s17 * s10;                                                       // 80731dfc
        s17 = std::fma(s7, s0, s17);                                           // 80731e00
        s0 = std::fma(s2, s0, s15);                                            // 80731e04
        s15 = s6 * s8;                                                         // 80731e08
        s1 = std::fma(s24, s18, s0);                                           // 80731e0c
        s0 = std::fma(s7, s13, s16);                                           // 80731e10
        s7 = -(s13 * s5);                                                      // 80731e14
        s16 = s5 * s12;                                                        // 80731e18
        s4 = std::fma(-s4, s19, s17);                                          // 80731e1c
        s17 = stk[19];                                                         // 80731e20
        s7 = std::fma(s2, s10, s7);                                            // 80731e24
        s15 = std::fma(s5, s18, s15);                                          // 80731e28
        s18 = std::fma(s6, s31, s29);                                          // 80731e2c
        s29 = -(s12 * s3);                                                     // 80731e30
        s8 = std::fma(s24, s8, s7);                                            // 80731e34
        s7 = s6 * s21;                                                         // 80731e38
        s16 = std::fma(s2, s11, s16);                                          // 80731e3c
        s2 = -s2;                                                              // 80731e40
        s16 = std::fma(s6, s28, s16);                                          // 80731e44
        s7 = std::fma(s5, s27, s7);                                            // 80731e48
        s5 = -s5;                                                              // 80731e4c
        s7 = std::fma(s24, s11, s7);                                           // 80731e50
        s24 = -(s14 * s3);                                                     // 80731e54
        s24 = std::fma(s6, s22, s24);                                          // 80731e58
        s6 = std::fma(s6, s23, s29);                                           // 80731e5c
        s29 = -(s31 * s3);                                                     // 80731e60
        s3 = -(s28 * s3);                                                      // 80731e64
        s22 = std::fma(s5, s22, s29);                                          // 80731e68
        s3 = std::fma(s5, s23, s3);                                            // 80731e6c
        s5 = std::fma(s2, s19, s15);                                           // 80731e70
        s28 = std::fma(s2, s25, s24);                                          // 80731e74
        s6 = std::fma(s2, s27, s6);                                            // 80731e78
        s26 = std::fma(s2, s26, s22);                                          // 80731e7c
        s2 = std::fma(s2, s21, s3);                                            // 80731e80
        s3 = 1.0f;                                                             // 80731e84
        s27 = s3 / s17;                                                        // 80731e88
        s3 = stk[18];                                                          // 80731e8c
        s24 = s3 * s27;                                                        // 80731e90
        s23 = s5 * s27;                                                        // 80731e94
        s22 = s18 * s27;                                                       // 80731e98
        s21 = s16 * s27;                                                       // 80731e9c
        s19 = s4 * s27;                                                        // 80731ea0
        s25 = s20 * s27;                                                       // 80731ea4
        s20 = s30 * s27;                                                       // 80731ea8
        s18 = s7 * s27;                                                        // 80731eac
        s17 = s9 * s27;                                                        // 80731eb0
        s16 = s1 * s27;                                                        // 80731eb4
        s7 = s28 * s27;                                                        // 80731eb8
        s6 = s6 * s27;                                                         // 80731ebc
        s5 = s0 * s27;                                                         // 80731ec0
        s4 = s8 * s27;                                                         // 80731ec4
        s3 = s26 * s27;                                                        // 80731ec8
        s2 = s2 * s27;                                                         // 80731ecc
    }
    // -- B2: view's 3x3 determinant
    s9 = view[9]; s30 = view[10];                                          // 80731ed0
    s10 = view[5]; s31 = view[6];                                          // 80731ed4
    s12 = view[4];                                                         // 80731ed8
    s0 = -(s31 * s9);                                                      // 80731edc
    s11 = view[8];                                                         // 80731ee0
    s13 = view[0]; s14 = view[1];                                          // 80731ee4
    s8 = view[2];                                                          // 80731ee8
    s1 = -(s10 * s11);                                                     // 80731eec
    stk[19] = s18;                                                         // 80731ef0
    stk[11] = s22; stk[12] = s21;                                          // 80731ef4
    stk[9] = s24; stk[10] = s23;                                           // 80731ef8
    s22 = s16;                                                             // 80731efc
    s18 = s7;                                                              // 80731f00
    s23 = s6;                                                              // 80731f04
    stk[13] = s19; stk[14] = s17;                                          // 80731f08
    stk[7] = s25; stk[8] = s20;                                            // 80731f0c
    s26 = std::fma(s10, s30, s0);                                          // 80731f10
    s0 = -(s30 * s12);                                                     // 80731f14
    s15 = std::fma(s12, s9, s1);                                           // 80731f18
    s0 = std::fma(s31, s11, s0);                                           // 80731f1c
    s0 = s14 * s0;                                                         // 80731f20
    s0 = std::fma(s13, s26, s0);                                           // 80731f24
    s27 = std::fma(s8, s15, s0);                                           // 80731f28
    if (!(s27 == 0.0f)) {                                                   // fcmp s27, #0.0; b.eq B8
        // -- B3: view's inverse
        s1 = 1.0f;                                                             // 80731f34
        s0 = -s31;                                                             // 80731f38
        s1 = s1 / s27;                                                         // 80731f3c
        s0 = s11 * s0;                                                         // 80731f40
        s27 = -(s8 * s9);                                                      // 80731f44
        s28 = -(s8 * s10);                                                     // 80731f48
        s28 = std::fma(s14, s31, s28);                                         // 80731f4c
        s27 = std::fma(s14, s30, s27);                                         // 80731f50
        s0 = std::fma(s12, s30, s0);                                           // 80731f54
        s21 = -(s0 * s1);                                                      // 80731f58
        s0 = -(s8 * s11);                                                      // 80731f5c
        s17 = s26 * s1;                                                        // 80731f60
        s19 = -(s27 * s1);                                                     // 80731f64
        s20 = s28 * s1;                                                        // 80731f68
        s24 = s15 * s1;                                                        // 80731f6c
        s0 = std::fma(s13, s30, s0);                                           // 80731f70
        s15 = s17;                                                             // 80731f74
        s29 = s19;                                                             // 80731f78
        s7 = s0 * s1;                                                          // 80731f7c
        s0 = -(s8 * s12);                                                      // 80731f80
        s0 = std::fma(s13, s31, s0);                                           // 80731f84
        s31 = s7;                                                              // 80731f88
        s8 = -(s0 * s1);                                                       // 80731f8c
        s0 = -(s14 * s11);                                                     // 80731f90
        s0 = std::fma(s13, s9, s0);                                            // 80731f94
        s9 = -(s0 * s1);                                                       // 80731f98
        s0 = -(s14 * s12);                                                     // 80731f9c
        s14 = view[11];                                                        // 80731fa0
        s12 = s20;                                                             // 80731fa4
        s0 = std::fma(s13, s10, s0);                                           // 80731fa8
        s13 = s21;                                                             // 80731fac
        s10 = s0 * s1;                                                         // 80731fb0
        s1 = view[7];                                                          // 80731fb4
        s0 = view[3];                                                          // 80731fb8
        s11 = -(s1 * s19);                                                     // 80731fbc
        s11 = std::fma(-s17, s0, s11);                                         // 80731fc0
        s30 = std::fma(-s20, s14, s11);                                        // 80731fc4
        s11 = -(s1 * s7);                                                      // 80731fc8
        s1 = -(s1 * s9);                                                       // 80731fcc
        s11 = std::fma(-s21, s0, s11);                                         // 80731fd0
        s0 = std::fma(-s24, s0, s1);                                           // 80731fd4
        s17 = std::fma(-s8, s14, s11);                                         // 80731fd8
        s21 = std::fma(-s10, s14, s0);                                         // 80731fdc
        s11 = s24;                                                             // 80731fe0
    }
    // -- B4: the corners (sp+0x50 + 0xc·k: x, y, z)
    stk[20] = -1.0f; stk[21] = -1.0f;                                         // str x9 [sp, #0x50]
    stk[23] = 1.0f; stk[24] = -1.0f;                                          // stur x9 [sp, #0x5c]
    stk[26] = 1.0f; stk[27] = -1.0f;                                          // str x9 [sp, #0x68]
    stk[29] = -1.0f; stk[30] = -1.0f;                                         // stur x9 [sp, #0x74]
    stk[32] = -1.0f; stk[33] = 1.0f;                                          // str x9 [sp, #0x80]
    stk[35] = 1.0f; stk[36] = 1.0f;                                           // stur x9 [sp, #0x8c]
    stk[38] = 1.0f; stk[39] = 1.0f;                                           // str x9 [sp, #0x98]
    stk[41] = -1.0f; stk[42] = 1.0f;                                          // stur x9 [sp, #0xa4]
    stk[17] = s18; stk[18] = s23;                                          // 80731fe8
    s1 = stk[15]; s0 = stk[16];                                            // 80731fec
    s19 = s22;                                                             // 80731ff0
    s22 = stk[13]; s20 = stk[14];                                          // 80731ff4
    s24 = stk[11]; s23 = stk[12];                                          // 80732000
    s26 = stk[9]; s25 = stk[10];                                           // 80732010
    s28 = stk[7]; s27 = stk[8];                                            // 80732014
    stk[22] = s1;                                                          // 80732034
    stk[25] = s1;                                                          // 80732038
    stk[28] = s0;                                                          // 8073203c
    stk[31] = s0;                                                          // 80732040
    stk[34] = s1;                                                          // 80732044
    stk[37] = s1;                                                          // 8073204c
    stk[40] = s0;                                                          // 80732050
    stk[43] = s0;                                                          // 80732054
    // -- B5: each corner c through proj's inverse (the w divide per term) and view's inverse
    for (int c = 20; c != 20 + 24; c += 3) {                                 // x8 += 0xc; cmp #0x60
        s18 = s21;                                                             // 80732068
        s21 = s17;                                                             // 8073206c
        s0 = stk[c + 0]; s1 = stk[c + 1];                                      // 80732074
        s14 = stk[c + 2];                                                      // 80732078
        s17 = s10;                                                             // 8073207c
        s10 = s9;                                                              // 80732080
        s9 = s8;                                                               // 80732084
        s8 = s11;                                                              // 80732088
        s11 = s15;                                                             // 8073208c
        s6 = s3;                                                               // 80732090
        s16 = s5;                                                              // 80732094
        s7 = s4;                                                               // 80732098
        s15 = s4 * s1;                                                         // 8073209c
        s15 = std::fma(s5, s0, s15);                                           // 807320a0
        s5 = s2;                                                               // 807320a4
        s15 = std::fma(s3, s14, s15);                                          // 807320a8
        s15 = s2 + s15;                                                        // 807320ac
        s3 = s25 / s15;                                                        // 807320b0
        s2 = s26 / s15;                                                        // 807320b4
        s4 = s22 / s15;                                                        // 807320b8
        s3 = s1 * s3;                                                          // 807320bc
        s2 = std::fma(s2, s0, s3);                                             // 807320c0
        s3 = s28 / s15;                                                        // 807320c4
        s3 = s1 * s3;                                                          // 807320c8
        s3 = std::fma(s4, s0, s3);                                             // 807320cc
        s4 = s19 / s15;                                                        // 807320d0
        s1 = s1 * s4;                                                          // 807320d4
        s4 = s20 / s15;                                                        // 807320d8
        s0 = std::fma(s4, s0, s1);                                             // 807320dc
        s1 = s24 / s15;                                                        // 807320e0
        s1 = std::fma(s1, s14, s2);                                            // 807320e4
        s2 = s27 / s15;                                                        // 807320e8
        s2 = std::fma(s2, s14, s3);                                            // 807320ec
        s3 = stk[17];                                                          // 807320f0
        s3 = s3 / s15;                                                         // 807320f4
        s0 = std::fma(s3, s14, s0);                                            // 807320f8
        s3 = s23 / s15;                                                        // 807320fc
        s1 = s3 + s1;                                                          // 80732100
        s3 = stk[19];                                                          // 80732104
        s3 = s3 / s15;                                                         // 80732108
        s2 = s3 + s2;                                                          // 8073210c
        s3 = stk[18];                                                          // 80732110
        s4 = s31 * s2;                                                         // 80732114
        s3 = s3 / s15;                                                         // 80732118
        s15 = s11;                                                             // 8073211c
        s11 = s8;                                                              // 80732120
        s8 = s9;                                                               // 80732124
        s9 = s10;                                                              // 80732128
        s4 = std::fma(s13, s1, s4);                                            // 8073212c
        s10 = s17;                                                             // 80732130
        s17 = s21;                                                             // 80732134
        s21 = s18;                                                             // 80732138
        s0 = s3 + s0;                                                          // 8073213c
        s3 = s29 * s2;                                                         // 80732140
        s2 = s9 * s2;                                                          // 80732144
        s4 = std::fma(s8, s0, s4);                                             // 80732148
        s3 = std::fma(s15, s1, s3);                                            // 8073214c
        s1 = std::fma(s11, s1, s2);                                            // 80732150
        s2 = s5;                                                               // 80732154
        s5 = s16;                                                              // 80732158
        s3 = std::fma(s12, s0, s3);                                            // 8073215c
        s0 = std::fma(s10, s0, s1);                                            // 80732160
        s4 = s17 + s4;                                                         // 80732164
        s3 = s30 + s3;                                                         // 80732168
        s0 = s18 + s0;                                                         // 8073216c
        stk[c + 0] = s3; stk[c + 1] = s4;                                      // 80732170
        s3 = s6;                                                               // 80732174
        s4 = s7;                                                               // 80732178
        stk[c + 2] = s0;                                                       // 8073217c
    }
    // -- B6: the corners (as stored) and their centre (corner 0 and corner 6 halved)
    const float* corner = &stk[20];                                           // add x13, sp, #0x50; 0xc each
    const float cx = (corner[0] + corner[18]) * 0.5f;                         // fadd s5, s0, s2; fmul s16
    const float cy = (corner[1] + corner[19]) * 0.5f;                         // fadd s7, s1, s3; fmul s17
    const float cz = (corner[2] + corner[20]) * 0.5f;                         // fadd s18, s4, s6; fmul s18
    const bool extruded = light != nullptr && (extrude & 1);                  // cset ne; and w10, w10, w4

    for (int face = 0; face != kPlaneFaces; face++) {                         // x8; cmp #6
        const PlaneFace& t = kPlaneFaceCorners[face];                         // g_83f498ac + 0x10·face
        const float* p1 = corner + 3 * int64_t(t.a);                          // ldrsw; smaddl x1, w1, w12, x13
        const float* p2 = corner + 3 * int64_t(t.c);
        const float* p3 = corner + 3 * int64_t(t.b);
        const Unit u = plane_unit(p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2]);   // B11..B14
        const Unit v = plane_unit(p3[0] - p1[0], p3[1] - p1[1], p3[2] - p1[2]);   // B15..B17, B71
        // B18: n = u x v
        const Unit n = plane_unit(std::fma(u.y, v.z, -(v.y * u.z)), std::fma(u.z, v.x, -(v.z * u.x)),
                                  std::fma(u.x, v.y, -(v.x * u.y)));
        if (!(n.len > 0.0f)) continue;                                        // B21: fcmp; b.le B10
        if (!(std::fabs(plane_dot(n.x, n.y, n.z, n.x, n.y, n.z) + -1.0f) <= kPlaneUnitTolerance)) continue;   // B22

        // B23..B25: the face's plane at the slot past the last (entry 0 at or past 24), facing away from the centre
        float* slot = plane_slot(out, uint32_t(out.plane_count));
        float nx = n.x, ny = n.y, nz = n.z;
        float d = plane_dot(nx, ny, nz, p1[0], p1[1], p1[2]);
        const float dc = plane_dot(nx, ny, nz, cx, cy, cz);
        slot[0] = nx; slot[1] = ny; slot[2] = nz; slot[3] = d;
        if (dc > d) {                                                         // fcmp s27, s26; b.gt B70
            nx = -nx; ny = -ny; nz = -nz; d = -d;
            slot[0] = nx; slot[1] = ny; slot[2] = nz; slot[3] = d;
        }

        // B26..B34: kept when there is no light or n . L > -0.001 (b.le: a NaN drops it); merged into an
        // equal-normal plane
        if (light == nullptr || plane_dot(nx, ny, nz, light[0], light[1], light[2]) > kPlaneLightFacing) {
            bool merged = false;
            const uint32_t count = uint32_t(out.plane_count);
            if (int32_t(count) >= 1)                                          // cmp w2, #1; b.lt
                for (uint64_t k = 0; k != count; k++) {
                    float* p = plane_slot(out, k);
                    if (std::fabs(plane_dot(nx, ny, nz, p[0], p[1], p[2]) + -1.0f) <= kPlaneUnitTolerance) {
                        p[3] = d > p[3] ? d : p[3];                           // B63: fcsel gt
                        merged = true;
                        break;
                    }
                }
            if (merged) {
                if (!extruded) continue;                                      // cbz w10, B10
            } else {
                float* dst = plane_slot(out, count);                          // B32..B34: the 16 bytes copied
                const float copy[4] = {slot[0], slot[1], slot[2], slot[3]};
                out.plane_count = int32_t(count + 1);
                dst[0] = copy[0]; dst[1] = copy[1]; dst[2] = copy[2]; dst[3] = copy[3];
                if (!extruded) continue;                                      // B35
            }
        } else if (!extruded) {
            continue;
        }

        // B36..B57: the edge plane through the face's edge parallel to L, from the slot's normal (re-read)
        const float sx = slot[0], sy = slot[1], sz = slot[2];                 // ldp s29, s23, [x1, #4]; ldr s30, [x1]
        const float lx = light[0], ly = light[1], lz = light[2];
        const Unit a = plane_unit(std::fma(ly, sz, -(sy * lz)), std::fma(lz, sx, -(sz * lx)),
                                  std::fma(lx, sy, -(sx * ly)));
        const Unit m = plane_unit(std::fma(a.y, lz, -(ly * a.z)), std::fma(a.z, lx, -(lz * a.x)),
                                  std::fma(a.x, ly, -(lx * a.y)));
        if (!(m.len > 0.0f)) continue;                                        // B43
        if (!(std::fabs(plane_dot(m.x, m.y, m.z, m.x, m.y, m.z) + -1.0f) <= kPlaneUnitTolerance)) continue;   // B44
        float* slot2 = plane_slot(out, uint32_t(out.plane_count));            // B45
        // B47..B49, B65: d = the largest of the face's four corners along m
        const float d1 = plane_dot(m.x, m.y, m.z, p1[0], p1[1], p1[2]);
        const float d3 = plane_dot(m.x, m.y, m.z, p3[0], p3[1], p3[2]);
        float e = d3 > d1 ? d3 : d1;                                          // fcsel s5, s7, s5, gt
        slot2[0] = m.x; slot2[1] = m.y; slot2[2] = m.z; slot2[3] = e;
        const float d2 = plane_dot(m.x, m.y, m.z, p2[0], p2[1], p2[2]);
        if (d2 > e) {                                                         // b.le B49
            e = d2;
            slot2[0] = m.x; slot2[1] = m.y; slot2[2] = m.z; slot2[3] = e;
        }
        const float* p4 = corner + 3 * int64_t(t.d);                          // ldrsw x18, [x18, #0xc]
        const float d4 = plane_dot(m.x, m.y, m.z, p4[0], p4[1], p4[2]);
        if (d4 > e) {                                                         // b.gt B65
            e = d4;
            slot2[0] = m.x; slot2[1] = m.y; slot2[2] = m.z; slot2[3] = e;
        }
        // B50..B57: dropped when any of the eight corners lies beyond it
        bool beyond = false;
        for (int k = 0; k != 8 && !beyond; k++)
            beyond = plane_dot(m.x, m.y, m.z, corner[3 * k], corner[3 * k + 1], corner[3 * k + 2]) > e;
        if (beyond) continue;
        // B58..B62, B67, B9: merged into an equal-normal plane, else appended
        const uint32_t count = uint32_t(out.plane_count);
        bool merged = false;
        if (int32_t(count) >= 1)
            for (uint64_t k = 0; k != count; k++) {
                float* p = plane_slot(out, k);
                if (std::fabs(plane_dot(m.x, m.y, m.z, p[0], p[1], p[2]) + -1.0f) <= kPlaneUnitTolerance) {
                    p[3] = e > p[3] ? e : p[3];                               // B67: fcsel s5, s5, s7, gt
                    merged = true;
                    break;
                }
            }
        if (merged) continue;
        float* dst = plane_slot(out, count);
        const float copy[4] = {slot2[0], slot2[1], slot2[2], slot2[3]};       // ldp x4, x1, [x1]
        out.plane_count = int32_t(count + 1);
        dst[0] = copy[0]; dst[1] = copy[1]; dst[2] = copy[2]; dst[3] = copy[3];
    }
}

}  // namespace hr::port::shadow
