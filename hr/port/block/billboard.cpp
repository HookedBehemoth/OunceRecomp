// The billboard bone matrix, 0x814ffe20..0x81501c50 (the functions in address order after the helpers); the overview
// is in block/billboard.h.
#include "port/block/billboard.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::block {

namespace {

struct V4 {
    float v[4];
};

V4 ld(const float* p) { return V4{{p[0], p[1], p[2], p[3]}}; }

void st(float* p, const V4& a) {
    for (int l = 0; l < 4; l++) p[l] = a.v[l];
}

V4 vmul(const V4& a, const V4& b) {
    V4 r;
    for (int l = 0; l < 4; l++) r.v[l] = a.v[l] * b.v[l];
    return r;
}

V4 vmuls(const V4& a, float s) {
    V4 r;
    for (int l = 0; l < 4; l++) r.v[l] = a.v[l] * s;
    return r;
}

/// fmla acc, a, s (by element)
V4 vfmlas(const V4& acc, const V4& a, float s) {
    V4 r;
    for (int l = 0; l < 4; l++) r.v[l] = std::fma(a.v[l], s, acc.v[l]);
    return r;
}

/// fmls acc, a, b (vector)
V4 vfmls(const V4& acc, const V4& a, const V4& b) {
    V4 r;
    for (int l = 0; l < 4; l++) r.v[l] = std::fma(-a.v[l], b.v[l], acc.v[l]);
    return r;
}

/// fmls acc, a, s (by element)
V4 vfmlss(const V4& acc, const V4& a, float s) {
    V4 r;
    for (int l = 0; l < 4; l++) r.v[l] = std::fma(-a.v[l], s, acc.v[l]);
    return r;
}

V4 vadd(const V4& a, const V4& b) {
    V4 r;
    for (int l = 0; l < 4; l++) r.v[l] = a.v[l] + b.v[l];
    return r;
}

V4 vsub(const V4& a, const V4& b) {
    V4 r;
    for (int l = 0; l < 4; l++) r.v[l] = a.v[l] - b.v[l];
    return r;
}

V4 vneg(const V4& a) {
    V4 r;
    for (int l = 0; l < 4; l++) r.v[l] = -a.v[l];
    return r;
}

/// bic a, (lane == 0.0) mask: the lane cleared to +0 bits where the mask is set
V4 vbic(const V4& a, bool mask) {
    if (!mask) return a;
    return V4{{0.0f, 0.0f, 0.0f, 0.0f}};
}

/// The tbl pair (1,2) + (0,3) and (2,0) + (1,3) of the code: [x1, x2, x0, x3] and [x2, x0, x1, x3]
V4 rot1(const V4& a) { return V4{{a.v[1], a.v[2], a.v[0], a.v[3]}}; }
V4 rot2(const V4& a) { return V4{{a.v[2], a.v[0], a.v[1], a.v[3]}}; }

/// frecps: FPRecipStepFused, 2 - a b fused; op1 is negated before the NaN rule (FPProcessNaNs(-a, b)); inf x 0
/// gives 2
float frecps_f32(float a, float b) {
    float n;
    if (a64_nan2(-a, b, n)) return n;
    if ((std::isinf(a) && b == 0.0f) || (a == 0.0f && std::isinf(b))) return 2.0f;
    return std::fma(-a, b, 2.0f);
}

/// frsqrts: FPRSqrtStepFused, (3 - a b) / 2 rounded once; NaN rule on (-a, b); inf x 0 gives 1.5. The fused 3 - a b
/// rounded and then halved is the same (3 - a b is never subnormal) unless 3 - a b overflows float while its half
/// does not (|a b| >= 2^128); that case rounds (3 - a b) / 2 here from the exact double a b (this code never
/// reaches it: a b = s r^2 is about 1)
float frsqrts_f32(float a, float b) {
    float n;
    if (a64_nan2(-a, b, n)) return n;
    if ((std::isinf(a) && b == 0.0f) || (a == 0.0f && std::isinf(b))) return 1.5f;
    const float r = std::fma(-a, b, 3.0f);
    if (!std::isinf(r) || std::isinf(a) || std::isinf(b)) return r * 0.5f;
    // |a b| >= 2^127: q = -a b / 2 exactly (48 bits); the exact result is q + 1.5, whose distance to a rounding
    // midpoint is either 0 (q is one: then the + 1.5 picks the upper neighbour) or at least 2^79
    const double q = -(double)a * (double)b * 0.5;
    const double lo = std::floor(std::ldexp(q, -(std::ilogb(q) - 23))) * std::ldexp(1.0, std::ilogb(q) - 23);
    const double ulp = std::ldexp(1.0, std::ilogb(q) - 23);
    const double mid = lo + ulp * 0.5;
    const double pick = q < mid ? lo : lo + ulp;   // q == mid: the upper one
    return (float)pick;                             // exact, or the overflow to infinity (|pick| >= 2^128)
}

/// The cofactor inverse of the 3x3 in columns c0..c2 with translation t (0x814ffecc..0x81500008 and
/// 0x81500050..0x81500168): X, Y, Z, T (all zero when det == 0)
void cofactor_inverse(const V4& c0, const V4& c1, const V4& c2, const V4& t, V4& X, V4& Y, V4& Z, V4& T) {
    // the determinant: c0 rot1(c1) rot2(c2) - c0 rot2(c1) rot1(c2), then the pairwise sums     0x814ffee4..0x814fff40
    const V4 a = vmul(vmul(c0, rot1(c1)), rot2(c2));
    const V4 b = vmul(vmul(c0, rot2(c1)), rot1(c2));
    const V4 d = vsub(a, b);
    const float p0 = d.v[0] + d.v[1], p1 = d.v[2] + d.v[3];   // faddp
    const float det = p0 + p1;                                // dup s[0] + dup s[1]
    // 1 / det: frecpe and two frecps steps                                                      0x814fff44
    float r = frecpe_f32(det);
    r = r * frecps_f32(r, det);
    r = r * frecps_f32(r, det);
    // the rows (zip with 0): R_k = (c0[k], c1[k], c2[k], 0)                                    0x814fff58
    const V4 R0{{c0.v[0], c1.v[0], c2.v[0], 0.0f}};
    const V4 R1{{c0.v[1], c1.v[1], c2.v[1], 0.0f}};
    const V4 R2{{c0.v[2], c1.v[2], c2.v[2], 0.0f}};
    // the cofactor columns                                                                      0x814fffac
    const V4 x = vfmls(vmul(rot1(R1), rot2(R2)), rot2(R1), rot1(R2));
    const V4 y = vfmls(vmul(rot1(R2), rot2(R0)), rot2(R2), rot1(R0));
    const V4 z = vfmls(vmul(rot2(R1), rot1(R0)), rot2(R0), rot1(R1));
    X = vmuls(x, r);
    Y = vmuls(y, r);
    Z = vmuls(z, r);
    V4 tt = vmuls(vneg(X), t.v[0]);
    tt = vfmlss(tt, Y, t.v[1]);
    tt = vfmlss(tt, Z, t.v[2]);
    const bool zero = det == 0.0f;   // fcmeq #0.0 (all lanes hold det)
    X = vbic(X, zero);
    Y = vbic(Y, zero);
    Z = vbic(Z, zero);
    T = vbic(tt, zero);
}

/// The 2D normalisation of mode 2 / mode 4 (0x81501958..0x815019ac): (x, y) / |(x, y)|, or (0, 1) when the
/// squared length is not > 0
void norm2(float x, float y, float& nx, float& ny) {
    const float s = (x * x + 0.0f) + (y * y + 0.0f);   // fmul, fadd 0, faddp
    const bool gt = s > 0.0f;                          // fcmgt #0 (lane 0)
    float r = frsqrte_f32(s);
    float t = s * r;
    r = r * frsqrts_f32(r, t);
    t = s * r;
    const bool eq = s == 0.0f;                         // fcmeq #0
    r = r * frsqrts_f32(r, t);
    nx = r * x;
    ny = r * y;
    if (eq) nx = ny = 0.0f;                            // bic
    if (!gt) {                                         // bif with g_83e414a0
        nx = 0.0f;
        ny = 1.0f;
    }
}

/// The rotation both modes store (0x815019b0..0x815019f0)
void store_2d(Mat44& m, float nx, float ny) {
    const float t0 = m.c[3][0], t1 = m.c[3][1], t2 = m.c[3][2];
    const float c0[4] = {ny, -nx, 0.0f, 0.0f};   // eor 0x80000000: -n.x
    const float c1[4] = {nx, ny, 0.0f, 0.0f};
    const float c2[4] = {0.0f, 0.0f, 1.0f, 0.0f};   // g_83e40ba0
    const float c3[4] = {t0, t1, t2, 0.0f};
    std::memcpy(m.c[0], c0, 16);
    std::memcpy(m.c[1], c1, 16);
    std::memcpy(m.c[2], c2, 16);
    std::memcpy(m.c[3], c3, 16);
}

}  // namespace

