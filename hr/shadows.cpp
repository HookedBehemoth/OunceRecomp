// The sun's shadow setup (shadows.h; the reference: work/handover/tools/shadow_cascade_fit.py).
#include "shadows.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "layouts.h"
#include "sky.h"

namespace hr {

namespace {
void mul44(const float a[16], const float b[16], float out[16]) {
    float r[16];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[4 * i + k] * b[4 * k + j];
            r[4 * i + j] = s;
        }
    std::memcpy(out, r, sizeof r);
}
void to44(const float m[12], float out[16]) {
    std::memcpy(out, m, 12 * sizeof(float));
    out[12] = out[13] = out[14] = 0, out[15] = 1;
}
/// The inverse of an affine 3x4 whose 3x3 is a rotation (a view matrix)
void inverse_rigid(const float m[12], float out[16]) {
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) out[4 * r + c] = m[4 * c + r];
    for (int r = 0; r < 3; r++) out[4 * r + 3] = -(out[4 * r] * m[3] + out[4 * r + 1] * m[7] + out[4 * r + 2] * m[11]);
    out[12] = out[13] = out[14] = 0, out[15] = 1;
}
void apply3(const float m[12], const double p[3], double out[3]) {
    for (int r = 0; r < 3; r++) out[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
}
/// Per axis, the points' [min, max] to [-1, 1]; sign -1 maps the max to -1 (the script's fit)
void fit(const double (*p)[3], int n, const int sign[3], double out[16]) {
    std::fill(out, out + 16, 0.0);
    out[15] = 1;
    for (int i = 0; i < 3; i++) {
        double lo = p[0][i], hi = p[0][i];
        for (int k = 1; k < n; k++) lo = std::min(lo, p[k][i]), hi = std::max(hi, p[k][i]);
        const double s = 2 / (hi - lo);
        out[5 * i] = sign[i] * s;
        out[4 * i + 3] = -sign[i] * s * (hi + lo) / 2;
    }
}
void mul44d(const double a[16], const double b[16], double out[16]) {
    double r[16];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            double s = 0;
            for (int k = 0; k < 4; k++) s += a[4 * i + k] * b[4 * k + j];
            r[4 * i + j] = s;
        }
    std::memcpy(out, r, sizeof r);
}
/// f_807352f0 0x80735318..0x80735cc8: the frustum slice [d_near, d_far] as 8 world corners, in float32 with the code's
/// fused multiply-adds: NDC z = (P23 - d P22) / (P33 - d P32) (fmsub, fdiv), the NDC corners (-1, -1), (1, -1), (1, 1),
/// (-1, 1) through math_mtx44_inverse(proj) with the divide by w per element, then through the view's 3x4 cofactor
/// inverse. False: a zero determinant (the code then leaves the body unset)
bool slice_corners(const float view[12], const float proj[16], float d_near, float d_far, float out[8][3]) {
    float ip[16];
    if (!mtx44_inverse(proj, ip)) return false;
    const float* m = view;
    // (the 3x4 inverse, 0x807353a8..0x8073549c)
    const float c00 = std::fma(m[5], m[10], -(m[6] * m[9]));
    const float c01 = std::fma(m[6], m[8], -(m[10] * m[4]));
    const float c02 = std::fma(m[4], m[9], -(m[5] * m[8]));
    const float det = std::fma(m[2], c02, std::fma(m[0], c00, m[1] * c01));
    if (det == 0) return false;
    const float r = 1.0f / det;
    float iv[12];
    iv[0] = c00 * r;
    iv[1] = -(std::fma(m[1], m[10], -(m[2] * m[9])) * r);
    iv[2] = std::fma(m[1], m[6], -(m[2] * m[5])) * r;
    iv[4] = -(std::fma(m[4], m[10], m[8] * -m[6]) * r);
    iv[5] = std::fma(m[0], m[10], -(m[2] * m[8])) * r;
    iv[6] = -(std::fma(m[0], m[6], -(m[2] * m[4])) * r);
    iv[8] = c02 * r;
    iv[9] = -(std::fma(m[0], m[9], -(m[1] * m[8])) * r);
    iv[10] = std::fma(m[0], m[5], -(m[1] * m[4])) * r;
    for (int i = 0; i < 3; i++)   // (fnmul, fmsub, fmsub)
        iv[4 * i + 3] = std::fma(-iv[4 * i + 2], m[11], std::fma(-iv[4 * i], m[3], -(m[7] * iv[4 * i + 1])));
    // (0x80735364..0x8073537c: the NDC depths)
    const float zn = std::fma(-proj[10], d_near, proj[11]) / std::fma(-proj[14], d_near, proj[15]);
    const float zf = std::fma(-proj[10], d_far, proj[11]) / std::fma(-proj[14], d_far, proj[15]);
    static const float xy[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (int i = 0; i < 8; i++) {
        const float x = xy[i & 3][0], y = xy[i & 3][1], z = i < 4 ? zn : zf;
        // (0x807354dc..0x80735550: w, then each element over w, x and z by fmadd)
        const float w = ip[15] + std::fma(ip[14], z, std::fma(ip[12], x, ip[13] * y));
        float v[3];
        for (int k = 0; k < 3; k++)
            v[k] = ip[4 * k + 3] / w + std::fma(ip[4 * k + 2] / w, z, std::fma(ip[4 * k] / w, x, y * (ip[4 * k + 1] / w)));
        // (0x80735b18..: world = t + fmadd(r2, vz, fmadd(r0, vx, r1 vy)))
        for (int k = 0; k < 3; k++)
            out[i][k] = iv[4 * k + 3] + std::fma(iv[4 * k + 2], v[2], std::fma(iv[4 * k], v[0], iv[4 * k + 1] * v[1]));
    }
    return true;
}
}  // namespace

