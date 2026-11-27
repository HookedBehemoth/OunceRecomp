// Verified against 0x8356d490 .. 0x8356d590 by line on 2026-11-27: 0 deviations fixed
// The camera record's box test (header: hr/port/ccs_camera_aabb.h). Addresses as `dis.py 0x8356d490 0x8356d594`.
#include "port/ccs_camera_aabb.h"

#include <cmath>

#include "port/a64.h"

namespace hr::port {

namespace {

/// fminv s, v.4s: min(min(v0, v1), min(v2, v3)), NaN-propagating
float fminv4(const float v[4]) { return fmin_a64(fmin_a64(v[0], v[1]), fmin_a64(v[2], v[3])); }

/// fcmlt v, #0.0 then bsl (mask ? hi : lo)
float sel_neg(float n, float hi, float lo) { return n < 0.0f ? hi : lo; }

/// one lane of the plane sums: fmul v6 = n.x · sel.x; fmla v6 += sel.y · n.y; fmla v6 += sel.z · n.z; fadd d + v6
float plane_lane(const float p[4], const float lo[3], const float hi[3]) {
    const float sx = sel_neg(p[0], hi[0], lo[0]);
    const float sy = sel_neg(p[1], hi[1], lo[1]);
    const float sz = sel_neg(p[2], hi[2], lo[2]);
    float v = p[0] * sx;
    v = std::fma(sy, p[1], v);
    v = std::fma(sz, p[2], v);
    return p[3] + v;
}

}  // namespace

uint32_t cull_camera_aabb_test5(const CcsCameraBox& c, const float lo[3], const float hi[3]) {
    // 0x8356d490..0x8356d4bc: Chi - lo (the 4th lane 0)
    const float d0[4] = {c.f25c[0] - lo[0], c.f25c[1] - lo[1], c.f25c[2] - lo[2], 0.0f};
    if (fminv4(d0) < 0.0f) return 0;                                      // b.mi
    // 0x8356d4c0..0x8356d4f8: hi - Clo
    const float d1[4] = {hi[0] - c.f250[0], hi[1] - c.f250[1], hi[2] - c.f250[2], 0.0f};
    if (fminv4(d1) < 0.0f) return 0;
    // 0x8356d4fc..0x8356d540: the planes at C+0x1f0, +0x200, +0x210 (lane 3, C+0x220, set to 0)
    const float m[4] = {plane_lane(c.f1f0[0], lo, hi), plane_lane(c.f1f0[1], lo, hi), plane_lane(c.f1f0[2], lo, hi),
                        0.0f};
    if (fmaxv4(m) > 0.0f) return 0;                                       // b.gt
    // 0x8356d544..0x8356d580: the planes at C+0x230, +0x240 (fmaxp)
    const float a = plane_lane(c.f1f0[4], lo, hi), b = plane_lane(c.f1f0[5], lo, hi);
    if (fmax_a64(a, b) > 0.0f) return 0;
    return 1;
}

}  // namespace hr::port
