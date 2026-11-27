// UNVERIFIED. f_80732900, f_807329e0, f_83566090, f_83566c90, f_83566d00, f_83566e20, f_83566fc0; see the header.
#include "port/shadow/cascade_record_fit.h"

#include <bit>
#include <cstring>

#include "port/math/a64_fused.h"
#include "port/math/mtx34_inverse.h"
#include "port/math/mtx44_inverse.h"
#include "port/math/vec3_normalize.h"
#include "port/shadow/sun_shadow_cascade_setup.h"
#include "port/shadow/sun_shadow_lispsm_fit.h"
#include "port/shadow/sun_shadow_slice_body.h"
#include "port/shadow/sun_shadow_view_update.h"

namespace hr::port::shadow {

namespace {

using namespace hr::port::a64;

constexpr float kFltMax = std::bit_cast<float>(0x7f7fffffu);
/// g_83f49914: the faces' corner triples (a, b, c)
constexpr int32_t kFaces[6][3] = {{0, 1, 5}, {3, 7, 6}, {0, 3, 2}, {5, 6, 7}, {4, 7, 3}, {1, 2, 6}};
/// g_83f499fc (depth mode 0) / g_83f499bc (depth mode 1): the texture bias
constexpr float kBiasMode0[16] = {0.5f, 0, 0, 0.5f, 0, -0.5f, 0, 0.5f, 0, 0, 0.5f, 0.5f, 0, 0, 0, 1};
constexpr float kBiasMode1[16] = {0.5f, 0, 0, 0.5f, 0, -0.5f, 0, 0.5f, 0, 0, 1, 0, 0, 0, 0, 1};

/// The box's corners in f_83566d00 / f_83566e20's order
void box_corners(float c[8][3], const float b[6]) {
    const float x0 = b[0], y0 = b[1], z0 = b[2], x1 = b[3], y1 = b[4], z1 = b[5];
    const float k[8][3] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1},
                           {x0, y1, z0}, {x1, y1, z0}, {x1, y1, z1}, {x0, y1, z1}};
    std::memcpy(c, k, sizeof k);
}

/// A64 sdiv: a zero divisor gives 0, INT32_MIN / -1 gives INT32_MIN
int32_t sdiv(int32_t n, int32_t d) {
    if (d == 0) return 0;
    if (n == INT32_MIN && d == -1) return INT32_MIN;
    return n / d;
}

}  // namespace

void proj_times_view(float out[16], const float p[16], const float v[12]) {
    using namespace hr::port::a64;
    float o[16];
    for (int i = 0; i < 4; i++)
        for (int l = 0; l < 4; l++) {
            float acc = fmul(v[l], p[4 * i]);
            acc = fmadd(v[4 + l], p[4 * i + 1], acc);
            acc = fmadd(v[8 + l], p[4 * i + 2], acc);
            o[4 * i + l] = fadd(l == 3 ? p[4 * i + 3] : 0.0f, acc);
        }
    std::memcpy(out, o, sizeof o);
}

void record_box_merge(CascadeFitRecord& r, const float box[6], uint32_t k) {
    float* b = r.boxes[6 + (k < 6 ? k : 0)];                           // cmp w2, #6; csel lo
    for (int i = 0; i < 3; i++)
        if (b[i] > box[i]) b[i] = box[i];                              // fcmp s1, s0; b.le (NaN keeps)
    for (int i = 3; i < 6; i++)
        if (b[i] < box[i]) b[i] = box[i];                              // b.pl (NaN keeps)
}

