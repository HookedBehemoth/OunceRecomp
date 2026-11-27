// Verified against 0x8049def4..0x8049dfdc and 0x8049e160..0x8049ef5c by line on 2026-11-27: 3 deviations fixed
// The local depth shadow's box and light camera; the overview and the spans are in shadow/light_camera.h.
// Exactness: every fmadd / fmla / fnmsub is std::fma with the code's operand order; the vector fmla chains are kept
// lane by lane (the zero lanes included, so 0 × inf gives the code's NaN); the min / max scans keep the code's
// candidate-first compares (a NaN candidate never replaces the running value); the look-at translations are in
// double as the code computes them.
#include "port/shadow/light_camera.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::shadow {

namespace {

constexpr float kHalf = 0.5f;
constexpr float kMinusHalf = -0.5f;
constexpr float kMinusTwo = -2.0f;
constexpr float kEighth = 0.125f;
constexpr uint32_t kNormalizeEpsilonBits = 0x29cccccdu;  // 9.09495e-14 (0x83e604ac; w21 here)
constexpr uint32_t kInfRescaleBits = 0x1f13cd3bu;        // 3.12982e-20 (0x83e60ccc)
constexpr uint32_t kUpThresholdBits = 0x3c23d70au;       // 0.01 (0x83e60aac)
constexpr uint32_t kFltMaxBits = 0x7f7fffffu;
constexpr uint32_t kMinusFltMaxBits = 0xff7fffffu;

/// The bias matrices (row-major): 0x83f499fc (depth mode 0), 0x83f499bc (mode 1), 0x83f1ba58 (else: identity)
constexpr float kBiasMode0[4][4] = {
    {0.5f, 0, 0, 0.5f}, {0, -0.5f, 0, 0.5f}, {0, 0, 0.5f, 0.5f}, {0, 0, 0, 1.0f}};
constexpr float kBiasMode1[4][4] = {
    {0.5f, 0, 0, 0.5f}, {0, -0.5f, 0, 0.5f}, {0, 0, 1.0f, 0}, {0, 0, 0, 1.0f}};
constexpr float kIdentity[4][4] = {{1.0f, 0, 0, 0}, {0, 1.0f, 0, 0}, {0, 0, 1.0f, 0}, {0, 0, 0, 1.0f}};

/// The unit cube's corners (0x83f292dc, 8 × 3 floats, in the code's order)
constexpr float kCubeCorners[8][3] = {
    {-0.5f, -0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f}, {-0.5f, 0.5f, 0.5f}, {-0.5f, -0.5f, 0.5f},
    {0.5f, -0.5f, 0.5f},   {0.5f, 0.5f, 0.5f},   {0.5f, 0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}};

/// The up vector of the fallback (g_84c9e518 → 0x83f0502c)
constexpr float kUpFallback[3] = {0.0f, 1.0f, 0.0f};

float bits(uint32_t u) { return f32_from_bits(u); }

/// fcmp a, b as NZCV (unordered: 0011)
uint32_t fcmp_nzcv(float a, float b) {
    if (std::isnan(a) || std::isnan(b)) return 0x3u;
    if (a == b) return 0x6u;                                            // Z, C
    return a < b ? 0x8u : 0x2u;                                         // N / C
}
bool cond_ne(uint32_t nzcv) { return !(nzcv & 0x4u); }
bool cond_gt(uint32_t nzcv) {
    const bool n = nzcv & 0x8u, z = nzcv & 0x4u, v = nzcv & 0x1u;
    return !z && n == v;
}

/// fmla vd.4s, vn.4s, vm.s[i]: vd[k] = fma(vn[k], s, vd[k])
void fmla(Vec4& d, const Vec4& n, float s) {
    for (int k = 0; k < 4; k++) d.v[k] = std::fma(n.v[k], s, d.v[k]);
}

/// fmul vd.4s, vn.4s, vm.s[i]
Vec4 fmul(const Vec4& n, float s) {
    Vec4 r;
    for (int k = 0; k < 4; k++) r.v[k] = n.v[k] * s;
    return r;
}

Vec4 row(const float (&m)[4]) {
    Vec4 r;
    for (int k = 0; k < 4; k++) r.v[k] = m[k];
    return r;
}

/// A normalize of (x, y, z) as the look-at inlines it (and f_8002b0a0): the length from fmul / fmadd / fsqrt; at or
/// below the epsilon (b.ls: a NaN length goes on) zero; an infinite length rescales by 2^-65 first.
void normalize3(float x, float y, float z, float& ox, float& oy, float& oz) {
    const float len = std::sqrt(std::fma(z, z, std::fma(y, y, x * x)));
    if (!(len > bits(kNormalizeEpsilonBits)) && !std::isnan(len)) {   // b.ls: C == 0 || Z == 1
        ox = 0;
        oy = 0;
        oz = 0;
        return;
    }
    if (len == INFINITY) {                                              // b.eq
        const float k = bits(kInfRescaleBits);
        const float sx = x * k, sy = y * k, sz = z * k;
        const float l2 = std::sqrt(std::fma(sz, sz, std::fma(sy, sy, sx * sx)));
        const float inv = 1.0f / l2;
        ox = inv * sx;
        oy = inv * sy;
        oz = inv * sz;
        return;
    }
    const float inv = 1.0f / len;
    ox = inv * x;
    oy = inv * y;
    oz = inv * z;
}

/// A box corner component as the code builds it: other1 × 0 and other2 × 0 added in the code's association
/// (x: z·0 + (y·0 + x); y: z·0 + (y + x·0); z: z + (y·0 + x·0))
void corner(const float (&lo)[3], const float (&hi)[3], int index, float& cx, float& cy, float& cz) {
    const float x = (index & 1) ? hi[0] : lo[0];
    const float y = (index & 2) ? hi[1] : lo[1];
    const float z = (index & 4) ? hi[2] : lo[2];
    const float zero = 0.0f;                                            // movi d23
    cx = (z * zero) + ((y * zero) + x);
    cy = (z * zero) + (y + (x * zero));
    cz = z + ((y * zero) + (x * zero));
}

/// p = fma(r.z, cz, fma(r.y, cy, fma(r.x, cx, r.w)))
float row_point(const float (&r)[4], float cx, float cy, float cz) {
    return std::fma(r[2], cz, std::fma(r[1], cy, std::fma(r[0], cx, r[3])));
}

/// 0x8049e388..0x8049e520: the LookAt camera's inline matrix update
void look_at_update(LightCamera& c) {
    const double ex = c.eye_d[0], ey = c.eye_d[1], ez = c.eye_d[2];
    const double ax = c.at_d[0], ay = c.at_d[1], az = c.at_d[2];
    if (ez == az && ey == ay && ex == ax) return;                       // cset eq; fccmp; b.eq; tbnz
    // z = normalize((float)(eye − at))
    const float dx = (float)(ex - ax), dy = (float)(ey - ay), dz = (float)(ez - az);
    float zx, zy, zz;
    normalize3(dx, dy, dz, zx, zy, zz);
    // x = normalize(up × z)
    const float ux = c.up[0], uy = c.up[1], uz = c.up[2];
    const float cx = std::fma(uy, zz, -(uz * zy));                     // fnmsub s17, s7, s3, s17
    const float cy = std::fma(uz, zx, -(ux * zz));                     // fnmsub s18, s16, s5, s18
    const float cz = std::fma(ux, zy, -(uy * zx));                     // fnmsub s19, s19, s4, s7
    float xx, xy, xz;
    normalize3(cx, cy, cz, xx, xy, xz);
    // y = z × x
    const float yx = std::fma(xz, zy, -(xy * zz));
    const float yy = std::fma(xx, zz, -(xz * zx));
    const float yz = std::fma(xy, zx, -(xx * zy));
    c.view[0][0] = xx;
    c.view[0][1] = xy;
    c.view[0][2] = xz;
    c.view[2][0] = zx;
    c.view[2][1] = zy;
    c.view[2][2] = zz;
    c.view[1][0] = yx;
    c.view[1][1] = yy;
    c.view[1][2] = yz;
    // the translations, in double
    const double tx = std::fma(ex, (double)xx, std::fma(ey, (double)xy, ez * (double)xz));
    const double ty = std::fma(ez, (double)yz, std::fma(ey, (double)yy, ex * (double)yx));
    const double tz = std::fma(ex, (double)zx, std::fma(ey, (double)zy, ez * (double)zz));
    c.view[0][3] = -(float)tx;
    c.view[1][3] = -(float)ty;
    c.view[2][3] = -(float)tz;
}

/// 0x8049e928..0x8049e9e8: the ortho projection's inline update
void ortho_update(LightProjection& p, float left, float right, float bottom, float top, float near_z, float far_z,
                  int32_t global_depth_mode) {
    float (&m)[4][4] = p.matrix;
    const float sum_x = right + left;
    const float sum_y = bottom + top;
    m[0][1] = 0;
    m[0][2] = 0;                                                        // str xzr, [+0x1a8]
    m[1][0] = 0;
    m[1][2] = 0;
    const float width = right - left;
    const float height = top - bottom;
    const float half_h = height * kHalf;
    m[1][1] = 2.0f / height;
    const float half_w = width * kHalf;
    m[0][0] = 2.0f / width;
    m[0][3] = (sum_x * kMinusHalf) / half_w;
    m[1][3] = (sum_y * kMinusHalf) / half_h;
    // (a, b): (near, far), or (far, near) with flags bit 0
    float a = near_z, b = far_z;
    if (p.flags & 1) {
        a = far_z;
        b = near_z;
    }
    m[2][0] = 0;
    m[2][1] = 0;                                                        // str xzr, [+0x1c4]
    int32_t mode = p.depth_mode;                                        // ldrsb
    if (mode == 2) mode = global_depth_mode;
    const float inv = 1.0f / (b - a);
    if (mode == 0) {
        m[2][2] = inv * kMinusTwo;
        m[2][3] = (far_z + near_z) * -inv;
    } else if (mode == 1) {
        m[2][2] = -inv;
        m[2][3] = a * -inv;
    }
    m[3][0] = 0;
    m[3][1] = 0;
    m[3][2] = 0;
    m[3][3] = 1.0f;
}

/// 0x8049ea00..0x8049ea98 (B113..B116, B356..B361): the inline device rotation into +0x1e4
void rotate_default(LightProjection& p) {
    const float (&m)[4][4] = p.matrix;
    float (&r)[4][4] = p.rotated;
    std::memcpy(r[0], m[0], sizeof r[0]);
    std::memcpy(r[1], m[1], sizeof r[1]);
    std::memcpy(r[3], m[3], sizeof r[3]);                               // str q2, [x22, #0x70]
    auto neg_row = [](float (&d)[4], const float (&s)[4]) {
        for (int k = 0; k < 4; k++) d[k] = -s[k];
    };
    switch (p.rotation) {
    case 1:                                                             // B356, B360
        std::memcpy(r[0], m[1], sizeof r[0]);
        neg_row(r[1], m[0]);
        break;
    case 2:                                                             // B359, B360
        neg_row(r[0], m[1]);
        std::memcpy(r[1], m[0], sizeof r[1]);
        break;
    case 3:                                                             // B357, B358
        neg_row(r[0], m[0]);
        neg_row(r[1], m[1]);
        break;
    case 4:                                                             // B361
        neg_row(r[0], m[0]);
        break;
    case 5:                                                             // B358
        neg_row(r[1], m[1]);
        break;
    default:
        break;
    }
    // B116: the z row by the scale and offset
    const float scale = p.rotate_scale;
    const float offset = p.rotate_offset;
    r[2][1] = scale * m[2][1];
    r[2][0] = scale * m[2][0];
    r[2][2] = std::fma(offset, m[3][2], m[2][2]) * scale;              // fmla s5, s4, v2.s[2]; fmul
    r[2][3] = std::fma(offset, m[3][3], scale * m[2][3]);
}

}  // namespace

