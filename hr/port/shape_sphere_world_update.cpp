// shape_sphere_world_update 0x800a8400 and shape_sphere_merge (f_800a8000) (header: hr/port/shape_sphere_world_update.h).
// Block names (B<n>) are the functions' basic blocks as `tools/re/re --game games/oot fn <addr>` prints them.
#include "port/shape_sphere_world_update.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::ccs {

namespace {

// 0x38d1b717 (movz / movk at 0x800a8008 and 0x800a84f0): 1e-4f
const float kMinGap = f32_from_bits(0x38d1b717u);

void copy_rec(SphereRec& dst, const SphereRec& src) {
    // the 32-byte copy (4 x ldr / str x): centre, radius and the 3 tail words
    SphereRec t;
    std::memcpy(&t, &src, sizeof t);
    std::memcpy(&dst, &t, sizeof t);
}

// The centre through matrix m (lane i: fma(col2, z, fma(col1, y, col0 · x)) + col3), 0x800a844c..0x800a845c
void centre_through(const float* m, const float* s, float out[4]) {
    for (int i = 0; i < 4; i++) {
        float v = m[i] * s[0];                    // fmul v2, v2(col0), v0.s[0]
        v = std::fma(m[4 + i], s[1], v);          // fmla v2, v3(col1), v0.s[1]
        v = std::fma(m[8 + i], s[2], v);          // fmla v2, v4(col2), v0.s[0] (z)
        out[i] = v + m[12 + i];                   // fadd v0, v2, v5(col3)
    }
}

// The largest of the three column lengths, 0x800a8464..0x800a84c8: |col|² = (l2 + l0) + (l3 + l1) (ext / fadd /
// faddp), fsqrt, then fcsel mi twice
float max_col_len(const float* m) {
    float len[3];
    for (int c = 0; c < 3; c++) {
        const float* v = m + 4 * c;
        const float l0 = v[0] * v[0], l1 = v[1] * v[1], l2 = v[2] * v[2], l3 = v[3] * v[3];
        len[c] = std::sqrt((l2 + l0) + (l3 + l1));
    }
    float s = len[0];
    if (s < len[1]) s = len[1];                   // fcmp s0, s2; fcsel s0, s2, s0, mi
    if (s < len[2]) s = len[2];                   // fcmp s0, s3; fcsel s0, s3, s0, mi
    return s;
}

}  // namespace

void shape_sphere_merge(SphereRec& out, const SphereRec& a, const SphereRec& b) {
    // B0
    float d[4];
    for (int i = 0; i < 4; i++) d[i] = b.c[i] - a.c[i];                 // fsub v4, v0(b), v1(a)
    float q[4];
    for (int i = 0; i < 4; i++) q[i] = d[i] * d[i];
    const float dd = (q[2] + q[0]) + (q[3] + q[1]);                     // s5
    const float ar = a.r, br = b.r;                                     // s1, s0
    float e = br - ar;
    e = e * e;
    if (e < kMinGap) e = kMinGap;                                       // fcsel mi
    if (dd < e) {                                                       // b.pl not taken: B1
        copy_rec(out, ar > br ? a : b);                                 // fcmp s1, s0; csel gt
        return;
    }
    // B2 (B4: math_sqrtf when fsqrt gives a NaN)
    float s0 = std::sqrt(dd);
    // B3
    s0 = 1.0f / s0;
    const float ar2 = a.r;                                              // ldr s1, [x1, #0x10]
    float s2 = ar2 + b.r;                                               // fadd s2, s1, s2
    s0 = dd * s0;                                                       // fmul s0, s5, s0
    s2 = s0 + s2;
    s2 = s2 * 0.5f;
    const float s1 = s2 - ar2;
    s0 = s1 / s0;
    float ac[4];
    std::memcpy(ac, a.c, sizeof ac);                                    // ldr q1, [x1] (before the stores)
    out.r = s2;
    for (int i = 0; i < 4; i++) out.c[i] = ac[i] + d[i] * s0;           // fmul v0, v4, v0.s[0]; fadd v0, v1, v0
}

void shape_sphere_world_update(const ShapeEntry& entry, const MatrixBuffer& mb) {
    // B0
    SphereRec* out = entry.q38;
    if (!out) return;
    // B1
    const ShapeRes* res = entry.q00;
    const float* mats = mb.q20;
    const float* sph = res->q40;
    if (res->b5a == 0) {
        // B10: the rigid shape, local sphere 0 through matrix h[res+0x54]
        const float* m = mats + 16 * (uint32_t)res->h54;
        float c[4];
        centre_through(m, sph, c);
        std::memcpy(out->c, c, sizeof c);
        out->r = sph[3] * max_col_len(m);                               // fmul s0, s1, s0
        return;
    }
    // B2: skinned, local sphere 0 through matrix idx[0]
    const uint16_t* idx = res->q20;
    {
        const float* m = mats + 16 * (uint32_t)idx[0];
        float c[4];
        centre_through(m, sph, c);
        std::memcpy(out->c, c, sizeof c);
        out->r = sph[3] * max_col_len(m);
    }
    const uint32_t count = res->h58;
    if (count < 2) return;
    // B3, B5: spheres 1 .. count-1 merged into out (the merge inlined, through the stack temporary tmp at fp-0x20)
    for (uint32_t k = 1; k < count; k++) {
        const float* s = sph + 4 * k;
        const float* m = mats + 16 * (uint32_t)idx[k];
        SphereRec tmp;                                                  // fp-0x20; tail: U (see the header)
        centre_through(m, s, tmp.c);                                    // stur q0, [x29, #-0x20]
        const float r = s[3] * max_col_len(m);                          // fmul s4, s4, s5
        tmp.r = r;
        float d[4], q[4];
        for (int i = 0; i < 4; i++) d[i] = tmp.c[i] - out->c[i];       // fsub v6, v0(tmp), v5(out)
        for (int i = 0; i < 4; i++) q[i] = d[i] * d[i];
        const float dd = (q[2] + q[0]) + (q[3] + q[1]);                 // s7
        const float orad = out->r;                                      // s0
        float e = r - orad;                                             // fsub s5, s4, s0
        e = e * e;
        if (e < kMinGap) e = kMinGap;
        if (dd < e) {                                                   // b.mi: B4
            copy_rec(*out, orad > r ? *out : tmp);                      // fcmp s0, s4; csel gt
            continue;
        }
        // B6 (B9: math_sqrtf on a NaN), B7
        float s0 = std::sqrt(dd);
        s0 = 1.0f / s0;                                                 // fdiv s0, s2(1), s0
        const float s5 = out->r;
        float s4 = r + s5;                                              // fadd s4, s4, s5
        s0 = dd * s0;                                                   // fmul s0, s7, s0
        s4 = s0 + s4;
        s4 = s4 * 0.5f;
        const float g = s4 - s5;
        out->r = s4;
        s0 = g / s0;
        float oc[4];
        std::memcpy(oc, out->c, sizeof oc);                             // ldr q5, [x13]
        for (int i = 0; i < 4; i++) out->c[i] = oc[i] + d[i] * s0;     // fmul v0, v6, v0.s[0]; fadd v0, v5, v0
    }
}

}  // namespace hr::port::ccs
