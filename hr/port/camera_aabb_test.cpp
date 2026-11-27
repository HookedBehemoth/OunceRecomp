// Verified against 0x8356d390 .. 0x8356d48c by line on 2026-11-27: 0 deviations fixed
// camera_aabb_test (header: hr/port/camera_aabb_test.h). Blocks as `re fn 0x8356d390` prints them.
#include "port/camera_aabb_test.h"

#include <cmath>

#include "port/a64.h"

namespace hr::port {

namespace {

/// fminv s, v.4s: the architecture's pairwise reduction, min(min(v0, v1), min(v2, v3))
float fminv4(const float v[4]) { return fmin_a64(fmin_a64(v[0], v[1]), fmin_a64(v[2], v[3])); }

/// d + n·corner for a plane at p (nx, ny, nz, d): the corner takes max on an axis with n < 0 (fcmlt; NaN: min)
float plane_corner(const float p[4], const float mn[3], const float mx[3]) {
    const float sx = p[0] < 0.0f ? mx[0] : mn[0];                       // fcmlt, bsl
    const float sy = p[1] < 0.0f ? mx[1] : mn[1];
    const float sz = p[2] < 0.0f ? mx[2] : mn[2];
    float v = p[0] * sx;                                                // fmul vN, v16, sel
    v = std::fma(sy, p[1], v);                                          // fmla vN, sel_y, v17
    v = std::fma(sz, p[2], v);                                          // fmla vN, sel_z, v18
    return p[3] + v;                                                    // fadd vN, v19, vN
}

}  // namespace

bool camera_aabb_test(const CameraWorldBounds& c, const float mn[3], const float mx[3]) {
    // B0: the record's max against the box's min
    const float a[4] = {c.f25c[0] - mn[0], c.f25c[1] - mn[1], c.f25c[2] - mn[2], 0.0f};   // fsub; mov v0.s[3], wzr
    if (fminv4(a) < 0.0f) return false;                                 // fcmp #0; b.mi
    // B1: the box's max against the record's min
    const float b[4] = {mx[0] - c.f250[0], mx[1] - c.f250[1], mx[2] - c.f250[2], 0.0f};
    if (fminv4(b) < 0.0f) return false;
    // B2: planes 0..3
    const float e[4] = {plane_corner(c.f1f0[0], mn, mx), plane_corner(c.f1f0[1], mn, mx),
                        plane_corner(c.f1f0[2], mn, mx), plane_corner(c.f1f0[3], mn, mx)};
    if (fmaxv4(e) > 0.0f) return false;                                 // fmaxv; fcmp #0; b.gt
    // B3: planes 4..5
    const float e4 = plane_corner(c.f1f0[4], mn, mx), e5 = plane_corner(c.f1f0[5], mn, mx);
    if (fmax_a64(e4, e5) > 0.0f) return false;                          // fmaxp s0, v0.2s; b.gt
    return true;                                                        // B4
}

}  // namespace hr::port