namespace {
/// A vector normalised as the code does it (|v| <= 9.094947e-13 (g_83e604ac): zero; an infinite length is not ported: abort)
bool unit3(const float v[3], float out[3]) {
    const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(l > 9.094947e-13f)) return out[0] = out[1] = out[2] = 0, false;
    if (std::isinf(l)) {
        std::fprintf(stderr, "cascade_planes_build: an infinite edge (the code's rescale is not ported)\n");
        std::abort();
    }
    const float r = 1.0f / l;
    for (int k = 0; k < 3; k++) out[k] = v[k] * r;
    return true;
}
float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void cross3(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1], out[1] = a[2] * b[0] - a[0] * b[2], out[2] = a[0] * b[1] - a[1] * b[0];
}
/// cascade_planes_build 0x80731c40: the planes of an NDC box's faces (x, y = +-1, z = z0 / z1) through the inverse
/// projection and the inverse view, into R+0x490 / R+0x494 (count, planes; the code writes slot 0 past 24). L: the light
/// direction (extrude: drop the faces with n.L <= -0.001 and add each face's side plane along L). The corners' order and
/// the face table (0x83f498ac: {P0, B, A, D} per face) are the code's; the inverses' rounding is not (math_mtx44_inverse
/// f_802a5b60 for the projection, the transpose for the rigid view, where the code inlines its own cofactors)
void cascade_planes_build(float z0, float z1, const float view[12], const float proj[16], const float* L, bool extrude, int& count,
                          float planes[SunShadow::kMaxPlanes][4]) {
    // (0x80731ff8..0x80732184: corners 0 (-1, -1, z1), 1 (1, -1, z1), 2 (1, -1, z0), 3 (-1, -1, z0), 4 (-1, 1, z1),
    // 5 (1, 1, z1), 6 (1, 1, z0), 7 (-1, 1, z0), each through the inverse projection (divided by w) and the inverse view)
    static const float ndc[8][3] = {{-1, -1, 1}, {1, -1, 1}, {1, -1, 0}, {-1, -1, 0}, {-1, 1, 1}, {1, 1, 1}, {1, 1, 0}, {-1, 1, 0}};
    float ip[16];
    if (!mtx44_inverse(proj, ip)) {
        std::fprintf(stderr, "cascade_planes_build: a singular projection\n");
        std::abort();
    }
    float wv[12];   // (the view's inverse: a rigid 3x4)
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) wv[4 * r + c] = view[4 * c + r];
        wv[4 * r + 3] = -(view[r] * view[3] + view[4 + r] * view[7] + view[8 + r] * view[11]);
    }
    float c[8][3];
    for (int i = 0; i < 8; i++) {
        const float x = ndc[i][0], y = ndc[i][1], z = ndc[i][2] != 0 ? z1 : z0;
        const float w = ip[15] + std::fma(ip[14], z, std::fma(ip[12], x, ip[13] * y));
        float v[3];
        for (int k = 0; k < 3; k++) v[k] = ip[4 * k + 3] / w + std::fma(ip[4 * k + 2] / w, z, std::fma(ip[4 * k] / w, x, y * (ip[4 * k + 1] / w)));
        for (int k = 0; k < 3; k++) c[i][k] = wv[4 * k + 3] + std::fma(wv[4 * k + 2], v[2], std::fma(wv[4 * k], v[0], wv[4 * k + 1] * v[1]));
    }
    static const int face[6][4] = {{3, 7, 6, 2}, {1, 5, 4, 0}, {0, 4, 7, 3}, {2, 6, 5, 1}, {7, 4, 5, 6}, {2, 1, 0, 3}};
    const float ctr[3] = {(c[0][0] + c[6][0]) * 0.5f, (c[0][1] + c[6][1]) * 0.5f, (c[0][2] + c[6][2]) * 0.5f};
    const auto unitish = [](const float n[3]) { return std::fabs(n[0] * n[0] + n[1] * n[1] + n[2] * n[2] - 1.0f) <= 1.1920929e-06f; };
    // (merge a plane into one whose normal agrees (|n.m - 1| <= 1.1920929e-06), keeping the larger d, else append it)
    const auto add = [&](const float n[3], float d) {
        for (int i = 0; i < count; i++) {
            float* p = planes[i < SunShadow::kMaxPlanes ? i : 0];
            if (std::fabs(n[1] * p[1] + p[0] * n[0] + p[2] * n[2] - 1.0f) <= 1.1920929e-06f) {
                p[3] = std::max(d, p[3]);
                return;
            }
        }
        float* p = planes[count < SunShadow::kMaxPlanes ? count : 0];
        p[0] = n[0], p[1] = n[1], p[2] = n[2], p[3] = d;
        count++;
    };
    for (const auto& f : face) {
        const float* p0 = c[f[0]];
        const float* pb = c[f[1]];
        const float* pa = c[f[2]];
        const float* pd = c[f[3]];
        float e1[3], e2[3], n[3], t[3];
        const float da[3] = {pa[0] - p0[0], pa[1] - p0[1], pa[2] - p0[2]}, db[3] = {pb[0] - p0[0], pb[1] - p0[1], pb[2] - p0[2]};
        unit3(da, e1), unit3(db, e2);
        cross3(e1, e2, t);
        if (!unit3(t, n) || !unitish(n)) continue;
        float d = dot3(n, p0);
        if (d < dot3(n, ctr)) {   // (turned so that the box centre (corners 0 and 6) is inside)
            for (float& v : n) v = -v;
            d = -d;
        }
        if (!L || n[0] * L[0] + n[1] * L[1] + n[2] * L[2] > -0.001f) add(n, d);
        if (!extrude) continue;
        // (0x807324a0..0x807326dc: the side plane through the face's edge along L: s = normalize(normalize(L x n) x L),
        // d = the largest s.p over the face's corners, kept when all 8 corners have s.p <= d)
        float u[3], s[3];
        cross3(L, n, t), unit3(t, u);
        cross3(u, L, t);
        if (!unit3(t, s) || !unitish(s)) continue;
        float sd = std::max(dot3(s, pb), dot3(s, p0));
        sd = std::max(sd, dot3(s, pa));
        sd = std::max(sd, dot3(s, pd));
        bool all = true;
        for (int i = 0; i < 8 && all; i++) all = dot3(s, c[i]) <= sd;
        if (all) add(s, sd);
    }
}
}  // namespace

