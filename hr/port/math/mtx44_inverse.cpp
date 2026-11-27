// UNVERIFIED. math_mtx44_inverse 0x802a5b60 (whole); see the header. Registers as names, instruction by instruction.
#include "port/math/mtx44_inverse.h"

#include "port/math/a64_fused.h"

namespace hr::port::math {

bool mtx44_inverse(float out[16], const float m[16]) {
    using namespace a64;
    float s0, s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11, s12, s13, s14, s15, s16, s17, s18, s19, s20, s21, s22, s23,
        s24, s25, s26, s27, s28, s29, s30, s31;
    // B0
    s4 = m[4], s5 = m[5];                 // ldp s4, s5, [x1, #0x10]
    s22 = m[10], s25 = m[11];             // ldp s22, s25, [x1, #0x28]
    s6 = m[6], s17 = m[7];                // ldp s6, s17, [x1, #0x18]
    s27 = fmul(s22, s5);
    s19 = m[8], s20 = m[9];
    s24 = m[12], s21 = m[13];
    s30 = fmul(s20, s17);
    s26 = m[14], s23 = m[15];
    s28 = fmul(s19, s6);
    s16 = fmul(s20, s4);
    s29 = fmul(s25, s4);
    s0 = m[2], s2 = m[3];
    s18 = fmul(s19, s5);
    s31 = fmul(s25, s6);
    s8 = fmul(s19, s17);
    s9 = fmul(s22, s4);
    s10 = fmul(s22, s17);
    s1 = m[0], s3 = m[1];
    s11 = fmul(s25, s5);
    s12 = fmul(s20, s6);
    s14 = fmul(s24, s27);
    s13 = fmul(s24, s30);
    s7 = fmul(s24, s10);
    s14 = fmadd(s21, s28, s14);
    s13 = fmadd(s21, s29, s13);
    s7 = fmadd(s26, s29, s7);
    s14 = fmadd(s26, s16, s14);
    s13 = fmadd(s23, s18, s13);
    s7 = fmadd(s23, s28, s7);
    s14 = fmul(s14, s2);
    s13 = fmadd(s13, s0, s14);
    s14 = fmul(s31, s24);
    s14 = fmadd(s26, s8, s14);
    s14 = fmadd(s23, s9, s14);
    s13 = fmadd(s14, s3, s13);
    s14 = fmul(s21, s10);
    s14 = fmadd(s26, s11, s14);
    s14 = fmadd(s23, s12, s14);
    s13 = fmadd(s14, s1, s13);
    s14 = fmul(s24, s12);
    s14 = fmadd(s21, s9, s14);
    s14 = fmadd(s26, s18, s14);
    s14 = fmul(s14, s2);
    s7 = fmadd(s7, s3, s14);
    s14 = fmul(s21, s31);
    s14 = fmadd(s26, s30, s14);
    s14 = fmadd(s23, s27, s14);
    s7 = fmadd(s14, s1, s7);
    s14 = fmul(s11, s24);
    s14 = fmadd(s21, s8, s14);
    s14 = fmadd(s23, s16, s14);
    s7 = fmadd(s14, s0, s7);
    s13 = fsub(s7, s13);                  // the determinant
    if (s13 == 0.0f) return false;        // fcmp s13, #0.0; b.eq B2 (a NaN goes on)

    // B1
    const float det = s13;                // str s13, [sp, #0xc]
    s13 = fmul(s26, s20);
    s14 = fmul(s26, s19);
    s27 = fsub(s12, s27);
    s12 = fmul(s21, s25);
    s29 = fsub(s8, s29);
    s8 = fmul(s24, s25);
    s25 = fmul(s26, s25);
    s15 = fmul(s21, s19);
    s31 = fsub(s10, s31);
    s10 = fmul(s21, s6);
    s7 = fmul(s26, s4);
    s30 = fsub(s11, s30);
    s11 = fmul(s24, s17);
    s28 = fsub(s9, s28);
    s9 = fmul(s23, s5);
    s13 = fnmsub(s21, s22, s13);
    s14 = fnmsub(s24, s22, s14);
    s22 = fnmsub(s23, s22, s25);
    s25 = fnmsub(s23, s20, s12);
    s8 = fnmsub(s23, s19, s8);
    s15 = fnmsub(s24, s20, s15);
    s10 = fnmsub(s26, s5, s10);
    s7 = fnmsub(s24, s6, s7);
    s26 = fmul(s26, s17);
    s24 = fmul(s24, s5);
    s11 = fnmsub(s23, s4, s11);
    s23 = fnmsub(s23, s6, s26);
    s26 = fnmsub(s21, s17, s9);
    s21 = fnmsub(s21, s4, s24);
    s19 = fmul(s13, s17);
    s20 = fmul(s14, s17);
    s12 = fmul(s14, s2);
    s17 = fmul(s15, s17);
    s19 = fmadd(s25, s6, s19);
    s20 = fmadd(s8, s6, s20);
    s12 = fmadd(s8, s0, s12);
    s6 = fmul(s15, s6);
    s17 = fmadd(s8, s5, s17);
    s24 = fnmsub(s22, s5, s19);
    s19 = fmul(s13, s2);
    s20 = fmsub(s4, s22, s20);
    s17 = fnmsub(s25, s4, s17);
    s4 = fmadd(s13, s4, s6);
    s6 = fmul(s7, s3);
    s19 = fmadd(s25, s0, s19);
    s4 = fmsub(s5, s14, s4);
    s5 = fmul(s15, s0);
    s6 = fmadd(s10, s1, s6);
    s9 = fmsub(s3, s22, s19);
    s19 = fmul(s10, s2);
    s22 = fnmsub(s22, s1, s12);
    s12 = fmul(s7, s2);
    s5 = fmadd(s13, s1, s5);
    s13 = det;                            // ldr s13, [sp, #0xc]
    s6 = fmadd(s21, s0, s6);
    s19 = fmadd(s26, s0, s19);
    s12 = fmadd(s11, s0, s12);
    s5 = fnmsub(s14, s3, s5);
    s19 = fmadd(s23, s3, s19);
    const float sp8 = s19;                // str s19, [sp, #8]
    s23 = fmsub(s1, s23, s12);
    s12 = fmul(s27, s2);
    s19 = fmul(s28, s2);
    s12 = fmadd(s30, s0, s12);
    s12 = fmadd(s31, s3, s12);
    s19 = fmadd(s29, s0, s19);
    s29 = fmul(s29, s3);
    s19 = fmsub(s1, s31, s19);
    s31 = fmul(s15, s2);
    s29 = fmadd(s30, s1, s29);
    s31 = fmadd(s8, s3, s31);
    s25 = fmsub(s1, s25, s31);
    s31 = fmul(s11, s3);
    s3 = fmul(s28, s3);
    s26 = fmadd(s26, s1, s31);
    s1 = fmadd(s27, s1, s3);
    s3 = fsub(s18, s16);
    s0 = fmadd(s3, s0, s1);
    s7 = fnmsub(s21, s2, s26);
    s2 = fnmsub(s3, s2, s29);
    s1 = fdiv(1.0f, s13);
    s3 = fmul(s1, s24);
    s16 = fmul(s1, s9);
    s2 = fmul(s1, s2);
    s0 = fnmul(s0, s1);
    out[0] = s3, out[1] = s16;
    s16 = fmul(s1, s12);
    s3 = fmul(s1, sp8);
    out[2] = s3, out[3] = s16;
    out[4] = fmul(s1, s20), out[5] = fmul(s1, s22);
    out[6] = fmul(s1, s23), out[7] = fmul(s1, s19);
    out[8] = fmul(s1, s17), out[9] = fmul(s1, s25);
    out[10] = fmul(s1, s7), out[11] = s2;
    out[12] = fmul(s1, s4), out[13] = fmul(s1, s5);
    out[14] = fnmul(s6, s1), out[15] = s0;
    return true;
}

}  // namespace hr::port::math