bool light_local_shadow_box(LocalShadowLight& light) {
    const float x0 = light.aabb_min[0], x1 = light.aabb_max[0];
    if (x0 > x1) return false;                                          // b.gt
    const float y0 = light.aabb_min[1], y1 = light.aabb_max[1];
    if (y0 > y1) return false;
    const float z0 = light.aabb_min[2], z1 = light.aabb_max[2];
    // fcmp z; fccmp y, #4, ne; fccmp x, #4, ne; fccmp z, #0, ne; b.gt
    uint32_t nzcv = fcmp_nzcv(z0, z1);
    nzcv = cond_ne(nzcv) ? fcmp_nzcv(y0, y1) : 4u;
    nzcv = cond_ne(nzcv) ? fcmp_nzcv(x0, x1) : 4u;
    nzcv = cond_ne(nzcv) ? fcmp_nzcv(z0, z1) : 0u;
    if (cond_gt(nzcv)) return false;
    if (light.flags & LocalLightFlag::kNoBox4) return false;
    if (light.flags & LocalLightFlag::kNoBox9) return false;
    if (!(light.flags & LocalLightFlag::kEnabled)) return false;
    light.flags |= LocalLightFlag::kBoxUpdated;                         // ldset w28 (2)
    const float cx = (x1 + x0) * kHalf;
    const float cy = (y1 + y0) * kHalf;
    const float cz = (z1 + z0) * kHalf;
    const float hx = ((x1 - x0) + light.box_pad[0]) * kHalf;
    const float hy = ((y1 - y0) + light.box_pad[1]) * kHalf;
    const float hz = ((z1 - z0) + light.box_pad[2]) * kHalf;
    light.box_min[0] = cx - hx;
    light.box_max[0] = hx + cx;
    light.box_min[1] = cy - hy;
    light.box_max[1] = hy + cy;
    light.box_min[2] = cz - hz;
    light.box_max[2] = hz + cz;
    if (light.flags & LocalLightFlag::kBox14) {                         // ldclr 0x8000; ldset 0x8000
        light.flags &= ~LocalLightFlag::kBox15;
        light.flags |= LocalLightFlag::kBox15;
    }
    return true;
}