bool cascade_sphere_in(const SunShadow& s, int k, const float c[3], float r) {
    for (int i = 0; i < s.plane_count[k] && i < SunShadow::kMaxPlanes; i++) {
        const float* p = s.planes[k][i];
        if (p[0] * c[0] + p[1] * c[1] + p[2] * c[2] - p[3] > r) return false;
    }
    return true;
}

void sun_light_basis(const float main_view[12], const float travel[3], float out[12]) {
    float z[3] = {-travel[0], -travel[1], -travel[2]};
    const float zl = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    for (float& v : z) v /= zl > 0 ? zl : 1;
    const float f[3] = {-main_view[8], -main_view[9], -main_view[10]};
    const float fz = f[0] * z[0] + f[1] * z[1] + f[2] * z[2];
    float y[3] = {f[0] - fz * z[0], f[1] - fz * z[1], f[2] - fz * z[2]};
    const float yl = std::sqrt(y[0] * y[0] + y[1] * y[1] + y[2] * y[2]);
    for (float& v : y) v /= yl > 0 ? yl : 1;
    const float x[3] = {y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0]};
    const float* rows[3] = {x, y, z};
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) out[4 * r + c] = rows[r][c];
        out[4 * r + 3] = 0;
    }
}

void sun_shadow_setup(const ShadowCamera& cam, const float travel[3], SunShadow& s) {
    // (the splits, sun_shadow_split_update f_80492370 (from scene_env_procedural_update) with the shadow quality object's
    // constants (env+0xb30: sun_shadow_quality_ctor f_80ddda00, sun_shadow_quality_reset f_80ea27b0; C):
    // s0 = min(2, max(near, 0.1)), s1 = min(focus, 400) + 4 x 1.5, far = max(s1 + 5, min(160 - 20 + max(focus - 15, 0),
    // camera far)) + 20, s2 = s1 + (far - s1) x 0.15; margins 1 each)
    const double s0 = std::min(2.0, std::max((double)cam.near, 0.1));
    const double foc = std::min((double)cam.focus, 400.0);
    const double s1 = foc + 4.0 * 1.5;
    const double far = std::max(s1 + 5, std::min(160.0 - 20 + std::max(foc - 15, 0.0), (double)cam.far)) + 20;
    const double s2 = s1 + (far - s1) * 0.15;
    const double sp[4] = {s0, s1, s2, far}, margin[3] = {1, 1, 1};
    s.splits[0] = (float)s1, s.splits[1] = (float)s2, s.splits[2] = (float)far, s.splits[3] = FLT_MAX;
    // (the ranges, sun_shadow_cascade_ranges: cascade 0 [s0, s1 + m0]; k > 0 [s_k - m_k, s_k+1 + m_k], none at the last far)
    for (int k = 0; k < SunShadow::kCascades; k++) {
        s.range[k][0] = (float)(k ? sp[k] - margin[k] : sp[0]);
        s.range[k][1] = (float)(sp[k + 1] + (k == SunShadow::kCascades - 1 ? 0 : margin[k]));
    }
    sun_light_basis(cam.view, travel, s.light_view);
    float iv[16];
    inverse_rigid(cam.view, iv);
    for (int k = 0; k < SunShadow::kCascades; k++) {
        // (the body: f_807352f0's slice corners (float32), in light space)
        const double zn = s.range[k][0], zf = s.range[k][1];
        float wc[8][3];
        if (!slice_corners(cam.view, cam.proj, s.range[k][0], s.range[k][1], wc)) {
            std::fprintf(stderr, "sun_shadow_setup: the main camera's view or projection is singular\n");
            std::abort();
        }
        double P[8][3];
        for (int i = 0; i < 8; i++) {
            const double w[3] = {wc[i][0], wc[i][1], wc[i][2]};
            apply3(s.light_view, w, P[i]);
        }
        double M[16];
        if (k == 0) {   // (type 1: orthographic, z towards the light: near the light = -1)
            const int sign[3] = {1, 1, -1};
            fit(P, 8, sign, M);
        } else {   // (type 0: LiSPSM along the light basis' y)
            double lo_y = P[0][1], hi_y = P[0][1], z_at = P[0][2];
            for (int i = 1; i < 8; i++) {
                if (P[i][1] < lo_y) lo_y = P[i][1], z_at = P[i][2];
                hi_y = std::max(hi_y, P[i][1]);
            }
            // (f_80733be0 0x80734104..0x80734a1c, the n of the generalized LiSPSM (Ogre's calculateNOpt form). c: the
            // body's vertices nearest the camera, averaged (f_80734f60: the 4 near corners), in light space. z0, z1:
            // the light-space points (c.x, lo_y, z) and (c.x, hi_y, z), z putting z0 on the view plane through c; their
            // view depths zb0 <= zb1 give n = d / (zb1 - zb0) x (zb0 + sqrt(max(zb0, near + |opt_near|) x
            // min(zb1, far - |opt_far|))), each factor at least 0, d = hi_y - lo_y; optimize_offset_near/far are 0
            // (config 0x1e58 / 0x1e78))
            double c[3] = {0, 0, 0};
            for (int i = 0; i < 4; i++)
                for (int a = 0; a < 3; a++) c[a] += P[i][a] / 4;
            double g[3];   // (the forward (-row 2 of the main view) in light space)
            for (int a = 0; a < 3; a++)
                g[a] = -(s.light_view[4 * a] * cam.view[8] + s.light_view[4 * a + 1] * cam.view[9] + s.light_view[4 * a + 2] * cam.view[10]);
            const double zp = c[2] + (g[1] * (c[1] - lo_y)) / g[2];
            auto depth = [&](double y) {
                const double q[3] = {c[0], y, zp};
                double w = cam.view[11];
                for (int a = 0; a < 3; a++)
                    w += cam.view[8 + a] * (s.light_view[a] * q[0] + s.light_view[4 + a] * q[1] + s.light_view[8 + a] * q[2]);
                return -w;
            };
            const double za = depth(lo_y), zb = depth(hi_y), zb0 = std::min(za, zb), zb1 = std::max(za, zb);
            if (!(zb0 != zb1 && zb0 * zb1 > 0)) {   // (0x807349a8: the code's other path is not ported)
                std::fprintf(stderr, "sun_shadow_setup: cascade %d: the LiSPSM depths %g, %g (the code's fallback is not ported)\n", k, zb0, zb1);
                std::abort();
            }
            const double nn = (hi_y - lo_y) / (zb1 - zb0) * (zb0 + std::sqrt(std::max(std::max(zb0, zn), 0.0) * std::max(std::min(zb1, zf), 0.0)));
            const double fd = nn + (hi_y - lo_y);
            const double C[3] = {c[0], lo_y - nn, z_at};
            const double W0[16] = {1, 0, 0, 0, 0, (fd + nn) / (fd - nn), 0, -2 * fd * nn / (fd - nn), 0, 0, 1, 0, 0, 1, 0, 0};
            const double T[16] = {1, 0, 0, -C[0], 0, 1, 0, -C[1], 0, 0, 1, -C[2], 0, 0, 0, 1};
            double W[16];
            mul44d(W0, T, W);
            double Q[8][3];
            for (int i = 0; i < 8; i++) {
                double h[4];
                for (int r = 0; r < 4; r++) h[r] = W[4 * r] * P[i][0] + W[4 * r + 1] * P[i][1] + W[4 * r + 2] * P[i][2] + W[4 * r + 3];
                for (int r = 0; r < 3; r++) Q[i][r] = h[r] / h[3];
            }
            const int sign[3] = {-1, -1, -1};
            double F[16];
            fit(Q, 8, sign, F);
            mul44d(F, W, M);
        }
        for (int i = 0; i < 16; i++) s.proj[k][i] = (float)M[i];
    }
    // (T: clip -> shadow texture, u = x/w, v = y/w downwards, Dref = z/w, each to 0..1)
    static const float T[16] = {0.5f, 0, 0, 0.5f, 0, -0.5f, 0, 0.5f, 0, 0, 0.5f, 0.5f, 0, 0, 0, 1};
    float lv[16];
    to44(s.light_view, lv);
    for (int i = 0; i < SunShadow::kCascades; i++) {
        mul44(s.proj[i], lv, s.view_proj[i]);
        float t[16];
        mul44(T, s.view_proj[i], t);
        mul44(t, iv, s.tex_from_view[i]);
    }
    // (the cull planes, sun_shadow_cascade_setup 0x807331e4..0x807332a8: R+0x614 = F+0x159c, which f_80730cc0 sets to 1
    // (0x80730e04) whenever the shadow has a light (F+0x358, sun_shadow_view_update 0x807311a8): the camera's slice
    // (z through the projection's z and w rows, as the slice's) extruded along L = -(the light view's row 2, R+0x178),
    // normalised)
    {
        const float lz[3] = {-s.light_view[8], -s.light_view[9], -s.light_view[10]};
        float L[3];
        unit3(lz, L);
        for (int k = 0; k < SunShadow::kCascades; k++) {
            const float zn = s.range[k][0], zf = s.range[k][1];
            const float z0 = std::fma(-cam.proj[10], zn, cam.proj[11]) / std::fma(-cam.proj[14], zn, cam.proj[15]);
            const float z1 = std::fma(-cam.proj[10], zf, cam.proj[11]) / std::fma(-cam.proj[14], zf, cam.proj[15]);
            s.plane_count[k] = 0;
            cascade_planes_build(z0, z1, cam.view, cam.proj, L, true, s.plane_count[k], s.planes[k]);
        }
    }
    // (STOPGAP(shadow-env-words): the environment's words, the same in both captures)
    // (offset_light and local_offset: ModelSceneEnvParam Default.bgyml's values; the zoo's --scene reads the file over them)
    const float mg[4] = {1, 1, 1, 1}, fade[2] = {0.0125f, 1}, light[4] = {0.01f, 0.005f, 3, 1}, local[4] = {0.001f, 0.0005f, 2, 0};
    std::copy(mg, mg + 4, s.margin), std::copy(fade, fade + 2, s.fade), std::copy(light, light + 4, s.offset_light);
    std::copy(local, local + 4, s.local_offset);
    s.offset_scale = 0.4f;
    s.strength = 1;
}

