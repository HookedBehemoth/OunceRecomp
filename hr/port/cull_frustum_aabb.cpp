// The cull volume's box test (header: hr/port/cull_frustum_aabb.h). Addresses as tools/re/re --game games/oot asm
// prints them.
#include "port/cull_frustum_aabb.h"

namespace hr::port {

bool cull_volume_box_outside(const CullVolume& v, const CullBox& b) {
    // ldr q0, [V]; ldr q1, [box+0x10]; fcmgt v0.4s, v0.4s, v1.4s; addv; cbnz (0x80029248..0x8002925c)
    bool any = false;
    for (int l = 0; l < 4; l++) any = any || (v.min[l] > b.max[l]);
    if (any) return true;
    // ldr q0, [box]; ldr q1, [V+0x10]; fcmgt; addv; cbz (0x80029260..0x80029274)
    for (int l = 0; l < 4; l++) any = any || (b.min[l] > v.max[l]);
    return any;
}

bool cull_volume_plane_outside(const CullVolumePlane& p, const CullBox& b) {
    // fcmge v3.4s, v2.4s, #0.0; bsl v3.16b, v0.16b (min), v1.16b (max)
    float q[4], m[4];
    for (int l = 0; l < 4; l++) q[l] = p.p[l] >= 0.0f ? b.min[l] : b.max[l];
    for (int l = 0; l < 4; l++) m[l] = p.p[l] * q[l];                      // fmul v2.4s, v2.4s, v3.4s
    const float lo = m[2] + m[0];                                          // ext #8; fadd v2.2s, v3.2s, v2.2s
    const float hi = m[3] + m[1];
    const float s = (lo + hi) + p.d;                                       // faddp; ldr s3, [x9]; fadd s2, s2, s3
    return s > 0.0f;                                                       // fcmp s2, #0.0; b.gt (unordered: inside)
}

bool cull_frustum_aabb(const CullVolume& v, const CullBox& b) {
    if (v.we4 != 0 && cull_volume_box_outside(v, b)) return false;        // 0x80029240..0x8002927c
    const int32_t n = v.we0;                                               // 0x80029280
    if (n < 1) return true;                                                // 0x800292e0
    for (int32_t k = 0; k < n; k++)                                        // 0x800292a0..0x800292d8 (subs / cset hs)
        if (cull_volume_plane_outside(v.planes[k], b)) return false;       // cset w0, le; b.gt
    return true;
}

}  // namespace hr::port
