// Verified against 0x8049def4..0x8049dfdc and 0x8049e160..0x8049ef5c by line on 2026-11-27: 3 deviations fixed;
// then bitwise (the a64_arith rewrite below; tests/light_camera seeds 1..3: 0 differ)
// The local depth shadow's box and light camera; the overview and the spans are in shadow/light_camera.h.
// Exactness: every instruction is math/a64_arith.h's (or the sign-changing forms and the double ones below, built on
// it) with the code's operand order, so a NaN result is A64's (which operand's NaN, quieted; the default NaN
// 0x7fc00000; fnmul / fnmsub / fnmadd negate before or after as FPNeg does); the vector fmla chains are kept lane by
// lane (the zero lanes included, so 0 × inf gives the code's NaN); the min / max scans keep the code's
// candidate-first compares (a NaN candidate never replaces the running value); the look-at translations are in
// double as the code computes them. The box corners are the code's 24 sums, each in its own operand order.
#include "port/shadow/light_camera.h"

#include <bit>
#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/math/a64_arith.h"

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

using a64::fadd;
using a64::fdiv;
using a64::fmadd;
using a64::fmul;
using a64::fsqrt;
using a64::fsub;

/// fneg: the sign bit only (a NaN keeps its payload and signalling bit)
float fneg(float v) { return f32_from_bits(f32_bits(v) ^ 0x80000000u); }
/// fnmul s, sn, sm: FPNeg(FPMul(n, m))
float fnmul(float n, float m) { return fneg(fmul(n, m)); }
/// fnmsub s, sn, sm, sa: FPMulAdd(FPNeg(a), n, m) = n * m - a, fused
float fnmsub(float n, float m, float a) { return fmadd(n, m, fneg(a)); }
/// fnmadd s, sn, sm, sa: FPMulAdd(FPNeg(a), FPNeg(n), m) = -a - n * m, fused
float fnmadd(float n, float m, float a) { return fmadd(fneg(n), m, fneg(a)); }

// The double fsub / fmul / fmadd with A64's NaN results (FPProcessNaNs / FPProcessNaNs3 as math/a64_arith.h's float
// forms; the default NaN 0x7ff8000000000000). fcvt between float and double is the host's: x86's cvtss2sd /
// cvtsd2ss quiet a signalling NaN and keep its sign and (shifted) payload as FPConvertNaN does.
bool d_is_nan(double x) { return (std::bit_cast<uint64_t>(x) & 0x7fffffffffffffffull) > 0x7ff0000000000000ull; }
bool d_is_snan(double x) { return d_is_nan(x) && !(std::bit_cast<uint64_t>(x) & 0x0008000000000000ull); }
double d_quiet(double x) { return std::bit_cast<double>(std::bit_cast<uint64_t>(x) | 0x0008000000000000ull); }
double d_default_nan() { return std::bit_cast<double>(0x7ff8000000000000ull); }
double d_or_default(double r) { return d_is_nan(r) ? d_default_nan() : r; }
bool d_nans2(double a, double b, double& out) {
    if (d_is_snan(a)) return out = d_quiet(a), true;
    if (d_is_snan(b)) return out = d_quiet(b), true;
    if (d_is_nan(a)) return out = a, true;
    if (d_is_nan(b)) return out = b, true;
    return false;
}
/// fsub d, dn, dm
double dsub(double n, double m) { double o; return d_nans2(n, m, o) ? o : d_or_default(n - m); }
/// fmul d, dn, dm
double dmul(double n, double m) { double o; return d_nans2(n, m, o) ? o : d_or_default(n * m); }
/// fmadd d, dn, dm, da
double dmadd(double n, double m, double a) {
    const bool inf_zero = (std::isinf(n) && m == 0.0) || (n == 0.0 && std::isinf(m));
    if (d_is_nan(a) && !d_is_snan(a) && inf_zero) return d_default_nan();
    if (d_is_snan(a)) return d_quiet(a);
    if (d_is_snan(n)) return d_quiet(n);
    if (d_is_snan(m)) return d_quiet(m);
    if (d_is_nan(a)) return a;
    if (d_is_nan(n)) return n;
    if (d_is_nan(m)) return m;
    return d_or_default(std::fma(n, m, a));
}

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
    for (int k = 0; k < 4; k++) d.v[k] = fmadd(n.v[k], s, d.v[k]);
}