void shadow_body_clip_faces(ShadowBody& body, const float corners[8][3], uint32_t mask) {
    // B0: the centre (P0 + P6) / 2
    const float cx = fmul(fadd(corners[0][0], corners[6][0]), 0.5f);
    const float cy = fmul(fadd(corners[0][1], corners[6][1]), 0.5f);
    const float cz = fmul(fadd(corners[0][2], corners[6][2]), 0.5f);
    for (uint32_t k = 0; k < 6; k++) {
        if (!((1u << k) & mask)) continue;                             // lsl w8, w24, w22; tst
        const float* pa = corners[kFaces[k][0]];
        const float* pb = corners[kFaces[k][1]];
        const float* pc = corners[kFaces[k][2]];
        float e1[3] = {fsub(pc[0], pa[0]), fsub(pc[1], pa[1]), fsub(pc[2], pa[2])};   // sp+0x18
        math::math_vec3_normalize(e1);
        float e2[3] = {fsub(pb[0], pa[0]), fsub(pb[1], pa[1]), fsub(pb[2], pa[2])};   // sp+0xc
        math::math_vec3_normalize(e2);
        float n[3] = {fmadd(e1[1], e2[2], fnmul(e2[1], e1[2])),           // fnmul s4, s2, s1; fmadd s4, s5, s0, s4
                      fmadd(e1[2], e2[0], fnmul(e2[2], e1[0])),
                      fmadd(e1[0], e2[1], fnmul(e2[0], e1[1]))};
        const float len = math::math_vec3_normalize(n);
        if (!(len > 0.0f)) continue;                                    // fcmp s0, #0.0; b.le B4 (taken unordered)
        // B3
        float t = fmadd(n[0], n[0], fmul(n[1], n[1]));
        t = fmadd(n[2], n[2], t);
        t = fabs_(fadd(t, -1.0f));
        if (!(t <= std::bit_cast<float>(0x35a00000u))) continue;      // b.ls B6
        // B6
        float d = fmadd(n[0], pa[0], fmul(n[1], pa[1]));
        d = fmadd(n[2], pa[2], d);
        float plane[4] = {n[0], n[1], n[2], d};                         // sp+0x30
        float s = fmadd(n[0], cx, fmul(cy, n[1]));                      // fmul s5, s9, s5; fmadd s4, s4, s8, s5
        s = fmadd(n[2], cz, s);
        if (s > d) {                                                    // fcmp s4, s3; b.le B8 (taken unordered)
            plane[0] = fneg(n[0]), plane[1] = fneg(n[1]), plane[2] = fneg(n[2]), plane[3] = fneg(d);
        }
        shadow_body_clip(&body, plane);                                 // bl f_835671e0
    }
}

void shadow_body_clip_box_projected(ShadowBody& body, const float box[6], const float m[16], uint8_t mask) {
    float c[8][3];
    box_corners(c, box);
    for (auto& p : c) {                                                 // B1
        const float x = p[0], y = p[1], z = p[2];
        float w = fmul(m[13], y);
        w = fmadd(m[12], x, w);
        w = fmadd(m[14], z, w);
        w = fadd(m[15], w);
        float r[3];
        for (int i = 0; i < 3; i++) {
            const float a1 = fdiv(m[4 * i + 1], w), a0 = fdiv(m[4 * i], w), a2 = fdiv(m[4 * i + 2], w);
            float acc = fmul(y, a1);
            acc = fmadd(a0, x, acc);
            acc = fmadd(a2, z, acc);
            r[i] = fadd(fdiv(m[4 * i + 3], w), acc);
        }
        p[0] = r[0], p[1] = r[1], p[2] = r[2];
    }
    shadow_body_clip_faces(body, c, mask);                              // and x2, x3, #0xff
}

void shadow_body_clip_box_affine(ShadowBody& body, const float box[6], const float m[12], uint8_t mask) {
    float c[8][3];
    box_corners(c, box);
    for (auto& p : c) {
        const float x = p[0], y = p[1], z = p[2];
        float r[3];
        for (int i = 0; i < 3; i++) {
            float acc = fmul(y, m[4 * i + 1]);                          // fmul s17, s0, s16
            acc = fmadd(m[4 * i], x, acc);
            acc = fmadd(m[4 * i + 2], z, acc);
            r[i] = fadd(m[4 * i + 3], acc);
        }
        p[0] = r[0], p[1] = r[1], p[2] = r[2];
    }
    shadow_body_clip_faces(body, c, mask);
}

void shadow_body_clip_frustum(ShadowBody& body, const float m[16]) {
    float inv[16] = {};                                                 // sp+0x20 (singular: the stack's, U)
    math::mtx44_inverse(inv, m);
    const float box[6] = {-1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};      // (-1 ×3), g_83f05008 (1, 1, 1)
    shadow_body_clip_box_projected(body, box, inv, 0xff);
}