bool static_shadow_setup(const float travel[3], const float lo[3], const float hi[3], StaticShadow& s) {
    double z[3] = {travel[0], travel[1], travel[2]};
    const double zl = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    if (!(zl > 0)) return false;
    for (double& v : z) v /= zl;
    double x[3] = {z[1], -z[0], 0};   // (z x (0, 0, 1))
    const double xl = std::sqrt(x[0] * x[0] + x[1] * x[1]);
    if (!(xl > 1e-6)) return false;
    for (double& v : x) v /= xl;
    const double y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
    const double* rows[3] = {x, y, z};
    double tex[16] = {}, proj[16] = {};
    tex[15] = proj[15] = 1;
    for (int r = 0; r < 3; r++) {
        double a = 1e300, b = -1e300;
        for (int c = 0; c < 8; c++) {
            const double p[3] = {(c & 1 ? hi : lo)[0], (c & 2 ? hi : lo)[1], (c & 4 ? hi : lo)[2]};
            const double d = rows[r][0] * p[0] + rows[r][1] * p[1] + rows[r][2] * p[2];
            a = std::min(a, d), b = std::max(b, d);
        }
        if (!(b - a > 1e-6)) return false;
        const double sc = 1 / (b - a);
        for (int c = 0; c < 3; c++) tex[4 * r + c] = rows[r][c] * sc, s.light_view[4 * r + c] = (float)rows[r][c];
        tex[4 * r + 3] = -a * sc, s.light_view[4 * r + 3] = 0;
        // (clip from the light space: x = 2u - 1, y = 1 - 2v (SunShadow's T: v downwards), z = 2 depth - 1)
        const double sign = r == 1 ? -1 : 1;
        proj[5 * r] = sign * 2 * sc;
        proj[4 * r + 3] = sign * (-2 * a * sc - 1);
    }
    for (int i = 0; i < 16; i++) s.tex[i] = (float)tex[i], s.proj[i] = (float)proj[i];
    float lv[16];
    to44(s.light_view, lv);
    mul44(s.proj, lv, s.view_proj);
    s.radius[0] = s.radius[1] = 1.0f / 8192, s.ramp[0] = 0, s.ramp[1] = 0.5f, s.blend[0] = 20, s.blend[1] = 25;
    s.a_fade[0] = 22.5f, s.a_fade[1] = 25;
    return true;
}