/// fmul vd.4s, vn.4s, vm.s[i]
Vec4 fmul(const Vec4& n, float s) {
    Vec4 r;
    for (int k = 0; k < 4; k++) r.v[k] = fmul(n.v[k], s);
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
    const float len = fsqrt(fmadd(z, z, fmadd(y, y, fmul(x, x))));
    if (!(len > bits(kNormalizeEpsilonBits)) && !std::isnan(len)) {   // b.ls: C == 0 || Z == 1
        ox = 0;
        oy = 0;
        oz = 0;
        return;
    }
    if (len == INFINITY) {                                              // b.eq
        const float k = bits(kInfRescaleBits);
        const float sx = fmul(x, k), sy = fmul(y, k), sz = fmul(z, k);
        const float l2 = fsqrt(fmadd(sz, sz, fmadd(sy, sy, fmul(sx, sx))));
        const float inv = fdiv(1.0f, l2);
        ox = fmul(inv, sx);
        oy = fmul(inv, sy);
        oz = fmul(inv, sz);
        return;
    }
    const float inv = fdiv(1.0f, len);
    ox = fmul(inv, x);
    oy = fmul(inv, y);
    oz = fmul(inv, z);
}

/// 0x8049e1b4..0x8049e27c: the box's eight corners (index bit 0: x max, bit 1: y max, bit 2: z max), each component
/// the coordinate plus the other two times 0 (movi d23), in the code's shared sums and operand orders
void corners(const float (&lo)[3], const float (&hi)[3], float (&c)[8][3]) {
    const float zero = 0.0f;
    const float xl = lo[0], yl = lo[1], zl = lo[2], xh = hi[0], yh = hi[1], zh = hi[2];
    const float xh0 = fmul(xh, zero), yh0 = fmul(yh, zero), xl0 = fmul(xl, zero), yl0 = fmul(yl, zero);
    const float zh0 = fmul(zh, zero), zl0 = fmul(zl, zero);
    // the x / y pairs: x + y·0 (x), y + x·0 (y), x·0 + y·0 (z), per (x, y) choice
    const float x_hh = fadd(yh0, xh), y_hh = fadd(yh, xh0), z_hh = fadd(yh0, xh0);   // s17, s5, s6
    const float x_lh = fadd(yh0, xl), y_lh = fadd(yh, xl0), z_lh = fadd(yh0, xl0);   // s7, s16, s0
    const float x_ll = fadd(yl0, xl), y_ll = fadd(yl, xl0), z_ll = fadd(yl0, xl0);   // s1, s22, s2
    const float x_hl = fadd(xh, yl0), y_hl = fadd(xh0, yl), z_hl = fadd(xh0, yl0);   // s3, s18, s4
    const float r[8][3] = {
        {fadd(zl0, x_ll), fadd(zl0, y_ll), fadd(z_ll, zl)},                              // s11, s13, s9
        {fadd(x_hl, zl0), fadd(y_hl, zl0), fadd(z_hl, zl)},                              // s10, s15, s2
        {fadd(x_lh, zl0), fadd(y_lh, zl0), fadd(z_lh, zl)},                              // s7, s16, s18
        {fadd(x_hh, zl0), fadd(y_hh, zl0), fadd(z_hh, zl)},                              // s3, s4, s5
        {fadd(zh0, x_ll), fadd(zh0, y_ll), fadd(zh, z_ll)},                              // s14, s12, s8
        {fadd(zh0, x_hl), fadd(zh0, y_hl), fadd(zh, z_hl)},                              // s29, s30, s31
        {fadd(zh0, x_lh), fadd(zh0, y_lh), fadd(z_lh, zh)},                              // s26, s27, s28
        {fadd(zh0, x_hh), fadd(zh0, y_hh), fadd(z_hh, zh)}};                             // s24, s25, s21
    std::memcpy(c, r, sizeof r);
}

/// p = fmadd(r.z, cz, fmadd(r.y, cy, fmadd(r.x, cx, r.w)))
float row_point(const float (&r)[4], float cx, float cy, float cz) {
    return fmadd(r[2], cz, fmadd(r[1], cy, fmadd(r[0], cx, r[3])));
}