// frsqrte s: ARMv8.0 FPRSqrtEstimate (FPCR = 0)
float frsqrte_f32(float x) {
    const uint32_t u = f32_bits(x);
    const uint32_t sign = u & 0x80000000u;
    const uint32_t abs = u & 0x7fffffffu;
    if (abs > 0x7f800000u) return f32_from_bits(u | 0x400000u);   // NaN: quieted
    if (abs == 0) return f32_from_bits(sign | 0x7f800000u);         // zero: infinity of its sign
    if (sign) return f32_from_bits(0x7fc00000u);                    // negative: the default NaN
    if (abs == 0x7f800000u) return 0.0f;                            // +infinity: +0
    int32_t exp = (int32_t)(abs >> 23);
    uint64_t fraction = (uint64_t)(abs & 0x7fffffu) << 29;          // 52 bits
    if (exp == 0) {
        while (!(fraction >> 51 & 1)) {
            fraction = (fraction << 1) & ((1ull << 52) - 1);
            exp--;
        }
        fraction = (fraction << 1) & ((1ull << 52) - 1);
    }
    uint32_t scaled;
    if (!(exp & 1)) scaled = 0x100u | (uint32_t)(fraction >> 44 & 0xff);   // '1':fraction<51:44>
    else scaled = 0x80u | (uint32_t)(fraction >> 45 & 0x7f);              // '01':fraction<51:45>
    const int32_t result_exp = (380 - exp) / 2;
    // RecipSqrtEstimate (ARMv8.0)
    uint32_t a = scaled;
    if (a < 256) a = a * 2 + 1;
    else {
        a = (a >> 1) << 1;
        a = (a + 1) * 2;
    }
    uint32_t b = 512;
    while ((uint64_t)a * (b + 1) * (b + 1) < (1ull << 28)) b++;
    const uint32_t estimate = (b + 1) / 2;
    return f32_from_bits(((uint32_t)result_exp & 0xff) << 23 | (estimate & 0xff) << 15);
}

