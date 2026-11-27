// UNVERIFIED. sun_shadow_lispsm_fit 0x80733be0 with sun_shadow_body_nearest, f_807350e0 and f_834a6160; see the header.
#include "port/shadow/sun_shadow_lispsm_fit.h"

#include <bit>
#include <cstring>

#include "port/math/a64_fused.h"
#include "port/math/look_at.h"
#include "port/math/mtx44_inverse.h"
#include "port/shadow/sun_shadow_cascade_setup.h"

namespace hr::port::shadow {

namespace {

using namespace a64;

constexpr float kMax = std::bit_cast<float>(0x7f7fffffu);
constexpr float kLowest = std::bit_cast<float>(0xff7fffffu);
constexpr float kInf = std::bit_cast<float>(0x7f800000u);
constexpr float kEpsilon = std::bit_cast<float>(0x29cccccdu);       // g_83e604ac
constexpr float kRescaleNeg = std::bit_cast<float>(0x9f13cd3bu);    // g_83e60efc
constexpr float kRescale = std::bit_cast<float>(0x1f13cd3bu);       // g_83e60ccc
constexpr float kRescaleBack = std::bit_cast<float>(0x5fddb3d6u);   // g_83e610e0
constexpr float kFltEpsilon = std::bit_cast<float>(0x34000000u);    // movi v.2s, #0x34, lsl #24
constexpr int32_t kTypeTable[3] = {0, 1, 2};                        // [g_84ca2d48] = 0x83f0f780

using Row = float[4];

/// the list the body's walkers read: lists[current] when current <u 2, else lists[0]
const ShadowBodyPolygonList& current_list(const ShadowBody& b) {
    return b.current < 2u ? b.lists[b.current] : b.lists[0];
}

/// out[k] = R3[k]·c[3] + (R2[k]·c[2] + (R1[k]·c[1] + R0[k]·c[0])): fmul, fmla, fmla, fmla by element
void lin4(const Row R0, const Row R1, const Row R2, const Row R3, const float c[4], float out[4]) {
    for (int k = 0; k < 4; k++)
        out[k] = fmadd(R3[k], c[3], fmadd(R2[k], c[2], fmadd(R1[k], c[1], fmul(R0[k], c[0]))));
}

/// The identity-times-X product the engine keeps with its zero terms (B31, B45): rows 0..3 of I·X
void identity_times(const Row X0, const Row X1, const Row X2, const Row X3, float out[4][4]) {
    for (int k = 0; k < 4; k++) {
        float t = fmul(X0[k], 0.0f);                                     // fmul v, X0, 0
        out[1][k] = fadd(X1[k], t);
        out[0][k] = fmadd(0.0f, X3[k], fmadd(0.0f, X2[k], fmadd(0.0f, X1[k], X0[k])));
        t = fmadd(0.0f, X1[k], t);
        out[2][k] = fadd(X2[k], t);
        t = fmadd(0.0f, X2[k], t);
        out[3][k] = fadd(X3[k], t);
        out[1][k] = fmadd(0.0f, X3[k], fmadd(0.0f, X2[k], out[1][k]));
        out[2][k] = fmadd(0.0f, X3[k], out[2][k]);
    }
}

/// A row times a 3x4 (as 4x4 with the row (0, 0, 0, 1)): fmul / fmla by element over the rows, then (0, 0, 0, c3) +
void row_times_34(const float c[4], const float* M, float out[4]) {
    for (int k = 0; k < 4; k++) {
        const float s = fmadd(M[8 + k], c[2], fmadd(M[4 + k], c[1], fmul(M[k], c[0])));
        out[k] = fadd(k == 3 ? c[3] : 0.0f, s);
    }
}

/// The plain box fit (B1..B21 with B53..B59) on the light projection P (rows)
void box_fit(CascadeFitRecord& r, const float P[4][4], int32_t type, const int32_t x3[2], uint32_t depth_mode) {
    const ShadowBodyPolygonList& list = current_list(r.body);
    if (list.count < 1) return;                                          // b.lt B21
    const float* V = r.light_view;
    float minX = kMax, minY = kMax, minZ = kMax, maxX = kLowest, maxY = kLowest, maxZ = kLowest;
    const uint64_t polys = static_cast<uint32_t>(list.count);
    for (uint64_t pi = 0; pi != polys; pi++) {
        const ShadowBodyPolygon* poly = list.items[pi < list.capacity ? pi : 0];
        if (poly->count < 1) continue;
        const uint64_t verts = static_cast<uint32_t>(poly->count);
        for (uint64_t vi = 0; vi != verts; vi++) {
            const float* p = poly->vertices[vi < poly->capacity ? vi : 0];
            const float x = p[0], y = p[1], z = p[2];
            const float vx = fadd(V[3], fmadd(V[2], z, fmadd(V[0], x, fmul(y, V[1]))));
            const float vy = fadd(V[7], fmadd(V[6], z, fmadd(V[4], x, fmul(y, V[5]))));
            const float vz = fadd(V[11], fmadd(V[10], z, fmadd(V[8], x, fmul(y, V[9]))));
            const float w = fadd(P[3][3], fmadd(P[3][2], vz, fmadd(P[3][0], vx, fmul(P[3][1], vy))));
            float o[3];
            for (int k = 0; k < 3; k++)
                o[k] = fadd(fdiv(P[k][3], w),
                            fmadd(fdiv(P[k][2], w), vz, fmadd(fdiv(P[k][0], w), vx, fmul(vy, fdiv(P[k][1], w)))));
            if (minX > o[0]) minX = o[0];                                // fcsel gt
            if (minY > o[1]) minY = o[1];
            if (minZ > o[2]) minZ = o[2];
            if (maxX < o[0]) maxX = o[0];                                // fcsel mi
            if (maxY < o[1]) maxY = o[1];
            if (maxZ < o[2]) maxZ = o[2];
        }
    }
    if (minX > maxX || minY > maxY || minZ > maxZ) return;               // b.gt B21 (B7..B9)

    const bool snap = type == 2 && (r.fit_type & 1u);                    // B53; tbnz w9, #0
    float ex = fsub(maxX, minX), ey = fsub(maxY, minY), ez = fsub(maxZ, minZ);
    float off_y, scale_y;                                                // s19, s20
    if (!snap) {
        r.fit_offset[0] = 0.0f;                                          // B13
        r.fit_scale[0] = 1.0f;
        if (ex <= 0.0f) ex = 1.0f;                                       // b.ls (NaN not taken)
        if (ey <= 0.0f) ey = 1.0f;
        if (ez <= 0.0f) ez = 1.0f;
        scale_y = 1.0f, off_y = 0.0f;
    } else {                                                             // B54
        const float diam = r.body.diameter;                              // R+0x12c
        const float cx = fmul(fadd(maxX, minX), 0.5f), cy = fmul(fadd(maxY, minY), 0.5f);
        const float ex1 = (ex > 0.0f || is_nan(ex)) ? ex : 1.0f;         // fcsel hi (NaN taken)
        const float ey1 = (ey > 0.0f || is_nan(ey)) ? ey : 1.0f;
        ez = (ez > 0.0f || is_nan(ez)) ? ez : 1.0f;
        const float h = fmul(diam, 0.5f);
        const float lowX = fsub(cx, h), lowY = fsub(cy, h);
        maxX = fadd(cx, h), maxY = fadd(cy, h);
        scale_y = fdiv(ey, ey1);
        const float ox = fdiv(fsub(minX, lowX), ex1);
        off_y = fdiv(fsub(minY, lowY), ey1);
        const float sx = fdiv(ex, ex1);
        r.fit_offset[0] = ox;                                            // R+0x618
        r.fit_scale[0] = sx;                                             // R+0x620
        ex = ex1, ey = ey1, minX = lowX, minY = lowY;
    }
    // B17
    const float nmaxX = fneg(maxX), nmaxY = fneg(maxY), nmaxZ = fneg(maxZ);
    const float tx = fdiv(minX, ex);
    r.fit_offset[1] = off_y;                                             // R+0x61c
    r.fit_scale[1] = scale_y;                                            // R+0x624
    const float ty = fdiv(minY, ey), tz = fdiv(minZ, ez);
    const float ux = fdiv(nmaxX, ex);
    const float uy = fsub(fdiv(nmaxY, ey), ty);
    float f0[4] = {fdiv(2.0f, ex), 0.0f, 0.0f, fsub(ux, tx)};
    float f1[4] = {0.0f, fdiv(2.0f, ey), 0.0f, uy};
    const float f2_3 = fsub(fdiv(nmaxZ, ez), tz);
    const float f2_2 = fdiv(2.0f, ez);
    if (snap) {                                                          // B58
        const float hx = fmul(scvtf_s(x3[0]), 0.5f), hy = fmul(scvtf_s(x3[1]), 0.5f);
        auto snapped = [](float v) {                                     // fcvtzs, scvtf, fcmp, fccmp #0 ne, cset lt
            const int32_t t = fcvtzs_w(v);
            const bool lt = v != scvtf_s(t) && !(v >= 0.0f);             // unordered: ne, then lt
            return scvtf_s(static_cast<int32_t>(static_cast<uint32_t>(t) - (lt ? 1u : 0u)));
        };
        const float sx = fmul(hx, f0[3]);
        const float sy = fmul(hy, f1[3]);
        f0[3] = fdiv(snapped(sx), hx);
        f1[3] = fdiv(snapped(sy), hy);
    }
    // B18: F·P (rows f0, f1, (0, 0, f2_2, f2_3), (0, 0, 0, 1) with their zero terms)
    float FP[4][4];
    lin4(P[0], P[1], P[2], P[3], f0, FP[0]);
    lin4(P[0], P[1], P[2], P[3], f1, FP[1]);
    for (int k = 0; k < 4; k++) {
        const float t = fmadd(0.0f, P[1][k], fmul(P[0][k], 0.0f));      // v5 = P0·0; fmla v5, 0, P1
        FP[2][k] = fmadd(P[3][k], f2_3, fmadd(P[2][k], f2_2, t));
        FP[3][k] = fadd(P[3][k], fmadd(0.0f, P[2][k], t));
    }
    // B19 / B59 / B20: the depth row
    const float d[4] = {0.0f, 0.0f, depth_mode == 1 ? 0.5f : 1.0f, depth_mode == 1 ? 0.5f : 0.0f};
    float out[4][4];
    for (int k = 0; k < 4; k++) {
        float v7 = fmul(FP[0][k], 0.0f);
        float v16 = fadd(FP[1][k], v7);
        v7 = fmadd(0.0f, FP[1][k], v7);
        out[0][k] = fmadd(0.0f, FP[3][k], fmadd(0.0f, FP[2][k], fmadd(0.0f, FP[1][k], FP[0][k])));
        out[2][k] = fmadd(FP[3][k], d[3], fmadd(FP[2][k], d[2], fmadd(FP[1][k], d[1], fmul(FP[0][k], d[0]))));
        out[1][k] = fmadd(0.0f, FP[3][k], fmadd(0.0f, FP[2][k], v16));
        v7 = fmadd(0.0f, FP[2][k], v7);
        out[3][k] = fadd(FP[3][k], v7);
    }
    std::memcpy(r.planes_view, r.light_view, sizeof r.planes_view);     // R+0x238
    std::memcpy(r.planes_proj, out, sizeof r.planes_proj);              // R+0x268
}

}  // namespace

namespace {
/// sun_shadow_body_nearest's caller-saved registers at its return when it reached a vertex (the B60 residue)
struct NearestRegs {
    bool touched = false;
    float s25 = 0, s26 = 0, s27 = 0, s28 = 0, s29 = 0, s30 = 0, s31 = 0;
};
void nearest_impl(const ShadowBody& body, float tol, const float M[12], float out[3], NearestRegs* regs) {
    const ShadowBodyPolygonList& list = current_list(body);
    if (list.count < 1) {                                                // B11
        out[0] = out[1] = out[2] = kLowest;
        return;
    }
    const float ntol = fneg(tol);
    float n = 0.0f, bx = kLowest, by = kLowest, bz = kLowest;
    const uint64_t polys = static_cast<uint32_t>(list.count);
    for (uint64_t pi = 0; pi != polys; pi++) {
        const ShadowBodyPolygon* poly = list.items[pi < list.capacity ? pi : 0];
        if (poly->count < 1) continue;
        const uint64_t verts = static_cast<uint32_t>(poly->count);
        if (regs) regs->touched = true, regs->s25 = M[10], regs->s26 = M[11];   // B3: ldp s25, s26, [x1, #0x28]
        for (uint64_t vi = 0; vi != verts; vi++) {
            const float* p = poly->vertices[vi < poly->capacity ? vi : 0];
            const float x = p[0], y = p[1], z = p[2];
            const float px = fadd(M[3], fmadd(M[2], z, fmadd(M[0], x, fmul(M[1], y))));
            const float py = fadd(M[7], fmadd(M[6], z, fmadd(M[4], x, fmul(M[5], y))));
            const float pz = fadd(M[11], fmadd(M[10], z, fmadd(M[8], x, fmul(M[9], y))));
            const float dz = fsub(bz, pz);
            if (regs) regs->s27 = px, regs->s28 = py, regs->s29 = pz, regs->s30 = dz, regs->s31 = z;
            if (dz >= ntol && dz <= tol) {                               // fcmp, fccmp #2 ge, b.ls B7
                const float sx = fmul(n, bx), sy = fmul(n, by), sz = fmul(n, bz);
                n = fadd(n, 1.0f);
                const float ax = fadd(sx, px);
                const float inv = fdiv(1.0f, n);
                const float ay = fadd(sy, py), az = fadd(sz, pz);
                bx = fmul(inv, ax), by = fmul(inv, ay), bz = fmul(inv, az);
                if (regs) regs->s27 = inv;                                 // fdiv s27, s6, s5
            } else if (pz > bz) {                                        // b.le B8 (NaN taken)
                n = 1.0f, bx = px, by = py, bz = pz;
            }
        }
    }
    out[0] = bx, out[1] = by, out[2] = bz;
}

}  // namespace

void shadow_body_nearest(const ShadowBody& body, float tol, const float M[12], float out[3]) {
    nearest_impl(body, tol, M, out, nullptr);
}

void shadow_body_light_box(const ShadowBody& body, float box[6], const float P[16], const float V[12]) {
    if (current_list(body).count < 1) return;                            // B0
    for (int64_t pi = 0;; ) {
        const ShadowBodyPolygonList& list = current_list(body);
        const ShadowBodyPolygon* poly = list.items[static_cast<uint64_t>(pi) < list.capacity ? pi : 0];
        if (poly->count >= 1) {
            for (int64_t vi = 0;; ) {
                const float* p = poly->vertices[static_cast<uint64_t>(vi) < poly->capacity ? vi : 0];
                const float x = p[0], y = p[1], z = p[2];
                const float vx = fadd(V[3], fmadd(V[2], z, fmadd(V[0], x, fmul(y, V[1]))));
                const float vy = fadd(V[7], fmadd(V[6], z, fmadd(V[4], x, fmul(y, V[5]))));
                const float vz = fadd(V[11], fmadd(V[10], z, fmadd(V[8], x, fmul(y, V[9]))));
                const float w = fadd(P[15], fmadd(P[14], vz, fmadd(P[12], vx, fmul(vy, P[13]))));
                float o[3];
                for (int k = 0; k < 3; k++) {
                    const float* R = P + 4 * k;
                    o[k] = fadd(fdiv(R[3], w), fmadd(fdiv(R[2], w), vz, fmadd(fdiv(R[0], w), vx, fmul(vy, fdiv(R[1], w)))));
                }
                if (box[0] > o[0]) box[0] = o[0];                        // b.gt
                if (box[1] > o[1]) box[1] = o[1];
                if (box[2] > o[2]) box[2] = o[2];
                if (box[3] < o[0]) box[3] = o[0];                        // b.mi
                if (box[4] < o[1]) box[4] = o[1];
                if (box[5] < o[2]) box[5] = o[2];
                vi++;
                if (!(vi < static_cast<int64_t>(poly->count))) break;    // ldrsw; b.lt
            }
        }
        pi++;
        if (!(pi < static_cast<int64_t>(current_list(body).count))) break;   // B19: ldrsw; b.lt
    }
}

void frustum_proj_matrix(float near, float far, float top, float bottom, float left, float right,
                         uint32_t depth_mode, float m[16]) {
    const float rl = fdiv(1.0f, fsub(right, left));
    m[1] = 0.0f;
    m[0] = fmul(near, fadd(rl, rl));
    m[3] = 0.0f;
    m[2] = fmul(fadd(right, left), rl);
    const float tb = fdiv(1.0f, fsub(top, bottom));
    m[4] = 0.0f;
    m[5] = fmul(near, fadd(tb, tb));
    m[7] = 0.0f;
    m[6] = fmul(fadd(bottom, top), tb);
    m[8] = m[9] = 0.0f;
    m[10] = m[11] = 0.0f;                                                // the caller's memset (other modes)
    const float s2 = fdiv(1.0f, fsub(far, near));                        // +0xa == 0: s0 near, s1 far
    if (depth_mode == 0) {                                               // +0xb == 2: the global's word
        m[10] = fnmul(fadd(near, far), s2);
        m[11] = fmul(fmul(fmul(far, -2.0f), s2), near);
    } else if (depth_mode == 1) {
        const float s1 = fnmul(far, s2);
        m[10] = s1;
        m[11] = fmul(s1, near);
    }
    m[12] = m[13] = 0.0f;
    m[14] = -1.0f;
    m[15] = 0.0f;
}

void lispsm_fit(CascadeFitRecord& r, const float CV[12], uint32_t w2, const int32_t x3[2], float a0, float a1,
                uint32_t depth_mode, const LispsmFitResidue& res) {
    float P[4][4];
    std::memcpy(P, r.light_proj, sizeof P);                              // q21 q20 q19 q18
    const int32_t type = kTypeTable[w2 < 3u ? w2 : 0u];
    if (type != 0) {
        box_fit(r, P, type, x3, depth_mode);
        return;
    }
    float NP[4][4];
    const bool warped = [&]() -> bool {
        // B22: L = unit(-camera row 2)
        float lx, ly, lz;
        {
            const float c8 = CV[8], c9 = CV[9], c10 = CV[10];
            const float len = fsqrt(fmadd(c10, c10, fmadd(c8, c8, fmul(c9, c9))));
            if (len <= kEpsilon) {                                       // b.ls B46
                lx = ly = lz = 0.0f;
            } else if (len == kInf) {                                    // B50
                const float y = fmul(c9, kRescaleNeg), x = fmul(c8, kRescaleNeg), z = fmul(c10, kRescaleNeg);
                const float inv = fdiv(1.0f, fsqrt(fmadd(z, z, fmadd(x, x, fmul(y, y)))));
                lx = fmul(x, inv), ly = fmul(y, inv), lz = fmul(z, inv);
            } else {                                                     // B24
                const float inv = fdiv(1.0f, len);
                lx = fmul(inv, fneg(c8)), ly = fmul(inv, fneg(c9)), lz = fmul(inv, fneg(c10));
            }
        }
        // B25: the nearest point and the view's inverse
        const float* LV = r.light_view;
        float near[3];
        float i00, i01, i02, i0t, i10, i11, i12, i1t, i20, i21, i22, i2t;
        NearestRegs nr;
        {
            float copy[12];
            std::memcpy(copy, CV, sizeof copy);
            nearest_impl(r.body, r.same_point_epsilon, copy, near, &nr);
        }
        {
            const float c00 = fmadd(CV[5], CV[10], fnmul(CV[6], CV[9]));
            const float c01 = fmadd(CV[6], CV[8], fnmul(CV[10], CV[4]));
            const float c02 = fmadd(CV[4], CV[9], fnmul(CV[5], CV[8]));
            // B60 (det == 0) keeps the registers: s17 holds CV[2] and s16 c02 from B25, s25..s31 what
            // sun_shadow_body_nearest left (the entry's when it reached no vertex), s14 / s15 the entry's
            const NearestRegs e = nr.touched ? nr : NearestRegs{false, res.s25, res.s26, res.s27, res.s28, res.s29,
                                                                res.s30, res.s31};
            i00 = e.s25, i01 = e.s27, i02 = e.s26, i0t = e.s30;
            i10 = e.s28, i11 = e.s29, i12 = CV[2], i1t = res.s15;
            i20 = c02, i21 = res.s14, i22 = e.s31, i2t = res.sp_bc;
            const float det = fmadd(CV[2], c02, fmadd(CV[0], c00, fmul(CV[1], c01)));
            if (!(det == 0.0f)) {                                        // b.eq B60
                const float inv = fdiv(1.0f, det);
                i00 = fmul(c00, inv);
                i20 = fmul(c02, inv);
                i01 = fnmul(fmadd(CV[1], CV[10], fnmul(CV[2], CV[9])), inv);
                i02 = fmul(fmadd(CV[1], CV[6], fnmul(CV[2], CV[5])), inv);
                i10 = fnmul(fmadd(CV[4], CV[10], fmul(CV[8], fneg(CV[6]))), inv);
                i11 = fmul(fmadd(CV[0], CV[10], fnmul(CV[2], CV[8])), inv);
                i12 = fnmul(fmadd(CV[0], CV[6], fnmul(CV[2], CV[4])), inv);
                i21 = fnmul(fmadd(CV[0], CV[9], fnmul(CV[1], CV[8])), inv);
                i22 = fmul(fmadd(CV[0], CV[5], fnmul(CV[1], CV[4])), inv);
                i0t = fmsub(i02, CV[11], fmsub(i00, CV[3], fnmul(CV[7], i01)));
                i1t = fmsub(i12, CV[11], fmsub(i10, CV[3], fnmul(CV[7], i11)));
                i2t = fmsub(i22, CV[11], fmsub(i20, CV[3], fnmul(CV[7], i21)));
            }
        }
        // B27: L through the light view and projection, then its post-projection xy
        const float ax = fadd(LV[3], fmadd(LV[2], lz, fmadd(LV[0], lx, fmul(ly, LV[1]))));
        const float ay = fadd(LV[7], fmadd(LV[6], lz, fmadd(LV[4], lx, fmul(ly, LV[5]))));
        const float az = fadd(LV[11], fmadd(LV[10], lz, fmadd(LV[8], lx, fmul(ly, LV[9]))));
        const float w = fadd(P[3][3], fmadd(az, P[3][2], fmadd(P[3][0], ax, fmul(ay, P[3][1]))));
        float pr[3];
        for (int k = 0; k < 3; k++)
            pr[k] = fadd(fdiv(P[k][3], w), fmadd(fdiv(P[k][2], w), az, fmadd(fdiv(P[k][0], w), ax, fmul(ay, fdiv(P[k][1], w)))));
        const float X = pr[0], Y = pr[1], Z = pr[2];
        const float w2v = fadd(fmadd(Z, 0.0f, fmadd(X, 0.0f, fmul(Y, 0.0f))), 1.0f);
        const float zi = fdiv(0.0f, w2v), oi = fdiv(1.0f, w2v);
        const float e2 = fadd(zi, fmadd(zi, Z, fmadd(oi, X, fmul(Y, zi))));
        const float e3 = fadd(zi, fmadd(zi, Z, fmadd(zi, X, fmul(Y, oi))));
        float len = fsqrt(fmadd(e3, e3, fmadd(e2, e2, 0.0f)));
        if (len <= kEpsilon) return false;                               // b.ls B1
        float s8, s9, s0;
        if (len == kInf) {                                               // B51
            const float x = fmul(e2, kRescale), y = fmul(e3, kRescale);
            const float l2 = fsqrt(fmadd(y, y, fmadd(x, x, 0.0f)));
            s0 = fdiv(1.0f, l2);
            s8 = fmul(x, s0), s9 = fmul(y, s0);
            len = fmul(l2, kRescaleBack);
        } else {                                                         // B29
            s0 = fdiv(1.0f, len);
            s8 = fmul(e2, s0), s9 = fmul(e3, s0);
        }
        if (!(len > 0.0f)) return false;                                 // b.le B1 (NaN taken)

        // B31: Q = I·P, A = Q·LV (rows 0, 2, 1, 3 of Q), the LookAt, M, G, H
        float Q[4][4];
        identity_times(P[0], P[1], P[2], P[3], Q);
        float A0[4], A1[4], A2[4], A3[4];
        row_times_34(Q[0], LV, A0);
        row_times_34(Q[2], LV, A1);                                      // [sp+0x60]
        row_times_34(Q[1], LV, A2);                                      // [sp+0x70]
        row_times_34(Q[3], LV, A3);                                      // [sp+0xc0]
        float LA[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};              // memcpy from g_84c9dee0
        {
            math::LookAtInput cam;
            cam.up[0] = 0.0f, cam.up[1] = 1.0f, cam.up[2] = 0.0f;        // sp+0x1b0 (0, 1), sp+0x1b8 0
            const float at[3] = {fadd(s8, 0.0f), fadd(fmul(s0, 0.0f), 0.0f), fadd(s9, 0.0f)};
            for (int k = 0; k < 3; k++) cam.eye[k] = 0.0, cam.at[k] = fcvt_d(at[k]);
            math::look_at_camera_update(cam, LA);
        }
        std::memcpy(r.warp_view, LA, sizeof r.warp_view);                // R+0x1c8
        float M[16];
        for (int i = 0; i < 3; i++)
            for (int k = 0; k < 4; k++)
                M[4 * i + k] = fmadd(A3[k], LA[4 * i + 3], fmadd(A2[k], LA[4 * i + 2], fmadd(A1[k], LA[4 * i + 1], fmul(A0[k], LA[4 * i]))));
        std::memcpy(M + 12, A3, sizeof A3);
        static constexpr float C[4][4] = {{1, 0, 0, 0}, {0, 0, 1, 0}, {0, 1, 0, 0}, {0, 0, 0, 1}};   // g_83e40760 ba0 14a0 770
        float G[3][4];
        for (int i = 0; i < 3; i++) lin4(C[0], C[1], C[2], C[3], LA + 4 * i, G[i]);
        float H[16];
        for (int i = 0; i < 3; i++) lin4(P[0], P[1], P[2], P[3], G[i], H + 4 * i);
        std::memcpy(H + 12, Q[3], sizeof Q[3]);
        float box[6] = {kMax, kMax, kMax, kLowest, kLowest, kLowest};
        shadow_body_light_box(r.body, box, H, LV);
        float Mi[16];
        std::memcpy(Mi, res.inverse, sizeof Mi);
        math::mtx44_inverse(Mi, M);

        // the camera direction through Mi (w 0)
        const float d0 = fmadd(Mi[12], 0.0f, fmadd(Mi[8], lz, fmadd(Mi[0], lx, fmul(ly, Mi[4]))));
        const float d1 = fmadd(Mi[13], 0.0f, fmadd(Mi[9], lz, fmadd(Mi[1], lx, fmul(ly, Mi[5]))));
        const float d2 = fmadd(Mi[14], 0.0f, fmadd(Mi[10], lz, fmadd(Mi[2], lx, fmul(ly, Mi[6]))));
        float dl = fsqrt(fmadd(d2, d2, fmadd(d0, d0, fmul(d1, d1))));
        if (dl <= kEpsilon) return false;                                // b.ls B47
        float ux, uy, uz;
        if (dl == kInf) {                                                // B52
            const float y = fmul(d1, kRescale), x = fmul(d0, kRescale), z = fmul(d2, kRescale);
            const float l2 = fsqrt(fmadd(z, z, fmadd(x, x, fmul(y, y))));
            const float inv = fdiv(1.0f, l2);
            ux = fmul(x, inv), uy = fmul(y, inv), uz = fmul(z, inv);
            dl = fmul(l2, kRescaleBack);
        } else {                                                         // B33
            const float inv = fdiv(1.0f, dl);
            ux = fmul(d0, inv), uy = fmul(d1, inv), uz = fmul(d2, inv);
        }
        if (!(dl > 0.0f)) return false;                                  // b.le B47 (NaN taken)

        // B35: the nearest point to world, light view, H
        const float nx = near[0], ny = near[1], nz = near[2];
        const float wx = fadd(i0t, fmadd(i02, nz, fmadd(i00, nx, fmul(ny, i01))));
        const float wy = fadd(fmadd(i12, nz, fmadd(i10, nx, fmul(ny, i11))), i1t);
        const float wz = fadd(i2t, fmadd(i22, nz, fmadd(i20, nx, fmul(ny, i21))));
        const float lvx = fadd(LV[3], fmadd(LV[2], wz, fmadd(LV[0], wx, fmul(wy, LV[1]))));
        const float lvy = fadd(LV[7], fmadd(LV[6], wz, fmadd(LV[4], wx, fmul(wy, LV[5]))));
        const float lvz = fadd(LV[11], fmadd(LV[10], wz, fmadd(LV[8], wx, fmul(wy, LV[9]))));
        const float hw = fadd(Q[3][3], fmadd(lvz, Q[3][2], fmadd(Q[3][0], lvx, fmul(lvy, Q[3][1]))));
        const float hx = fadd(fdiv(H[3], hw), fmadd(fdiv(H[2], hw), lvz, fmadd(fdiv(H[0], hw), lvx, fmul(lvy, fdiv(H[1], hw)))));
        float zc;                                                        // s9
        const float maxZ = box[5], minZ = box[2];
        if (fabs_(uy) > kFltEpsilon) {                                   // b.le B61 (NaN taken)
            const float dp = fadd(fdiv(fmul(lz, wz), dl), fadd(fdiv(fmul(lx, wx), dl), fdiv(fmul(ly, wy), dl)));
            const double d26 = fcvt_d(dp), d27 = fcvt_d(uy);
            if (fabs_(hx) > kFltEpsilon) {                               // b.le B48 (NaN taken)
                const double d25 = fcvt_d(uz);
                const double d23 = fcvt_d(fdiv(ux, uy));
                const double d24 = fcvt_d(hx);
                const double t26 = ddiv(d26, d27);
                const double d28 = fcvt_d(fdiv(maxZ, hx));
                const double t25 = ddiv(dmul(d25, d28), d27);
                zc = fcvt_s(dmsub(dadd(t25, d23), d24, t26));
            } else {                                                     // B48
                const double d24 = ddiv(d26, d27);
                const float s23 = fdiv(fmul(uz, maxZ), uy);
                zc = fcvt_s(dsub(d24, fcvt_d(s23)));
            }
        } else {                                                         // B61
            const float* H1 = H + 4;
            zc = fadd(fdiv(H1[3], hw), fmadd(fdiv(H1[2], hw), lvz, fmadd(fdiv(H1[0], hw), lvx, fmul(lvy, fdiv(H1[1], hw)))));
        }

        // B39: (hx, zc, maxZ) and (hx, zc, minZ) through Mi, then their camera-space z
        const float t21 = fmadd(Mi[12], hx, fmul(Mi[13], zc));
        const float wa = fadd(Mi[15], fmadd(Mi[14], maxZ, t21));
        auto through = [&](float wv, float zz, float out[3]) {
            for (int k = 0; k < 3; k++) {
                const float* R = Mi + 4 * k;
                out[k] = fadd(fdiv(R[3], wv), fmadd(fdiv(R[2], wv), zz, fmadd(fdiv(R[0], wv), hx, fmul(zc, fdiv(R[1], wv)))));
            }
        };
        float pa[3], pb[3];
        through(wa, maxZ, pa);
        const float wb = fadd(Mi[15], fmadd(Mi[14], minZ, t21));
        through(wb, minZ, pb);
        const float za = fadd(CV[11], fmadd(CV[10], pa[2], fmadd(CV[8], pa[0], fmul(CV[9], pa[1]))));
        const float zb = fadd(CV[11], fmadd(CV[10], pb[2], fmadd(CV[8], pb[0], fmul(CV[9], pb[1]))));
        const bool g = zb > za;                                          // fcmp s4, s3; fcsel gt
        const float zsel = g ? minZ : maxZ;                              // s12
        const float z1 = g ? fneg(za) : fneg(zb);                        // s2
        const float z0 = g ? fneg(zb) : fneg(za);                        // s10
        if (za == zb || is_nan(za) || is_nan(zb)) return false;         // b.eq / b.vs B47
        if (fmul(za, zb) <= 0.0f) return false;                          // b.ls B47
        // B42
        const float na = a0 < 0.0f || is_nan(a0) ? fneg(a0) : a0;      // fcsel lt (NaN taken)
        float lo = fadd(na, r.near_distance);
        if (z0 > lo) lo = z0;                                            // fcsel gt
        if (lo < 0.0f) lo = 0.0f;                                        // fcsel mi
        const float nb = a1 < 0.0f || is_nan(a1) ? fneg(a1) : a1;
        float hi = fsub(r.far_distance, nb);
        if (z1 < hi) hi = z1;                                            // fcsel mi
        if (hi < 0.0f) hi = 0.0f;
        const float prod = fmul(lo, hi);
        if (prod < 0.0f || is_nan(prod)) return false;                   // b.lt B47 (NaN taken)
        // B43 / B44
        const float dd = fsub(maxZ, minZ);
        const float k = fdiv(dd, fsub(z1, z0));
        const float n = fmul(k, fadd(z0, fsqrt(prod)));
        const float f = fadd(dd, n);
        if (n == f) return false;                                        // b.eq B47

        // B45: T, the frustum, K = S·Pf, KT = K·T, U = I·KT, W = U·LA, X = C·W, NP = X·P
        const float T[4][4] = {{1, 0, 0, fneg(hx)}, {0, 1, 0, fneg(zc)}, {0, 0, 1, fsub(fneg(zsel), n)}, {0, 0, 0, 1}};
        float Pf[16];
        frustum_proj_matrix(n, f, 1.0f, -1.0f, -1.0f, 1.0f, depth_mode, Pf);
        const float* F0 = Pf;
        const float* F1 = Pf + 4;
        const float* F2 = Pf + 8;
        const float* F3 = Pf + 12;
        float K[4][4];
        for (int j = 0; j < 4; j++) {
            float v5 = fmul(F0[j], 0.0f);
            K[0][j] = fmadd(0.0f, F3[j], fmadd(0.0f, F2[j], fmadd(0.0f, F1[j], F0[j])));
            float v6 = fadd(F1[j], v5);
            v5 = fmadd(0.0f, F1[j], v5);
            K[2][j] = fmadd(0.0f, F3[j], fsub(v5, F2[j]));
            v5 = fmadd(0.0f, F2[j], v5);
            K[1][j] = fmadd(0.0f, F3[j], fmadd(0.0f, F2[j], v6));
            K[3][j] = fadd(F3[j], v5);
        }
        float KT[4][4];
        for (int i = 0; i < 4; i++) lin4(T[0], T[1], T[2], T[3], K[i], KT[i]);
        std::memcpy(r.warp_proj, KT, sizeof r.warp_proj);                // R+0x1f8
        float U[4][4];
        identity_times(KT[0], KT[1], KT[2], KT[3], U);
        float W[4][4];
        row_times_34(U[0], LA, W[0]);
        row_times_34(U[2], LA, W[1]);
        row_times_34(U[1], LA, W[2]);
        row_times_34(U[3], LA, W[3]);
        float X4[4][4];
        for (int i = 0; i < 4; i++) lin4(C[0], C[1], C[2], C[3], W[i], X4[i]);
        for (int i = 0; i < 4; i++) lin4(P[0], P[1], P[2], P[3], X4[i], NP[i]);
        return true;
    }();
    box_fit(r, warped ? NP : P, 0, x3, depth_mode);
}

void sun_shadow_lispsm_fit(CascadeFitRecord& record, float* camera_view, uint32_t w2, const int32_t* x3, float s0,
                           float s1) {
    lispsm_fit(record, camera_view, w2, x3, s0, s1, graphics_depth_mode(), LispsmFitResidue{});
}

}  // namespace hr::port::shadow