void light_local_shadow_camera(LocalShadowLight& light, const LightCameraConstants& constants,
                               const Vec4 previous_box_rows[3]) {
    LightCamera& cam = light.camera;
    LightProjection& proj = light.projection;
    // ---- 0x8049e164..0x8049e348: the box copy, the corners' mean (the eye), the target -------------------------
    std::memcpy(light.camera_box_max, light.box_max, sizeof light.camera_box_max);
    std::memcpy(light.camera_box_min, light.box_min, sizeof light.camera_box_min);
    float c[8][3];
    for (int i = 0; i < 8; i++) corner(light.camera_box_min, light.camera_box_max, i, c[i][0], c[i][1], c[i][2]);
    const float sum_x = (((c[1][0] + c[0][0]) + (c[2][0] + c[3][0])) + ((c[4][0] + c[5][0]) + c[6][0])) + c[7][0];
    const float sum_y = (((c[1][1] + c[0][1]) + (c[2][1] + c[3][1])) + ((c[4][1] + c[5][1]) + c[6][1])) + c[7][1];
    const float sum_z = (((c[1][2] + c[0][2]) + (c[4][2] + c[5][2])) + ((c[2][2] + c[3][2]) + c[6][2])) + c[7][2];
    const float ey = sum_y * kEighth;
    const float ex = sum_x * kEighth;
    const float ez = sum_z * kEighth;
    cam.eye[0] = ex;
    cam.eye[1] = ey;
    cam.eye[2] = ez;
    cam.eye_d[0] = (double)ex;
    cam.eye_d[1] = (double)ey;
    cam.eye_d[2] = (double)ez;
    const float dx = light.direction[0], dy = light.direction[1], dz = light.direction[2];
    const float az = dz + ez;
    const float ax = ex + dx;
    const float ay = ey + dy;
    cam.at[0] = ax;
    cam.at[1] = ay;
    cam.at[2] = az;
    cam.at_d[0] = (double)ax;
    cam.at_d[1] = (double)ay;
    cam.at_d[2] = (double)az;
    // ---- 0x8049e34c..0x8049e368, B282, B402, B403: the up vector ------------------------------------------------
    const float zero = 0.0f;
    const float threshold = bits(kUpThresholdBits);
    const float dz0 = dz * zero;
    bool up_z = std::fabs(dy - dz0) > threshold;                       // fabd; b.le (NaN: the next test)
    if (!up_z) up_z = std::fabs(dz0 - dx) > threshold;                 // B282
    if (!up_z) up_z = std::fabs((dx - dy) * zero) > threshold;         // B402
    if (up_z) {
        cam.up[0] = 0;
        cam.up[1] = 0;
        cam.up[2] = 1.0f;
    } else {
        normalize3(kUpFallback[0], kUpFallback[1], kUpFallback[2], cam.up[0], cam.up[1], cam.up[2]);   // f_8002b0a0
    }
    // ---- B47..B58: V --------------------------------------------------------------------------------------------
    if (cam.update_function == constants.look_at_update) {
        look_at_update(cam);
    } else {
        call_light_camera_update(cam.update_function, light);
    }
    // ---- 0x8049e524..0x8049e8cc: the corners' view-space bounds (corners 0..7) ---------------------------------
    const float (&v)[3][4] = cam.view;
    float max_x = bits(kMinusFltMaxBits), max_y = max_x, max_z = max_x;
    float min_x = bits(kFltMaxBits), min_y = min_x, min_z = min_x;
    for (int i = 0; i < 8; i++) {
        const float px = row_point(v[0], c[i][0], c[i][1], c[i][2]);
        const float py = row_point(v[1], c[i][0], c[i][1], c[i][2]);
        const float pz = row_point(v[2], c[i][0], c[i][1], c[i][2]);
        max_x = px > max_x ? px : max_x;                                // fcsel gt (candidate first)
        max_y = py > max_y ? py : max_y;
        max_z = pz > max_z ? pz : max_z;
        min_x = px < min_x ? px : min_x;                                // fcsel mi
        min_y = py < min_y ? py : min_y;
        min_z = pz < min_z ? pz : min_z;
    }
    // ---- 0x8049e8d0..0x8049e914: the bounds into the projection ------------------------------------------------
    const float extent = max_z - min_z;
    const float lacking = light.min_depth - extent;
    const float far_z = (extent < light.min_depth ? lacking : 0.0f) + max_z;   // fcmp; movi d4; fcsel mi
    proj.top = max_y;
    proj.bottom = min_y;
    proj.dirty = 1;
    proj.right = max_x;
    proj.left = min_x;
    proj.near_z = min_z;
    proj.far_z = far_z;
    // ---- 0x8049e918..0x8049ea98: P and the rotated P -----------------------------------------------------------
    if (proj.update_function == constants.ortho_update) {
        ortho_update(proj, min_x, max_x, min_y, max_y, min_z, far_z, constants.depth_mode);
    } else {
        call_light_projection_update(proj.update_function, light);
    }
    proj.dirty = 0;                                                     // 0x8049e9e0 (every update path): strh 0x100
    proj.unk_1a1 = 1;
    if (proj.rotate_function == constants.rotate_default) {
        rotate_default(proj);
    } else {
        call_light_projection_rotate(proj.rotate_function, light);
    }
    // ---- 0x8049ea9c..0x8049eb80: the shadow matrix = bias × (P × V) --------------------------------------------
    proj.unk_1a1 = 0;                                                   // strb wzr, [+0x1a1]
    const Vec4 v0 = row(v[0]), v1 = row(v[1]), v2 = row(v[2]);
    const float (*bias)[4] = kBiasMode0;
    if (constants.depth_mode != 0) bias = constants.depth_mode == 1 ? kBiasMode1 : kIdentity;
    Vec4 pv[4];
    for (int r = 0; r < 4; r++) {
        const float (&p)[4] = proj.matrix[r];                            // the unrotated P (+0x1a4)
        Vec4 acc;
        acc.v[3] = p[3];                                                // movi; mov v.s[3]
        fmla(acc, v0, p[0]);
        fmla(acc, v1, p[1]);
        fmla(acc, v2, p[2]);
        pv[r] = acc;
    }
    for (int r = 0; r < 4; r++) {
        Vec4 acc = fmul(pv[0], bias[r][0]);
        fmla(acc, pv[1], bias[r][1]);
        fmla(acc, pv[2], bias[r][2]);
        fmla(acc, pv[3], bias[r][3]);
        std::memcpy(light.shadow_matrix[r], acc.v, sizeof acc.v);
    }
    // ---- 0x8049eb84..0x8049ec58: V⁻¹ (the 3×4 affine inverse). On a zero determinant v25 / v29 / v30 keep the
    // loop-carried rows (sp+0xc0 / +0xb0 / +0xa0, stored at 0x8049ef64 from the box matrix q28 / q29 / q30) ----------
    Vec4 i0 = previous_box_rows[0], i1 = previous_box_rows[1], i2 = previous_box_rows[2];
    {
        const float m00 = v[0][0], m01 = v[0][1], m02 = v[0][2], m03 = v[0][3];
        const float m10 = v[1][0], m11 = v[1][1], m12 = v[1][2], m13 = v[1][3];
        const float m20 = v[2][0], m21 = v[2][1], m22 = v[2][2], m23 = v[2][3];
        const float c00 = std::fma(m11, m22, -(m12 * m21));            // fnmul; fmla
        const float c01 = std::fma(m20, m12, -(m10 * m22));            // fnmsub s19, s16, s2, s19
        const float c02 = std::fma(m10, m21, -(m20 * m11));            // fnmsub s6, s7, s0, s6
        const float det = std::fma(c02, m02, std::fma(c01, m01, c00 * m00));
        if (det != 0.0f) {                                              // b.eq B121 (NaN: goes on)
            const float inv = 1.0f / det;
            const float r02 = std::fma(m01, m12, -(m02 * m11));
            const float r12 = std::fma(m02, m10, -(m12 * m00));
            const float r01 = std::fma(m02, m21, -(m01 * m22));
            const float r11 = std::fma(m22, m00, -(m02 * m20));
            const float r21 = std::fma(m20, m01, -(m21 * m00));
            const float r22 = std::fma(m11, m00, -(m10 * m01));
            const float a00 = inv * c00, a10 = inv * c01, a20 = inv * c02;
            const float a02 = inv * r02, a12 = inv * r12;
            const float a01 = inv * r01, a11 = inv * r11;
            const float a21 = inv * r21, a22 = inv * r22;
            const float t0 = -std::fma(m23, a02, std::fma(m13, a01, m03 * a00));   // fnmadd
            const float t1 = -std::fma(m23, a12, std::fma(m13, a11, m03 * a10));
            const float t2 = -std::fma(m23, a22, std::fma(m13, a21, m03 * a20));
            i0 = Vec4{{a00, a01, a02, t0}};
            i1 = Vec4{{a10, a11, a12, t1}};
            i2 = Vec4{{a20, a21, a22, t2}};
        }
    }
    // ---- 0x8049ec5c..0x8049ede4: the box matrix = V⁻¹ × T(0, 0, zc) × S(2r, 2t, f − n) -------------------------
    const float far_p = proj.far_function == constants.far_default ? proj.far_z
                                                                    : call_light_projection_far(proj.far_function, light);
    const float near_p = proj.near_function == constants.near_default
                             ? proj.near_z
                             : call_light_projection_near(proj.near_function, light);
    float depth = far_p - near_p;
    if (!(depth >= 0.0f)) depth = -depth;                               // b.lt / fcsel lt: taken on NaN (negated)
    // the near for the offset: the field reloaded (default getNear), else getNear called a second time (0x804a0580)
    const float near_field = proj.near_function == constants.near_default
                                 ? proj.near_z
                                 : call_light_projection_near(proj.near_function, light);
    float sx = proj.right + proj.right;
    if (!(sx >= 0.0f)) sx = -sx;                                        // b.lt (NaN: negated)
    float sy = proj.top + proj.top;
    if (!(sy >= 0.0f)) sy = -sy;                                        // b.lt (NaN: negated)
    const float zc = std::fma(std::fabs(near_field), kMinusTwo, depth) * kMinusHalf;   // fmadd s0, s0, s11, s16; fmul s9
    const Vec4 ax_x{{1.0f, 0, 0, 0}};                                   // g_83e40760
    const Vec4 ax_y{{0, 1.0f, 0, 0}};                                   // g_83e414a0
    const Vec4 ax_z{{0, 0, 1.0f, zc}};                                  // sp+0x30 with lane 3 = zc
    const Vec4 sc_x{{sx, 0, 0, 0}}, sc_y{{0, sy, 0, 0}}, sc_z{{0, 0, depth, 0}};
    const Vec4* inv_rows[3] = {&i0, &i1, &i2};
    for (int r = 0; r < 3; r++) {
        const Vec4& ir = *inv_rows[r];
        Vec4 t;
        t.v[3] = ir.v[3];
        fmla(t, ax_x, ir.v[0]);
        fmla(t, ax_y, ir.v[1]);
        fmla(t, ax_z, ir.v[2]);
        Vec4 b;
        b.v[3] = t.v[3];
        fmla(b, sc_x, t.v[0]);
        fmla(b, sc_y, t.v[1]);
        fmla(b, sc_z, t.v[2]);
        std::memcpy(light.box_matrix[r], b.v, sizeof b.v);
    }
    // ---- 0x8049ed0c..0x8049ef4c: the box matrix's unit cube, world bounds --------------------------------------
    float wmin[3] = {bits(kFltMaxBits), bits(kFltMaxBits), bits(kFltMaxBits)};
    float wmax[3] = {bits(kMinusFltMaxBits), bits(kMinusFltMaxBits), bits(kMinusFltMaxBits)};
    for (int i = 0; i < 8; i++) {
        for (int a = 0; a < 3; a++) {
            const float p = row_point(light.box_matrix[a], kCubeCorners[i][0], kCubeCorners[i][1], kCubeCorners[i][2]);
            if (wmin[a] > p) wmin[a] = p;                               // fcmp running, p; b.le / b.gt
            if (wmax[a] < p) wmax[a] = p;                               // b.mi
        }
    }
    std::memcpy(light.box_world_min, wmin, sizeof wmin);
    std::memcpy(light.box_world_max, wmax, sizeof wmax);
}

}  // namespace hr::port::shadow
