// The material parameter converters, 0x814ebae0..0x814ec77c in address order; the overview is in
// block/param_convert.h. Every float op is the listing's, in its order; std::fma exactly at fmadd / fmsub / fnmadd /
// fmla / fmls (operand order and lanes as cited).
#include "port/block/param_convert.h"

#include <cmath>
#include <cstring>

#include "port/block/sincos_table.h"
#include "port/block/types.h"

namespace hr::port::block {

namespace {

float ld_f(const uint8_t* p, uint32_t off) {
    float v;
    std::memcpy(&v, p + off, 4);
    return v;
}

uint32_t ld_w(const uint8_t* p, uint32_t off) {
    uint32_t v;
    std::memcpy(&v, p + off, 4);
    return v;
}

float bits_f(uint32_t u) {
    float v;
    std::memcpy(&v, &u, 4);
    return v;
}

/// frintn s: to nearest, ties to even (the default rounding mode)
float frintn(float v) { return std::nearbyint(v); }

/// fcmgt (lane): a > b, false for NaN
bool gt(float a, float b) { return a > b; }

// The value offsets (block/param_convert.h, "The value layouts")
constexpr uint32_t kSrt2dScaleX = 0x0, kSrt2dScaleY = 0x4, kSrt2dRotate = 0x8, kSrt2dTranslateX = 0xc,
                   kSrt2dTranslateY = 0x10;
constexpr uint32_t kTexSrtMode = 0x0, kTexSrtScaleX = 0x4, kTexSrtScaleY = 0x8, kTexSrtRotate = 0xc,
                   kTexSrtTranslateX = 0x10, kTexSrtTranslateY = 0x14;

}  // namespace

// 0x814ebae0..0x814ebbb8
void ubo_param_copy_plain(uint8_t type, uint8_t* dst, const uint8_t* src) {
    const uint32_t t = type;                                   // ldrb w8, [x0, #0x12]
    if (t <= ParamType::kLastVector) {                         // b.hi
        std::memcpy(dst, src, (t & 3) * 4 + 4);                // ubfiz; add #4; b memcpy
        return;
    }
    if (t > ParamType::kLastMatrix) return;                    // b.hi
    const uint32_t u = t - ParamType::kFirstMatrix;            // sub w22
    const uint32_t n = (t & 3) * 4 + 4;                        // the row's bytes
    std::memcpy(dst, src, n);
    src += n;
    std::memcpy(dst + 0x10, src, n);
    if (u < 4) return;                                         // cmp w22, #4; b.lo: two rows
    src += n;
    std::memcpy(dst + 0x20, src, n);
    if ((u & ~3u) == 4) return;                                // and; cmp #4; b.ne: three rows
    std::memcpy(dst + 0x30, src + n, n);
}

// 0x814ebbc0..0x814ebc44
uint32_t ubo_param_convert_srt2d(float out[6], const uint8_t* src) {
    float s, c;
    sincos_sample(ld_f(src, kSrt2dRotate), s, c);                // 0x814ebbc0..0x814ebbfc
    out[0] = ld_f(src, kSrt2dScaleX) * c;                        // fmul s2, s2(sx), s0(c)   0x814ebc04
    out[1] = ld_f(src, kSrt2dScaleX) * s;                        // fmul s2, s2(sx), s1(s)   0x814ebc10
    out[2] = -(ld_f(src, kSrt2dScaleY) * s);                     // fnmul s1, s2(sy), s1     0x814ebc1c
    out[3] = c * ld_f(src, kSrt2dScaleY);                        // fmul s0, s0(c), s1(sy)   0x814ebc28
    // copied as words (ldr s / str s) 0x814ebc30..0x814ebc3c
    const uint32_t tx = ld_w(src, kSrt2dTranslateX), ty = ld_w(src, kSrt2dTranslateY);
    std::memcpy(&out[4], &tx, 4);
    std::memcpy(&out[5], &ty, 4);
    return 0x18;
}

// 0x814ebc50..0x814ebe5c
uint32_t ubo_param_convert_srt3d(float out[12], const uint8_t* src) {
    // Loads (0x814ebc50..0x814ebc98): s0 = sz, v5 = (rx, ry, rz, 0), v2 = (tx, ty, 0, 0), s4 = sx, s1 = sy, v3 = tz x4
    const float sx = ld_f(src, 0), sy = ld_f(src, 4), sz = ld_f(src, 8);
    float r[4] = {ld_f(src, 0xc), ld_f(src, 0x10), ld_f(src, 0x14), 0.0f};
    const float tx = ld_f(src, 0x18), ty = ld_f(src, 0x1c), tz = ld_f(src, 0x20);

    // 0x814ebc9c..0x814ebcfc: the range reduction to [-pi/2, pi/2], remembering the reflected lanes
    const float inv_2pi = bits_f(0x3e22f983u), neg_2pi = bits_f(0xc0c90fdbu);
    const float half_pi = bits_f(0x3fc90fdbu), pi = bits_f(0x40490fdbu);
    const float neg_half_pi = bits_f(0xbfc90fdbu), neg_pi = bits_f(0xc0490fdbu);
    bool keep[4];   // v6 after the bic at 0x814ebcfc: the lane was not reflected (the cos sign is +)
    for (int l = 0; l < 4; l++) {
        const float k = frintn(r[l] * inv_2pi);           // fmul v6, v5, v6; frintn
        r[l] = std::fma(neg_2pi, k, r[l]);                // fmla v5, v7(-2pi), v6
        const bool above = gt(r[l], half_pi);             // fcmgt v6, v5, v6         0x814ebcc0
        const float ra = pi - r[l];                       // fsub v16, v16(pi), v5
        if (above) r[l] = ra;                             // bit v5, v16, v6
        const bool below = gt(neg_half_pi, r[l]);         // fcmgt v6, v6(-pi/2), v5  0x814ebce8
        const float rb = neg_pi - r[l];                   // fsub v16, v16(-pi), v5
        if (below) r[l] = rb;                             // bit v5, v16, v6
        keep[l] = !above && !below;                       // mvn v7 (0x814ebcc8); bic v6, v7, v6 (0x814ebcfc)
    }

    // The polynomials (0x814ebcf0..0x814ebd8c): S = [g_84ca2be8], C = [g_84ca2bf0] (static, 0x85b7116c / 0x85b71180)
    const float S0 = bits_f(0x32d46a65u), S1 = bits_f(0x36391b32u), S2 = bits_f(0x39500fbdu), S3 = bits_f(0x3c088896u),
                S4 = bits_f(0x3e2aaaabu);
    const float C0 = bits_f(0x348cb96fu), C1 = bits_f(0x37cfc9cfu), C2 = bits_f(0x3ab60a5du), C3 = bits_f(0x3d2aaaa8u),
                C4 = bits_f(0x3f000000u);
    float sn[4], cs[4];
    for (int l = 0; l < 4; l++) {
        const float x2 = r[l] * r[l];                     // fmul v7, v5, v5          0x814ebd0c
        float a = std::fma(-x2, S0, S1);                  // fmls v18(S1), v7, v16.s[0](S0)
        a = std::fma(x2, a, -S2);                         // fmla v16(-S2), v7, v18
        a = std::fma(x2, a, S3);                          // fmla v18(S3), v7, v16
        a = std::fma(x2, a, -S4);                         // fmla v16(-S4), v7, v18
        a = std::fma(x2, a, 1.0f);                        // fmla v18(1), v7, v16
        sn[l] = r[l] * a;                                 // fmul v5, v5, v18         0x814ebd4c
        float b = std::fma(-x2, C0, C1);                  // fmls v19(C1), v7, v16.s[0](C0)  0x814ebd5c
        b = std::fma(x2, b, -C2);                         // fmla v16(-C2), v7, v19
        b = std::fma(x2, b, C3);                          // fmla v19(C3), v7, v16
        b = std::fma(x2, b, -C4);                         // fmla v16(-C4), v7, v19
        b = std::fma(x2, b, 1.0f);                        // fmla v17(1), v7, v16
        cs[l] = keep[l] ? b : -b;                         // fneg v7, v17; bsl v6, v17, v7   0x814ebd8c, 0x814ebd90
    }
    const float sinx = sn[0], siny = sn[1], sinz = sn[2];
    const float cosx = cs[0], cosy = cs[1], cosz = cs[2];

    // The products (0x814ebd94..0x814ebe30); the constant vectors g_83ca33e0 (-1, 0), g_83ca3138 (1, 0),
    // g_83e3ff70 (-1, 1, 0, 0), g_83e412b0 (1, -1, 0, 0)
    const float A0 = -1.0f, A1 = 0.0f, B0 = 1.0f, B1 = 0.0f;
    const float P[4] = {-1.0f, 1.0f, 0.0f, 0.0f}, Q[4] = {1.0f, -1.0f, 0.0f, 0.0f};
    // v16 = (cz, sz, siny, 0) * (cy, cy, A0, A1)                       fmul v16, v17, v18   0x814ebdd0
    const float v16a[4] = {cosz * cosy, sinz * cosy, siny * A0, 0.0f * A1};
    // v4 = v16 * sx                                                       fmul v4, v16, v4.s[0] 0x814ebdec
    float c4[4];
    for (int l = 0; l < 4; l++) c4[l] = v16a[l] * sx;
    // v7 = (siny, siny, cy, 0) * (cz, sz, B0, B1)                      fmul v7, v16, v7     0x814ebdfc
    const float v7a[4] = {siny * cosz, siny * sinz, cosy * B0, 0.0f * B1};
    // v16 = (sz, cz, 0, 0)                                                 fmov d16, x11 (ror)  0x814ebe00
    const float v16b[4] = {sinz, cosz, 0.0f, 0.0f};
    float a4[4], b4[4];
    for (int l = 0; l < 4; l++) {
        const float v17 = v7a[l] * sinx;                  // fmul v17, v7, v5.s[0]    0x814ebe08
        float v18 = v16b[l] * cosx;                       // fmul v18, v16, v6.s[0]   0x814ebe0c
        const float v6 = v7a[l] * cosx;                   // fmul v6, v7, v6.s[0]     0x814ebe10
        float v5 = v16b[l] * sinx;                        // fmul v5, v16, v5.s[0]    0x814ebe18
        v18 = v18 * P[l];                                 // fmul v18, v18, v19       0x814ebe1c
        v5 = v5 * Q[l];                                   // fmul v5, v5, v7          0x814ebe20
        a4[l] = (v17 + v18) * sy;                         // fadd; fmul v1, v17, v1.s[0]  0x814ebe24, 0x814ebe2c
        b4[l] = (v6 + v5) * sz;                           // fadd; fmul v0, v5, v0.s[0]   0x814ebe28, 0x814ebe30
    }
    // The zips (0x814ebe34..0x814ebe4c): rows (c0 a0 b0 tx), (c1 a1 b1 ty), (c2 a2 b2 tz); lane 3 is dropped
    const float m[12] = {c4[0], a4[0], b4[0], tx, c4[1], a4[1], b4[1], ty, c4[2], a4[2], b4[2], tz};
    std::memcpy(out, m, sizeof m);                        // stp q3, q2, [x0]; str q0, [x0, #0x20]  0x814ebe50
    return 0x30;
}

// 0x814ebe60..0x814ebe70
uint32_t ubo_param_convert_texsrt(uint8_t* out, const uint8_t* src, uint64_t x3) {
    const uint32_t mode = ld_w(src, kTexSrtMode);                 // ldr w8, [x1]
    // ldr x2, [0x8489a420 + 8 mode]; br x2 (0x814ebe6c, 0x814ebe70): x0, x1 unchanged
    // (modes 3 and 4 run the srt2d / srt3d converters on the texsrt data, from its mode word on)
    if (mode <= TexSrtMode::kLastInTable) return call_param_converter(kTexSrtConverterByMode[mode], out, src, nullptr, x3);
    // mode 5 branches back here with the same x1 (the guest spins); modes >= 6 leave the known data. x2 = the entry
    const uint64_t fn = mode < TexSrtMode::kTableSize ? kTexSrtConverterByMode[mode] : 0;
    return call_unknown_param_converter(fn, out, src, reinterpret_cast<const void*>(static_cast<uintptr_t>(fn)), x3);
}

// (0x814ec300 ubo_param_converters_install is not ported: the record's converter slot is an input)

// 0x814ec580..0x814ec638
uint32_t ubo_param_texsrt_mode0(float out[6], const uint8_t* src) {
    float s, c;
    sincos_sample(ld_f(src, kTexSrtRotate), s, c);        // 0x814ec580..0x814ec5bc
    const float p = std::fma(s, 0.5f, -0.5f);             // fmadd s3, s1, s3(0.5), s2(-0.5)  0x814ec5cc
    const float q = c * -0.5f;                            // fmul s2, s0, s2
    out[0] = ld_f(src, kTexSrtScaleX) * c;                // fmul s4, s4(sx), s0
    out[1] = -(ld_f(src, kTexSrtScaleY) * s);             // fnmul s4, s4(sy), s1
    out[2] = s * ld_f(src, kTexSrtScaleX);                // fmul s1, s1, s4(sx)
    out[3] = c * ld_f(src, kTexSrtScaleY);                // fmul s0, s0, s1(sy)
    float t = q - p;                                      // fsub s1, s2, s3           0x814ec5fc
    t = t - ld_f(src, kTexSrtTranslateX);                 // fsub s1, s1, s4(tx)
    out[4] = ld_f(src, kTexSrtScaleX) * t;                // fmul s0, s0(sx), s1
    t = q + p;                                            // fadd s1, s2, s3           0x814ec614
    t = t + ld_f(src, kTexSrtTranslateY);                 // fadd s1, s1, s2(ty)
    out[5] = std::fma(ld_f(src, kTexSrtScaleY), t, 1.0f); // fmadd s0, s0(sy), s1, s2(1)  0x814ec62c
    return 0x18;
}

// 0x814ec640..0x814ec6e4
uint32_t ubo_param_texsrt_mode1(float out[6], const uint8_t* src) {
    float s, c;
    sincos_sample(ld_f(src, kTexSrtRotate), s, c);        // 0x814ec640..0x814ec680
    const float sx = ld_f(src, kTexSrtScaleX), sy = ld_f(src, kTexSrtScaleY);   // ldp s2, s3, [x1, #4]
    const float s4 = sx * c;                              // fmul s4, s2, s0           0x814ec688
    const float s2 = sx * s;                              // fmul s2, s2, s1
    const float s0 = sy * c;                              // fmul s0, s3, s0
    const float s5 = sy * s;                              // fmul s5, s3, s1
    out[0] = s4;
    out[1] = -(sy * s);                                   // fnmul s1, s3, s1          0x814ec698
    out[2] = s2;
    out[3] = s0;                                          // stp 0x814ec69c, 0x814ec6a0
    {   // 0x814ec6a8..0x814ec6bc (the translation re-read)
        const float tx = ld_f(src, kTexSrtTranslateX), ty = ld_f(src, kTexSrtTranslateY);
        const float tyh = ty + -0.5f;                     // fadd s6, s6, s7(-0.5)
        const float txh = tx + 0.5f;                      // fadd s3, s3, s1(0.5)
        float v = s2 * tyh;                               // fmul s2, s2, s6
        v = std::fma(-s4, txh, v);                        // fmsub s2, s4, s3, s2
        out[4] = v + 0.5f;                                // fadd s2, s2, s1
    }
    {   // 0x814ec6c4..0x814ec6d8
        const float tx = ld_f(src, kTexSrtTranslateX), ty = ld_f(src, kTexSrtTranslateY);
        const float tyh = ty + -0.5f;                     // fadd s3, s3, s7
        const float txh = tx + 0.5f;                      // fadd s2, s2, s1
        float v = s0 * tyh;                               // fmul s0, s0, s3
        v = std::fma(s5, txh, v);                         // fmadd s0, s5, s2, s0
        out[5] = v + 0.5f;                                // fadd s0, s0, s1
    }
    return 0x18;
}

// 0x814ec6f0..0x814ec77c
uint32_t ubo_param_texsrt_mode2(float out[6], const uint8_t* src) {
    float s, c;
    sincos_sample(ld_f(src, kTexSrtRotate), s, c);        // 0x814ec6f0..0x814ec72c
    const float sx = ld_f(src, kTexSrtScaleX), sy = ld_f(src, kTexSrtScaleY);   // ldp s2, s3, [x1, #4]
    const float s4 = sx * c;                              // fmul s4, s2, s0           0x814ec734
    const float s5 = sx * s;                              // fmul s5, s2, s1
    const float s0 = sy * c;                              // fmul s0, s3, s0
    const float s3 = sy * s;                              // fmul s3, s3, s1
    out[0] = s4;
    out[1] = s3;
    out[2] = -(sx * s);                                   // fnmul s1, s2, s1          0x814ec744
    out[3] = s0;                                          // stp 0x814ec748, 0x814ec74c
    {   // 0x814ec750..0x814ec758 (the translation re-read)
        const float tx = ld_f(src, kTexSrtTranslateX), ty = ld_f(src, kTexSrtTranslateY);
        float v = std::fma(-s4, tx, s5);                  // fmsub s1, s4, s1, s5
        out[4] = std::fma(-s5, ty, v);                    // fmsub s1, s5, s2, s1
    }
    {   // 0x814ec760..0x814ec770
        const float tx = ld_f(src, kTexSrtTranslateX), ty = ld_f(src, kTexSrtTranslateY);
        float v = std::fma(-s3, tx, -s0);                 // fnmadd s1, s3, s1, s0
        v = std::fma(s0, ty, v);                          // fmadd s0, s0, s2, s1
        out[5] = v + 1.0f;                                // fadd s0, s0, s1(1)
    }
    return 0x18;
}

// The blr x11 of ubo_param_dirty_write (0x814f2da4) and the br x2 of the texsrt dispatch, by the slot's address
uint32_t call_param_converter(uint64_t fn, uint8_t* out, const uint8_t* src, const void* x2, uint64_t x3) {
    float m[12];
    uint32_t n = 0;
    switch (fn) {
    case ConverterAddress::kSrt2d: n = ubo_param_convert_srt2d(m, src); break;
    case ConverterAddress::kSrt3d: n = ubo_param_convert_srt3d(m, src); break;
    case ConverterAddress::kTexSrtMode0: n = ubo_param_texsrt_mode0(m, src); break;
    case ConverterAddress::kTexSrtMode1: n = ubo_param_texsrt_mode1(m, src); break;
    case ConverterAddress::kTexSrtMode2: n = ubo_param_texsrt_mode2(m, src); break;
    case ConverterAddress::kTexSrt: return ubo_param_convert_texsrt(out, src, x3);
    default: return call_unknown_param_converter(fn, out, src, x2, x3);
    }
    std::memcpy(out, m, n);
    return n;
}

}  // namespace hr::port::block
