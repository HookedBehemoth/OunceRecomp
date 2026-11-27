// The camera record's world-bounds box tests (cull_camera_aabb_test 0x8356d390, cull_camera_aabb_test5 0x8356d490);
// the overview is in cull/camera_aabb.h. Exactness: the reductions are the A64 fminv / fmaxv / fmaxp pairings
// (NaN-propagating), the plane sums keep the fmul / fmla / fmla / fadd order.
#include "port/cull/camera_aabb.h"

#include <cmath>

#include "port/a64.h"

namespace hr::port::cull {

namespace {

/// fminv s, v.4s: the architecture's pairwise reduction, min(min(v0, v1), min(v2, v3)), NaN-propagating
float fminv4(const float v[4]) { return fmin_a64(fmin_a64(v[0], v[1]), fmin_a64(v[2], v[3])); }

/// d + n·corner for a plane p (nx, ny, nz, d): the corner takes max on an axis with n < 0 (fcmlt; NaN: min), else min
float plane_corner(const float p[4], const float mn[3], const float mx[3]) {
    const float sx = p[0] < 0.0f ? mx[0] : mn[0];                       // fcmlt, bsl
    const float sy = p[1] < 0.0f ? mx[1] : mn[1];
    const float sz = p[2] < 0.0f ? mx[2] : mn[2];
    float v = p[0] * sx;                                                // fmul
    v = std::fma(sy, p[1], v);                                          // fmla
    v = std::fma(sz, p[2], v);                                          // fmla
    return p[3] + v;                                                    // fadd
}

}  // namespace

/// The four steps reject in order: the camera box's max below the box's min on an axis, the box's max below the
/// camera box's min (both fminv over the 3 differences and a 0 lane, b.mi: a NaN lane passes), then planes 0..3
/// (fmaxv > 0) and planes 4..5 (fmaxp > 0) with the box's n-vertex. (0x8356d390..0x8356d47c)
bool cull_camera_aabb_test(const CameraWorldBounds& c, const float mn[3], const float mx[3]) {
    const float a[4] = {c.box_max[0] - mn[0], c.box_max[1] - mn[1], c.box_max[2] - mn[2], 0.0f};   // mov v0.s[3], wzr
    if (fminv4(a) < 0.0f) return false;                                 // b.mi
    const float b[4] = {mx[0] - c.box_min[0], mx[1] - c.box_min[1], mx[2] - c.box_min[2], 0.0f};
    if (fminv4(b) < 0.0f) return false;
    const float e[4] = {plane_corner(c.planes[0], mn, mx), plane_corner(c.planes[1], mn, mx),
                        plane_corner(c.planes[2], mn, mx), plane_corner(c.planes[3], mn, mx)};
    if (fmaxv4(e) > 0.0f) return false;                                 // fmaxv; b.gt
    const float e4 = plane_corner(c.planes[4], mn, mx), e5 = plane_corner(c.planes[5], mn, mx);
    if (fmax_a64(e4, e5) > 0.0f) return false;                          // fmaxp s0, v0.2s; b.gt
    return true;
}

namespace {

// cull_camera_aabb_test5's own copy of the helpers above (the same operations). One shared copy would change the host
// compiler's inlining of both functions, so each function keeps its own (port_neutral.py); this fminv4 carries an
// attribute so that g++'s identical-code folding does not merge the two copies.

/// fminv4 as above
[[gnu::unused]] float fminv4_5(const float v[4]) { return fmin_a64(fmin_a64(v[0], v[1]), fmin_a64(v[2], v[3])); }

/// fcmlt v, #0.0 then bsl (n < 0 ? hi : lo)
float select_negative(float n, float hi, float lo) { return n < 0.0f ? hi : lo; }

/// plane_corner as above: fmul n.x·sel.x; fmla sel.y·n.y; fmla sel.z·n.z; fadd d
float plane_corner_5(const float p[4], const float lo[3], const float hi[3]) {
    const float sx = select_negative(p[0], hi[0], lo[0]);
    const float sy = select_negative(p[1], hi[1], lo[1]);
    const float sz = select_negative(p[2], hi[2], lo[2]);
    float v = p[0] * sx;
    v = std::fma(sy, p[1], v);
    v = std::fma(sz, p[2], v);
    return p[3] + v;
}

}  // namespace

/// The same steps with plane 3's lane set to 0 (`mov v6.s[3], wzr` at 0x8356d534), so only planes 0..2 and 4..5
/// can reject. (0x8356d490..0x8356d580)
uint32_t cull_camera_aabb_test5(const CameraWorldBounds& c, const float lo[3], const float hi[3]) {
    const float d0[4] = {c.box_max[0] - lo[0], c.box_max[1] - lo[1], c.box_max[2] - lo[2], 0.0f};
    if (fminv4_5(d0) < 0.0f) return 0;                                      // b.mi
    const float d1[4] = {hi[0] - c.box_min[0], hi[1] - c.box_min[1], hi[2] - c.box_min[2], 0.0f};
    if (fminv4_5(d1) < 0.0f) return 0;
    const float m[4] = {plane_corner_5(c.planes[0], lo, hi), plane_corner_5(c.planes[1], lo, hi),
                        plane_corner_5(c.planes[2], lo, hi), 0.0f};
    if (fmaxv4(m) > 0.0f) return 0;                                       // b.gt
    const float a = plane_corner_5(c.planes[4], lo, hi), b = plane_corner_5(c.planes[5], lo, hi);
    if (fmax_a64(a, b) > 0.0f) return 0;                                  // fmaxp
    return 1;
}

}  // namespace hr::port::cull
