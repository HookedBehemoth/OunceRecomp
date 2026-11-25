// The sun's shadow setup (shadows.h; the reference: work/handover/tools/shadow_cascade_fit.py).
#include "shadows.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>

#include "layouts.h"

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
}  // namespace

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
    const double tx = 1.0 / cam.proj[0], ty = 1.0 / cam.proj[5];
    const double eye_w[3] = {iv[3], iv[7], iv[11]};
    double eye_ls[3];
    apply3(s.light_view, eye_w, eye_ls);
    const double fz = -cam.view[8] * s.light_view[8] - cam.view[9] * s.light_view[9] - cam.view[10] * s.light_view[10];
    const double sin_g = std::sqrt(std::max(0.0, 1 - fz * fz));
    for (int k = 0; k < SunShadow::kCascades; k++) {
        // (the body: the slice's 8 corners (the plain symmetric frustum) in light space)
        const double zn = s.range[k][0], zf = s.range[k][1];
        double P[8][3];
        int n = 0;
        for (double d : {zn, zf})
            for (int sx : {-1, 1})
                for (int sy : {-1, 1}) {
                    const double v[3] = {sx * tx * d, sy * ty * d, -d};
                    double w[3];
                    for (int r = 0; r < 3; r++) w[r] = iv[4 * r] * v[0] + iv[4 * r + 1] * v[1] + iv[4 * r + 2] * v[2] + iv[4 * r + 3];
                    apply3(s.light_view, w, P[n++]);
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
            const double nn = (zn + std::sqrt(zn * zf)) / sin_g, fd = nn + (hi_y - lo_y);
            const double C[3] = {eye_ls[0], lo_y - nn, z_at};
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
    // (STOPGAP(shadow-env-words): the environment's words, the same in both captures)
    const float mg[4] = {1, 1, 1, 1}, fade[2] = {0.0125f, 1}, light[3] = {0.01f, 0.005f, 3};
    std::copy(mg, mg + 4, s.margin), std::copy(fade, fade + 2, s.fade), std::copy(light, light + 3, s.offset_light);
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
                        const float scale[2], const float trans[2], float out[12]) {
    // (the look-at basis: z = normalize(pos - at), x = normalize(up x z), y = z x x; view = (x, y, z) . (p - pos))
    double z[3] = {(double)pos[0] - at[0], (double)pos[1] - at[1], (double)pos[2] - at[2]};
    const double zl = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    if (!(zl > 1e-6) || !(fovy_deg > 0 && fovy_deg < 180) || !(aspect > 0)) return false;
    for (double& v : z) v /= zl;
    double x[3] = {up[1] * z[2] - up[2] * z[1], up[2] * z[0] - up[0] * z[2], up[0] * z[1] - up[1] * z[0]};
    const double xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    if (!(xl > 1e-6)) return false;
    for (double& v : x) v /= xl;
    const double y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
    double V[3][4];
    const double* rows[3] = {x, y, z};
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) V[r][c] = rows[r][c];
        V[r][3] = -(rows[r][0] * pos[0] + rows[r][1] * pos[1] + rows[r][2] * pos[2]);
    }
    // (perspective: w = -view z; x_ndc = f / aspect x / w, y_ndc = f y / w; texture u0 = 0.5 + 0.5 x_ndc, v0 = 0.5 - 0.5 y_ndc,
    // as rows over w: u0 w = 0.5 f / aspect x + 0.5 w, v0 w = -0.5 f y + 0.5 w)
    const double f = 1 / std::tan(fovy_deg * M_PI / 360);
    double U[4], Vv[4], W[4];
    for (int c = 0; c < 4; c++) {
        W[c] = -V[2][c];
        U[c] = 0.5 * f / aspect * V[0][c] + 0.5 * W[c];
        Vv[c] = -0.5 * f * V[1][c] + 0.5 * W[c];
    }
    // (the bias about the centre: (u, v) = R(rotate) S (u0 - 0.5, v0 - 0.5) + 0.5 + trans, each term times w)
    const double cr = std::cos(rotate), sr = std::sin(rotate);
    for (int c = 0; c < 4; c++) {
        const double a = scale[0] * (U[c] - 0.5 * W[c]), b = scale[1] * (Vv[c] - 0.5 * W[c]);
        out[c] = (float)(cr * a - sr * b + (0.5 + trans[0]) * W[c]);
        out[4 + c] = (float)(sr * a + cr * b + (0.5 + trans[1]) * W[c]);
        out[8 + c] = (float)W[c];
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