/// 0x8049e388..0x8049e520: the LookAt camera's inline matrix update
void look_at_update(LightCamera& c) {
    const double ex = c.eye_d[0], ey = c.eye_d[1], ez = c.eye_d[2];
    const double ax = c.at_d[0], ay = c.at_d[1], az = c.at_d[2];
    if (ez == az && ey == ay && ex == ax) return;                       // cset eq; fccmp; b.eq; tbnz
    // z = normalize((float)(eye − at))
    const float dx = (float)dsub(ex, ax), dy = (float)dsub(ey, ay), dz = (float)dsub(ez, az);
    float zx, zy, zz;
    normalize3(dx, dy, dz, zx, zy, zz);
    // x = normalize(up × z)
    const float ux = c.up[0], uy = c.up[1], uz = c.up[2];
    const float cx = fnmsub(uy, zz, fmul(uz, zy));                     // fnmsub s17, s7, s3, s17
    const float cy = fnmsub(uz, zx, fmul(ux, zz));                     // fnmsub s18, s16, s5, s18
    const float cz = fnmsub(ux, zy, fmul(uy, zx));                     // fnmsub s19, s19, s4, s7
    float xx, xy, xz;
    normalize3(cx, cy, cz, xx, xy, xz);
    // y = z × x
    const float yx = fnmsub(xz, zy, fmul(xy, zz));
    const float yy = fnmsub(xx, zz, fmul(xz, zx));
    const float yz = fnmsub(xy, zx, fmul(xx, zy));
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
    const double tx = dmadd(ex, (double)xx, dmadd(ey, (double)xy, dmul(ez, (double)xz)));
    const double ty = dmadd(ez, (double)yz, dmadd(ey, (double)yy, dmul(ex, (double)yx)));
    const double tz = dmadd(ex, (double)zx, dmadd(ey, (double)zy, dmul(ez, (double)zz)));
    c.view[0][3] = fneg((float)tx);
    c.view[1][3] = fneg((float)ty);
    c.view[2][3] = fneg((float)tz);
}