bool projector_tex_rows(const float pos[3], const float at[3], const float up[3], float fovy_deg, float aspect, float rotate,
                        const float scale[2], const float tau[2], float out[12]) {
    // (V, f_8025cb00: d = normalize(ViewPos - ViewAt), (0, 1, 0) when that length is <= 9.1e-14; u = normalize(ViewUp);
    // r = normalize(u x d); the rows r, d x r, d, each with w = -row . ViewPos)
    double d[3] = {(double)pos[0] - at[0], (double)pos[1] - at[1], (double)pos[2] - at[2]};
    const double dl = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (dl <= 9.1e-14) d[0] = 0, d[1] = 1, d[2] = 0;
    else
        for (double& v : d) v /= dl;
    double u[3] = {up[0], up[1], up[2]};
    const double ul = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    if (!(ul > 0) || !(fovy_deg > 0 && fovy_deg < 180) || !(aspect > 0)) return false;
    for (double& v : u) v /= ul;
    if (std::fabs(u[0] * d[0] + u[1] * d[1] + u[2] * d[2]) > 0.99999988) return false;
    double r[3] = {u[1] * d[2] - u[2] * d[1], u[2] * d[0] - u[0] * d[2], u[0] * d[1] - u[1] * d[0]};
    const double rl = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    for (double& v : r) v /= rl;
    const double y[3] = {d[1] * r[2] - d[2] * r[1], d[2] * r[0] - d[0] * r[2], d[0] * r[1] - d[1] * r[0]};
    double V[3][4];
    const double* rows[3] = {r, y, d};
    for (int k = 0; k < 3; k++) {
        for (int c = 0; c < 3; c++) V[k][c] = rows[k][c];
        V[k][3] = -(rows[k][0] * pos[0] + rows[k][1] * pos[1] + rows[k][2] * pos[2]);
    }
    // (M = P · V, f_8025c950's perspective (ProjType 0): rows 0, 1 and 3 are (1 / (aspect t)) V0, (1 / t) V1 and -V2,
    // t = tan(fovy / 2); m5 reads only those)
    const double t = std::tan(fovy_deg * M_PI / 360);
    double M0[4], M1[4], M3[4];
    for (int c = 0; c < 4; c++) M0[c] = V[0][c] / (aspect * t), M1[c] = V[1][c] / t, M3[c] = -V[2][c];
    const double cr = std::cos(rotate), sr = std::sin(rotate);
    const double v0[2] = {0.5 * cr / scale[0], 0.5 * sr / scale[1]}, v1[2] = {0.5 * sr / scale[0], -0.5 * cr / scale[1]};
    for (int c = 0; c < 4; c++) {
        out[c] = (float)(v0[0] * M0[c] + v0[1] * M1[c] + tau[0] * M3[c]);
        out[4 + c] = (float)(v1[0] * M0[c] + v1[1] * M1[c] + tau[1] * M3[c]);
        out[8 + c] = (float)M3[c];
    }
    return true;
}

void shadow_check_capture(const SunShadow& s, float& view_err, float& split_err, float proj_err[SunShadow::kCascades]) {
    namespace cap = layout::sun_shadow_capture;
    view_err = split_err = 0;
    for (int i = 0; i < SunShadow::kCascades; i++) {
        proj_err[i] = 0;
        for (int k = 0; k < 12; k++) view_err = std::max(view_err, std::fabs(s.light_view[k] - cap::kView[i][k]));
        for (int k = 0; k < 16; k++) proj_err[i] = std::max(proj_err[i], std::fabs(s.proj[i][k] - cap::kProj[i][k]));
        split_err = std::max(split_err, std::fabs(s.splits[i] - cap::kSplits[i]));
    }
}

}  // namespace hr
