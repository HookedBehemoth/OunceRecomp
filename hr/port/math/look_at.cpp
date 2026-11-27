// f_807339c0 (130 instructions, whole); verified by line on 2026-11-27 (see the header)
#include "port/math/look_at.h"

#include <bit>
#include <cmath>
#include <cstdint>

#include "port/math/a64_arith.h"

namespace hr::port::math {

namespace {

using a64::fdiv;
using a64::fmadd;
using a64::fmul;
using a64::fsqrt;

constexpr uint32_t kUnitEpsilonBits = 0x29cccccdu;   // 9.09e-14 (mov / movk)
constexpr uint32_t kInfRescaleBits = 0x1f13cd3bu;    // g_83e60ccc: 3.13e-20

float bits(uint32_t u) { return std::bit_cast<float>(u); }
float fneg(float v) { return std::bit_cast<float>(std::bit_cast<uint32_t>(v) ^ 0x80000000u); }
/// fnmsub s, sn, sm, sa: sn * sm - sa, fused (FPMulAdd(-sa, sn, sm))
float fnmsub(float n, float m, float a) { return fmadd(n, m, fneg(a)); }

// The double instructions with A64's NaN results (as math/a64_arith.h's float ones)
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
double dsub(double n, double m) { double o; return d_nans2(n, m, o) ? o : d_or_default(n - m); }
double dmul(double n, double m) { double o; return d_nans2(n, m, o) ? o : d_or_default(n * m); }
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
/// fcvt s, d / fcvt d, s: a NaN made quiet with its payload kept (the host's conversions do the same)
float to_f(double v) { return (float)v; }
double to_d(float v) { return (double)v; }

/// The unit vector of (x, y, z): the squares x, y, z in order (fmul, fmadd, fmadd); 0 at or under the epsilon; an
/// infinite length rescales first; the scale is the first operand of the products
void unit_xyz(float x, float y, float z, float& ox, float& oy, float& oz) {
    const float len = fsqrt(fmadd(z, z, fmadd(y, y, fmul(x, x))));
    if (len <= bits(kUnitEpsilonBits)) {                                // b.ls
        ox = oy = oz = 0.0f;
    } else if (len == INFINITY) {                                       // B9 / B10
        const float k = bits(kInfRescaleBits);
        const float sx = fmul(x, k), sy = fmul(y, k), sz = fmul(z, k);
        const float inv = fdiv(1.0f, fsqrt(fmadd(sz, sz, fmadd(sy, sy, fmul(sx, sx)))));
        ox = fmul(inv, sx);
        oy = fmul(inv, sy);
        oz = fmul(inv, sz);
    } else {
        const float inv = fdiv(1.0f, len);
        ox = fmul(inv, x);
        oy = fmul(inv, y);
        oz = fmul(inv, z);
    }
}

}  // namespace

void look_at_camera_update(const LookAtInput& c, float view[12]) {
    const double ex = c.eye[0], ey = c.eye[1], ez = c.eye[2];
    const double ax = c.at[0], ay = c.at[1], az = c.at[2];
    if (ex == ax && ey == ay && ez == az) return;                       // fcmp; fccmp eq ×2; b.eq
    // B1..B3 / B9: z
    float zx, zy, zz;
    unit_xyz(to_f(dsub(ex, ax)), to_f(dsub(ey, ay)), to_f(dsub(ez, az)), zx, zy, zz);
    // B4..B6 / B10: x = unit(up x z)
    const float ux = c.up[0], uy = c.up[1], uz = c.up[2];
    const float cx = fnmsub(uy, zz, fmul(uz, zy));
    const float cy = fnmsub(uz, zx, fmul(ux, zz));
    const float cz = fnmsub(ux, zy, fmul(uy, zx));
    float xx, xy, xz;
    unit_xyz(cx, cy, cz, xx, xy, xz);
    // B7: y = z x x; the translations in double
    const float yx = fnmsub(xz, zy, fmul(xy, zz));
    const float yy = fnmsub(xx, zz, fmul(xz, zx));
    const float yz = fnmsub(xy, zx, fmul(xx, zy));
    const double tx = dmadd(ex, to_d(xx), dmadd(ey, to_d(xy), dmul(ez, to_d(xz))));
    const double ty = dmadd(ez, to_d(yz), dmadd(ey, to_d(yy), dmul(ex, to_d(yx))));
    const double tz = dmadd(ex, to_d(zx), dmadd(ey, to_d(zy), dmul(ez, to_d(zz))));
    view[0] = xx;
    view[1] = xy;
    view[2] = xz;
    view[3] = fneg(to_f(tx));
    view[4] = yx;
    view[5] = yy;
    view[6] = yz;
    view[7] = fneg(to_f(ty));
    view[8] = zx;
    view[9] = zy;
    view[10] = zz;
    view[11] = fneg(to_f(tz));
}

}  // namespace hr::port::math