/// 0x8049e928..0x8049e9e8: the ortho projection's inline update
void ortho_update(LightProjection& p, float left, float right, float bottom, float top, float near_z, float far_z,
                  int32_t global_depth_mode) {
    float (&m)[4][4] = p.matrix;
    const float sum_x = fadd(right, left);
    const float sum_y = fadd(bottom, top);
    m[0][1] = 0;
    m[0][2] = 0;                                                        // str xzr, [+0x1a8]
    m[1][0] = 0;
    m[1][2] = 0;
    const float width = fsub(right, left);
    const float height = fsub(top, bottom);
    const float half_h = fmul(height, kHalf);
    m[1][1] = fdiv(2.0f, height);
    const float half_w = fmul(width, kHalf);
    m[0][0] = fdiv(2.0f, width);
    m[0][3] = fdiv(fmul(sum_x, kMinusHalf), half_w);
    m[1][3] = fdiv(fmul(sum_y, kMinusHalf), half_h);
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
    const float inv = fdiv(1.0f, fsub(b, a));
    if (mode == 0) {
        m[2][2] = fmul(inv, kMinusTwo);
        m[2][3] = fmul(fadd(far_z, near_z), fneg(inv));
    } else if (mode == 1) {
        m[2][2] = fneg(inv);
        m[2][3] = fmul(a, fneg(inv));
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
        for (int k = 0; k < 4; k++) d[k] = fneg(s[k]);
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
    r[2][1] = fmul(scale, m[2][1]);
    r[2][0] = fmul(scale, m[2][0]);
    r[2][2] = fmul(fmadd(offset, m[3][2], m[2][2]), scale);            // fmla s5, s4, v2.s[2]; fmul
    r[2][3] = fmadd(offset, m[3][3], fmul(scale, m[2][3]));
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
    const float cx = fmul(fadd(x1, x0), kHalf);
    const float cy = fmul(fadd(y1, y0), kHalf);
    const float cz = fmul(fadd(z1, z0), kHalf);
    const float hx = fmul(fadd(fsub(x1, x0), light.box_pad[0]), kHalf);
    const float hy = fmul(fadd(fsub(y1, y0), light.box_pad[1]), kHalf);
    const float hz = fmul(fadd(fsub(z1, z0), light.box_pad[2]), kHalf);
    light.box_min[0] = fsub(cx, hx);
    light.box_max[0] = fadd(hx, cx);
    light.box_min[1] = fsub(cy, hy);
    light.box_max[1] = fadd(hy, cy);
    light.box_min[2] = fsub(cz, hz);
    light.box_max[2] = fadd(hz, cz);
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
    corners(light.camera_box_min, light.camera_box_max, c);
    auto sum = [&](int k, int a, int b, int d, int e) {   // ((c1 + c0) + (ca + cb)) + ((cd + ce) + c6)) + c7
        return fadd(fadd(fadd(fadd(c[1][k], c[0][k]), fadd(c[a][k], c[b][k])), fadd(fadd(c[d][k], c[e][k]), c[6][k])),
                    c[7][k]);
    };
    const float sum_x = sum(0, 2, 3, 4, 5);
    const float sum_y = sum(1, 2, 3, 4, 5);
    const float sum_z = sum(2, 4, 5, 2, 3);
    const float ey = fmul(sum_y, kEighth);
    const float ex = fmul(sum_x, kEighth);
    const float ez = fmul(sum_z, kEighth);
    cam.eye[0] = ex;
    cam.eye[1] = ey;
    cam.eye[2] = ez;
    cam.eye_d[0] = (double)ex;
    cam.eye_d[1] = (double)ey;
    cam.eye_d[2] = (double)ez;
    const float dx = light.direction[0], dy = light.direction[1], dz = light.direction[2];
    const float az = fadd(dz, ez);
    const float ax = fadd(ex, dx);
    const float ay = fadd(ey, dy);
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
    const float extent = fsub(max_z, min_z);
    const float lacking = fsub(light.min_depth, extent);
    const float far_z = fadd(extent < light.min_depth ? lacking : 0.0f, max_z);   // fcmp; movi d4; fcsel mi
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
        const float c00 = fmadd(m11, m22, fnmul(m12, m21));            // fnmul; fmla
        const float c01 = fnmsub(m20, m12, fmul(m10, m22));            // fnmsub s19, s16, s2, s19
        const float c02 = fnmsub(m10, m21, fmul(m20, m11));            // fnmsub s6, s7, s0, s6
        const float det = fmadd(c02, m02, fmadd(c01, m01, fmul(c00, m00)));
        if (det != 0.0f) {                                              // b.eq B121 (NaN: goes on)
            const float inv = fdiv(1.0f, det);
            const float r02 = fnmsub(m01, m12, fmul(m02, m11));
            const float r12 = fnmsub(m02, m10, fmul(m12, m00));
            const float r01 = fnmsub(m02, m21, fmul(m01, m22));
            const float r11 = fnmsub(m22, m00, fmul(m02, m20));
            const float r21 = fnmsub(m20, m01, fmul(m21, m00));
            const float r22 = fnmsub(m11, m00, fmul(m10, m01));
            const float a00 = fmul(inv, c00), a10 = fmul(inv, c01), a20 = fmul(inv, c02);
            const float a02 = fmul(inv, r02), a12 = fmul(inv, r12);
            const float a01 = fmul(inv, r01), a11 = fmul(inv, r11);
            const float a21 = fmul(inv, r21), a22 = fmul(inv, r22);
            const float t0 = fnmadd(m23, a02, fmadd(m13, a01, fmul(m03, a00)));
            const float t1 = fnmadd(m23, a12, fmadd(m13, a11, fmul(m03, a10)));
            const float t2 = fnmadd(m23, a22, fmadd(m13, a21, fmul(m03, a20)));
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
    float depth = fsub(far_p, near_p);
    if (!(depth >= 0.0f)) depth = fneg(depth);                               // b.lt / fcsel lt: taken on NaN (negated)
    // the near for the offset: the field reloaded (default getNear), else getNear called a second time (0x804a0580)
    const float near_field = proj.near_function == constants.near_default
                                 ? proj.near_z
                                 : call_light_projection_near(proj.near_function, light);
    float sx = fadd(proj.right, proj.right);
    if (!(sx >= 0.0f)) sx = fneg(sx);                                   // b.lt (NaN: negated)
    float sy = fadd(proj.top, proj.top);
    if (!(sy >= 0.0f)) sy = fneg(sy);                                   // b.lt (NaN: negated)
    const float zc = fmul(fmadd(std::fabs(near_field), kMinusTwo, depth), kMinusHalf);   // fmadd s0, s0, s11, s16; fmul s9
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