void cascade_record_fit(CascadeFitRecord& r, int32_t w1, int32_t w2, float s0, float s1) {
    // B0
    float vp[16];                                                       // x29-0x40
    proj_times_view(vp, r.light_proj, r.light_view);
    for (int i = 0; i < 3; i++) r.union_box[i] = kFltMax, r.union_box[3 + i] = -kFltMax;
    float stack[16] = {};                                               // sp+0x10.. (see the header's step 3)
    for (uint32_t k = 0; k < 6; k++) {                                  // B1..B8
        const float* b = r.boxes[k];
        if (!(b[0] > b[3]) && !(b[1] > b[4]) && !(b[2] > b[5])) {      // B1 / B13 b.le (taken unordered), B21 b.gt
            for (int i = 0; i < 3; i++) stack[i] = kFltMax, stack[3 + i] = -kFltMax;   // B22
            record_box_fn(r, stack, b);                                 // B24: blr x8
            record_box_merge(r, stack, k);                              // bl f_83566090
        }
        const float* m = r.boxes[6 + k];                                // B2..B7
        for (int i = 0; i < 3; i++)
            if (r.union_box[i] > m[i]) r.union_box[i] = m[i];          // b.gt
        for (int i = 3; i < 6; i++)
            if (r.union_box[i] < m[i]) r.union_box[i] = m[i];          // b.mi
    }
    const float* u = r.union_box;
    if (!(u[0] > u[3]) && !(u[1] > u[4]) && !(u[2] > u[5])) {          // B9 b.le (taken unordered), B25 / B26 b.gt
        if (r.fit_type == 1) {                                          // B27: cmp w8, #1
            math::mtx34_inverse(stack, r.light_view);                   // B28
            shadow_body_clip_box_affine(r.body, u, stack, 0xfe);
        } else {                                                        // B31
            proj_times_view(stack, r.light_proj, r.light_view);
            math::mtx44_inverse(stack, stack);
            shadow_body_clip_box_projected(r.body, u, stack, 0xff);
        }
    }
    // B10
    const uint32_t cur = r.body.current;
    const ShadowBodyPolygonList& list = r.body.lists[cur < 2 ? cur : 0];
    if (static_cast<int32_t>(list.capacity) <= 0) shadow_body_box_faces(r.body);   // B29
    if (!(r.fit_type & 1)) shadow_body_clip_frustum(r.body, vp);        // B11 tbz; B30
    // B12
    const int32_t pair[2] = {w1, w2};                                   // stp w1, w2, [sp, #0x10]
    const int32_t mct = r.matrix_calc_type;
    const uint32_t type = mct == 2 ? 2u : (mct == 1 ? 1u : 0u);
    sun_shadow_lispsm_fit(r, r.camera_view, type, pair, s0, s1);
    float pv[16];
    proj_times_view(pv, r.planes_proj, r.light_view);
    const uint32_t mode = graphics_depth_mode();                        // [[g_84ca5858]]
    const float* bias = mode == 0 ? kBiasMode0 : shadow_tex_bias_default();
    if (mode == 1) bias = kBiasMode1;
    for (int i = 0; i < 4; i++)
        for (int l = 0; l < 4; l++) {
            float acc = fmul(pv[l], bias[4 * i]);
            acc = fmadd(pv[4 + l], bias[4 * i + 1], acc);
            acc = fmadd(pv[8 + l], bias[4 * i + 2], acc);
            acc = fmadd(pv[12 + l], bias[4 * i + 3], acc);
            r.tex_matrix[4 * i + l] = acc;
        }
}

void cascade_records_fit(SunShadowView& f) {
    const int32_t n = f.cascade_count;                                  // ldr w20, [x0, #0x250]
    if (n < 1) return;
    // B1: cascade 0 on [F+0x390] itself
    cascade_record_fit(*f.records, sdiv(f.unk_408, f.unk_310), sdiv(f.unk_428, f.unk_310), f.lispsm_near_offset,
                       n == 1 ? f.lispsm_far_offset : 0.0f);
    for (int64_t k = 1; k != n; k++) {                                  // B3
        const float s1 = (n - 1 == k) ? f.lispsm_far_offset : 0.0f;    // fcsel eq
        CascadeFitRecord& r = f.records[(uint64_t)k < f.record_count ? k : 0];
        cascade_record_fit(r, sdiv(f.unk_408, f.unk_310), sdiv(f.unk_428, f.unk_310), 0.0f, s1);
    }
}

}  // namespace hr::port::shadow