// 0x814ffe20..0x815001bc
void shape_billboard_matrix(const Skeleton& skel, Mat44& out, const Mat44& v, int32_t i, uint32_t a4) {
    const Mat44& w = skel.world[i];
    const Bone& bone = skel.bones[i];
    const BoneRecord& rec = skel.records[i];
    const V4 V0 = ld(v.c[0]), V1 = ld(v.c[1]), V2 = ld(v.c[2]), V3 = ld(v.c[3]);
    // M = V W                                                                                    0x814ffe88..0x814ffec0
    Mat44 m;
    for (int j = 0; j < 4; j++) {
        V4 c = vmuls(V0, w.c[j][0]);
        c = vfmlas(c, V1, w.c[j][1]);
        c = vfmlas(c, V2, w.c[j][2]);
        if (j == 3) c = vadd(c, V3);
        st(m.c[j], c);
    }
    shape_billboard_mode_apply(bone.flags & kBillboardModeMask, m, v, w, rec);   // 0x814ffec4
    // out = V^-1 M                                                                               0x814ffecc..0x81500048
    V4 X, Y, Z, T;
    cofactor_inverse(V0, V1, V2, V3, X, Y, Z, T);
    V4 o[4];
    for (int j = 0; j < 4; j++) {
        V4 c = vmuls(X, m.c[j][0]);
        c = vfmlas(c, Y, m.c[j][1]);
        c = vfmlas(c, Z, m.c[j][2]);
        if (j == 3) c = vadd(T, c);
        o[j] = c;
    }
    if (!(a4 & 1)) {
        // out = out W^-1                                                                         0x81500050..0x815001a4
        const V4 W0 = ld(w.c[0]), W1 = ld(w.c[1]), W2 = ld(w.c[2]), W3 = ld(w.c[3]);
        V4 X2, Y2, Z2, T2;
        cofactor_inverse(W0, W1, W2, W3, X2, Y2, Z2, T2);
        const V4* K[4] = {&X2, &Y2, &Z2, &T2};
        V4 n[4];
        for (int j = 0; j < 4; j++) {
            V4 c = vmuls(o[0], K[j]->v[0]);
            c = vfmlas(c, o[1], K[j]->v[1]);
            c = vfmlas(c, o[2], K[j]->v[2]);
            if (j == 3) c = vadd(o[3], c);
            n[j] = c;
        }
        for (int j = 0; j < 4; j++) o[j] = n[j];
    }
    for (int j = 0; j < 4; j++) st(out.c[j], o[j]);
}


