// Verified against 0x80733120..0x80733614 by line on 2026-11-27: 0 deviations fixed; see the header
#include "port/shadow/sun_shadow_cascade_setup.h"

#include <bit>
#include <cmath>
#include <cstring>

#include "port/shadow/cascade_planes_build.h"

namespace hr::port::shadow {

void cascade_record_setup(CascadeFitRecord& r, const CascadeFitState& state, const float camera_view[12],
                          const float camera_proj[16], float near_distance, float far_distance, float epsilon,
                          uint64_t g_84c9e680) {
    r.near_distance = near_distance;                                          // str s0, [x0, #0x144]
    r.far_distance = far_distance;                                            // str s1, [x0, #0x154]
    if (r.matrix_calc_type == MatrixCalcType::kType2)                         // ldr w8, [x0, #0x70]; cmp #2
        cascade_light_basis_type2(state, r.light_view, r.light_proj, g_84c9e680);   // B22
    else
        cascade_light_basis(state, r.light_view, r.light_proj, camera_view);  // B1
    r.same_point_epsilon = epsilon;                                           // str s10, [x19, #0x130]
    sun_shadow_slice_body(r, camera_view, camera_proj, near_distance, far_distance);   // s0 / s1 the arguments
    std::memcpy(r.camera_view, camera_view, sizeof r.camera_view);            // ldr q / str q ×3
    std::memcpy(r.camera_proj, camera_proj, sizeof r.camera_proj);            // ×4
    const uint8_t fit_type = state.fit_type;                                  // ldrb w8, [x21, #0x70]
    r.planes.plane_count = 0;                                                 // str wzr, [x19, #0x490]
    r.fit_type = fit_type;                                                    // strb w8, [x19, #0x614]

    if (fit_type == 1) {
        r.box_fn[0] = kFitBoxFn; r.box_fn[1] = 0;                         // stp x8, xzr, [x19, #0x48]
        r.sphere_fn[0] = kFitSphereFn; r.sphere_fn[1] = 0;                // stp x8, xzr, [x19, #0x38]
        sun_shadow_lispsm_fit(r, r.camera_view, 1, &kLispsmFitArg, 0.0f, 0.0f);

        // B3..B5, B21: L = -(row 2 of the basis), unit; zero at or below the epsilon (or NaN)
        const float y = r.light_view[9], x = r.light_view[8], z = r.light_view[10];   // +0x17c, +0x178, +0x180
        float light[3] = {0.0f, 0.0f, 0.0f};
        const float len = std::sqrt(std::fma(z, z, std::fma(x, x, y * y)));
        if (len <= std::bit_cast<float>(kLightDirEpsilonBits)) {
            // b.ls B6 with s8 = s4 = s5 = 0
        } else if (len == std::bit_cast<float>(0x7f800000u)) {                 // B21
            const float k = std::bit_cast<float>(kLightDirRescaleBits);
            const float y2 = y * k, x2 = x * k, z2 = z * k;
            const float rl = 1.0f / std::sqrt(std::fma(z2, z2, std::fma(x2, x2, y2 * y2)));
            light[0] = x2 * rl; light[1] = y2 * rl; light[2] = z2 * rl;
        } else {                                                              // B5
            const float rl = 1.0f / len;
            light[0] = rl * -x; light[1] = rl * -y; light[2] = rl * -z;
        }

        // B6: the slice's NDC z through the fitted projection: (p11 - p10·d) / (p15 - p14·d)
        const float* p = r.camera_proj;
        const float n = r.near_distance, f = r.far_distance;                  // re-read: +0x144 / +0x154
        const float z0 = std::fma(-p[10], n, p[11]) / std::fma(-p[14], n, p[15]);
        const float z1 = std::fma(-p[10], f, p[11]) / std::fma(-p[14], f, p[15]);
        cascade_planes_build(r.planes, r.camera_view, r.camera_proj, light, 1, z0, z1);

        // B6..B20: the NDC box corners through the basis; the last corner index equal to each extreme
        for (int k = 0; k < 3; k++) r.corner_min[k] = -1, r.corner_max[k] = -1;
        static constexpr float kCorners[8][3] = {
            {-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}, {-1, 1, -1}, {1, 1, -1}, {1, 1, 1}, {-1, 1, 1},
        };
        const float* m = r.light_view;                                        // loaded once (0x807332f4..)
        float mn[3] = {std::bit_cast<float>(0x7f7fffffu), std::bit_cast<float>(0x7f7fffffu),
                       std::bit_cast<float>(0x7f7fffffu)};
        float mx[3] = {-mn[0], -mn[0], -mn[0]};
        for (int32_t c = 0; c != 8; c++) {
            const float cx = kCorners[c][0], cy = kCorners[c][1], cz = kCorners[c][2];
            const float v[3] = {m[3] + std::fma(m[2], cz, std::fma(m[0], cx, m[1] * cy)),
                                m[7] + std::fma(m[6], cz, std::fma(m[4], cx, m[5] * cy)),
                                m[11] + std::fma(m[10], cz, std::fma(m[8], cx, m[9] * cy))};
            for (int k = 0; k < 3; k++) mn[k] = mn[k] > v[k] ? v[k] : mn[k];        // fcsel gt
            for (int k = 0; k < 3; k++) mx[k] = mx[k] < v[k] ? v[k] : mx[k];        // fcsel mi
            for (int k = 0; k < 3; k++)
                if (mn[k] == v[k]) r.corner_min[k] = c;
            for (int k = 0; k < 3; k++)
                if (mx[k] == v[k]) r.corner_max[k] = c;
        }
    } else {                                                                  // B23
        r.box_fn[0] = kPlainBoxFn; r.box_fn[1] = 0;   // stp x8, xzr, [x19, #0x48]
        r.sphere_fn[0] = kPlainSphereFn; r.sphere_fn[1] = 0;   // stp x8, xzr, [x19, #0x38]
        std::memcpy(r.planes_view, r.light_view, sizeof r.planes_view);      // R+0x158..+0x1c8 to +0x238..
        std::memcpy(r.planes_proj, r.light_proj, sizeof r.planes_proj);
        cascade_planes_build(r.planes, r.planes_view, r.planes_proj, nullptr, 0, -1.0f, 1.0f);
    }

    // B24: the twelve boxes reset to (FLT_MAX ×3, -FLT_MAX ×3)
    for (auto& b : r.boxes) {
        b[0] = b[1] = b[2] = std::bit_cast<float>(0x7f7fffffu);
        b[3] = b[4] = b[5] = std::bit_cast<float>(0xff7fffffu);
    }
}

}  // namespace hr::port::shadow
