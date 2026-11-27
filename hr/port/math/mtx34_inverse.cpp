// UNVERIFIED. mtx34_inverse 0x8035d5a0 (whole); see the header. Registers as names, instruction by instruction.
#include "port/math/mtx34_inverse.h"

#include "port/math/a64_fused.h"

namespace hr::port::math {

bool mtx34_inverse(float out[12], const float m[12]) {
    using namespace a64;
    // B0
    float s1 = m[9], s3 = m[10];                                        // ldp s1, s3, [x1, #0x24]
    float s2 = m[5], s4 = m[6];                                         // ldp s2, s4, [x1, #0x14]
    float s6 = m[4];
    float s0 = fmul(s4, s1);
    float s5 = m[8];
    float s7 = m[0], s16 = m[1];
    float s17 = fmul(s6, s3);
    float s18 = fmul(s5, s2);
    float s20 = fnmsub(s3, s2, s0);
    float s19 = fnmsub(s5, s4, s17);
    s17 = m[2];
    s18 = fnmsub(s6, s1, s18);
    s0 = fmul(s20, s7);
    s0 = fmadd(s19, s16, s0);
    s0 = fmadd(s18, s17, s0);
    if (s0 == 0.0f) return false;                                       // fcmp s0, #0.0; b.eq B2
    // B1
    float s22 = fmul(s16, s3);
    const float s21 = fdiv(1.0f, s0);
    float s23 = fmul(s17, s2);
    const float s24 = fmul(s17, s5);
    s22 = fnmsub(s17, s1, s22);
    s1 = fmul(s1, s7);
    s23 = fnmsub(s16, s4, s23);
    s4 = fmul(s4, s7);
    s3 = fnmsub(s3, s7, s24);
    s1 = fnmsub(s5, s16, s1);
    s5 = fmul(s6, s16);
    s4 = fnmsub(s17, s6, s4);
    s16 = m[11];
    s2 = fnmsub(s2, s7, s5);
    s5 = m[3];
    s7 = m[7];
    s20 = fmul(s21, s20);
    s19 = fmul(s21, s19);
    s17 = fmul(s21, s18);
    s22 = fmul(s21, s22);
    s3 = fmul(s21, s3);
    s1 = fmul(s21, s1);
    s23 = fmul(s21, s23);
    s4 = fmul(s21, s4);
    s2 = fmul(s21, s2);
    out[8] = s17, out[9] = s1;                                          // stp s17, s1, [x0, #0x20]
    out[0] = s20, out[1] = s22;
    out[4] = s19, out[5] = s3;
    s6 = fmul(s5, s20);
    s18 = fmul(s5, s19);
    s5 = fmul(s5, s17);
    s6 = fmadd(s7, s22, s6);
    s18 = fmadd(s7, s3, s18);
    s5 = fmadd(s7, s1, s5);
    s6 = fnmadd(s16, s23, s6);
    s18 = fnmadd(s16, s4, s18);
    s1 = fnmadd(s16, s2, s5);
    out[2] = s23, out[3] = s6;
    out[6] = s4, out[7] = s18;
    out[10] = s2, out[11] = s1;
    return true;                                                        // B2: cset ne (a NaN det: true)
}

}  // namespace hr::port::math
