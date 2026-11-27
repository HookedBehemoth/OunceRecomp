// The cull volume's box test (cull_frustum_aabb 0x80029240); the overview is in cull/frustum_aabb.h. Exactness: the
// lane compares keep the A64 NaN rule (fcmgt / fcmge: a NaN compares false), the plane sum keeps the engine's
// ext / fadd / faddp order.
#include "port/cull/frustum_aabb.h"

namespace hr::port::cull {

/// The box against V's own bounding box. Any lane of V's min above the box's max, or any lane of the box's min above
/// V's max, puts the box outside (fcmgt over the 4 lanes x, y, z, w; NaN compares false, so a NaN lane never
/// rejects). (0x80029248..0x80029274)
bool cull_volume_box_outside(const CullVolume& v, const CullBox& b) {
    bool any = false;
    for (int l = 0; l < 4; l++) any = any || (v.min[l] > b.max[l]);
    if (any) return true;
    for (int l = 0; l < 4; l++) any = any || (b.min[l] > v.max[l]);
    return any;
}

/// One plane against the box's p-vertex. The point q takes the box's min in each lane where the plane's lane is >= 0
/// (fcmge; a NaN lane takes the max), else the max; s = ((n2*q2 + n0*q0) + (n3*q3 + n1*q1)) + d, the box is outside
/// when s > 0 (an unordered s is inside). (0x800292a0..0x800292cc)
bool cull_volume_plane_outside(const CullVolumePlane& p, const CullBox& b) {
    float q[4], m[4];
    for (int l = 0; l < 4; l++) q[l] = p.normal[l] >= 0.0f ? b.min[l] : b.max[l];   // fcmge; bsl
    for (int l = 0; l < 4; l++) m[l] = p.normal[l] * q[l];                           // fmul v2.4s
    const float lo = m[2] + m[0];                                                    // ext #8; fadd v2.2s
    const float hi = m[3] + m[1];
    const float s = (lo + hi) + p.d;                                                 // faddp; fadd s2, s2, s3
    return s > 0.0f;                                                                 // b.gt (unordered: inside)
}

/// The whole test: the optional bounding-box rejection, then every plane in order; the first plane the box lies
/// outside ends the test with 0. (0x80029240..0x800292e4)
bool cull_frustum_aabb(const CullVolume& v, const CullBox& b) {
    if (v.test_box != 0 && cull_volume_box_outside(v, b)) return false;   // 0x80029240..0x8002927c
    const int32_t n = v.plane_count;
    if (n < 1) return true;                                                // 0x800292e0
    for (int32_t k = 0; k < n; k++)                                        // 0x800292a0..0x800292d8 (subs / cset hs)
        if (cull_volume_plane_outside(v.planes[k], b)) return false;
    return true;
}

}  // namespace hr::port::cull
