// Verified against 0x835c1d10 .. 0x835c21a0 by line on 2026-11-27: 0 deviations fixed, 1 listed (hr/port/ccs_model_sphere.h)
// The model-level view test of a sphere (header: hr/port/ccs_model_sphere.h). Addresses as
// `work/re-scratch/p2/tools/dis.py 0x835c1d10 0x835c21b0`.
#include "port/ccs_model_sphere.h"

#include <cmath>

#include "port/a64.h"

namespace hr::port {

namespace {

/// 0x835c1e4c..0x835c1e68
void lose_view_bit(CcsViewRecord& r, uint8_t b22) {
    const uint32_t keep = b22 == 0 ? 0xfffffffcu : ~(1u << (b22 & 31));
    r.w10 = keep & r.w10;
}

/// the 4 side planes (ld4 .4s from C+0x08): fmul nx · vx, fmla ny · vy, fmla nz · z, fsub d; fmaxv
float side_planes_max(const CameraRecord& c, float vx, float vy, float z) {
    float m[4];
    for (int i = 0; i < 4; i++) m[i] = std::fma(c.f08[i][2], z, std::fma(c.f08[i][1], vy, c.f08[i][0] * vx)) - c.f08[i][3];
    return fmaxv4(m);
}

/// 0x835c1e70..0x835c1ee4: the second camera's test of the sphere; false clears R+0x10 bit 3
bool second_camera_passes(const CcsCamera& c2, const float s[4]) {
    const float x = s[0], y = s[1], z = s[2], r = s[3];
    float p[4];
    for (int i = 0; i < 4; i++)                                           // fmul, fmla, fmla, fadd (by columns)
        p[i] = c2.f108[3][i] + std::fma(c2.f108[2][i], z, std::fma(c2.f108[1][i], y, c2.f108[0][i] * x));
    if (c2.base.f1c8 - r > -p[2]) return false;                           // b.gt
    float m[4];
    for (int i = 0; i < 4; i++)
        m[i] = std::fma(c2.base.f08[i][2], p[2], std::fma(c2.base.f08[i][1], p[1], c2.base.f08[i][0] * p[0])) -
               c2.base.f08[i][3];
    return fmaxv4(m) < r;                                                 // b.mi
}

}  // namespace

void cull_model_sphere_view_test(float z, CcsViewRecord& r, const float s[4], uint32_t flags) {
    const CcsView* V = r.q00;                                             // 0x835c1d2c
    const uint8_t b22 = r.q08->b022;
    const CcsCamera& C = *V->q018[b22];
    const Occluder* O = (flags >> 4 & 1) ? V->q818 : nullptr;             // 0x835c1d3c, 0x835c1dc0
    const CameraRecord& c = C.base;
    bool culled;
    if (!O) {                                                             // 0x835c1d40..0x835c1d9c
        const float rad = s[3];
        if (c.f1c8 - rad > -z) {                                          // b.gt
            culled = true;
        } else {
            // ld4 .2s from C+0xa8: rows 0 and 1 side by side; fmul x, fmla y, fmla z, fadd w
            const float vx = c.fa8[0][3] + std::fma(c.fa8[0][2], s[2], std::fma(c.fa8[0][1], s[1], c.fa8[0][0] * s[0]));
            const float vy = c.fa8[1][3] + std::fma(c.fa8[1][2], s[2], std::fma(c.fa8[1][1], s[1], c.fa8[1][0] * s[0]));
            culled = !(side_planes_max(c, vx, vy, z) < rad);              // b.pl
        }
    } else {                                                              // 0x835c1dc8..0x835c1e44
        const float rad = s[3];
        const float d = rad - z;
        if (c.f1c8 > d || std::isnan(c.f1c8) || std::isnan(d)) {          // b.hi: greater or unordered
            culled = true;
        } else {
            const float vx = std::fma(c.fa8[0][2], s[2], std::fma(c.fa8[0][0], s[0], c.fa8[0][1] * s[1])) + c.fa8[0][3];
            const float vy = c.fa8[1][3] + std::fma(c.fa8[1][2], s[2], std::fma(c.fa8[1][0], s[0], s[1] * c.fa8[1][1]));
            if (!(side_planes_max(c, vx, vy, z) < rad)) {                 // b.mi to 0x835c1ee8, else culled
                culled = true;
            } else {
                const float nearest = -z - rad;                           // 0x835c1ee8
                if (nearest < O->f6a0) {                                  // b.mi
                    culled = false;
                } else {
                    // 0x835c1efc..0x835c2110: cull_occluder_sphere_test's operations, inlined
                    const float v[3] = {vx, vy, z};
                    const uint32_t t = cull_occluder_sphere_test(*O, v, rad, nearest);
                    if (!(t & 1)) {                                       // 0x835c2114
                        culled = false;
                    } else if (t & 6) {                                   // 0x835c2130
                        r.w30 = r.w30 | (t & 6);
                        culled = false;
                    } else {
                        culled = true;                                    // 0x835c2120 (b22 re-read)
                    }
                }
            }
        }
    }
    if (culled) lose_view_bit(r, r.q08->b022);
    // 0x835c1da0
    if (r.w24 >> 3 & 1) {
        if (!second_camera_passes(*V->q030, s)) r.w10 = r.w10 & 0xfffffff7u;   // 0x835c1ed8
    }
}

}  // namespace hr::port