// 0x81501860..0x81501924
void shape_billboard_mode_apply(uint32_t mode, Mat44& m, const Mat44& v, const Mat44& w, const BoneRecord& r) {
    // |W.c_k| over the 4 lanes: ((sq2 + sq0) + (sq3 + sq1))                                      0x81501874
    float len[3];
    for (int k = 0; k < 3; k++) {
        float sq[4];
        for (int l = 0; l < 4; l++) sq[l] = w.c[k][l] * w.c[k][l];
        const float a0 = sq[2] + sq[0], a1 = sq[3] + sq[1];   // ext #8, fadd .2s
        len[k] = std::sqrt(a0 + a1);                          // faddp, fsqrt
    }
    // g_8489ab30[mode - 2]                                                                       0x815018e4
    if (mode == BillboardMode::kViewYAxis) shape_billboard_mode2(m, v, w);
    else if (mode == BillboardMode::kRecordDirection) shape_billboard_mode4(m, r);
    else call_billboard_mode_function(mode, m, v, w, r);
    for (int l = 0; l < 4; l++) {   // 0x815018fc
        m.c[0][l] = m.c[0][l] * len[0];
        m.c[1][l] = m.c[1][l] * len[1];
        m.c[2][l] = m.c[2][l] * len[2];
    }
}

// 0x81501930..0x815019f8
void shape_billboard_mode2(Mat44& m, const Mat44& v, const Mat44& w) {
    // the bone's Y axis in view space: V.c0 W.c1.x + V.c1 W.c1.y + V.c2 W.c1.z                 0x81501930
    V4 y = vmuls(ld(v.c[0]), w.c[1][0]);
    y = vfmlas(y, ld(v.c[1]), w.c[1][1]);
    y = vfmlas(y, ld(v.c[2]), w.c[1][2]);
    float nx, ny;
    norm2(y.v[0], y.v[1], nx, ny);
    store_2d(m, nx, ny);
}

// 0x81501bb0..0x81501c50
void shape_billboard_mode4(Mat44& m, const BoneRecord& r) {
    float nx, ny;
    norm2(r.direction[0], r.direction[1], nx, ny);   // d0 = [R+0x10]                                         0x81501bb0
    store_2d(m, nx, ny);
}

}  // namespace hr::port::block
