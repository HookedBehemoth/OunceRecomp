// UNVERIFIED f_80733620 (231 instructions, whole); see the header
#include "port/shadow/cascade_light_basis.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "port/math/a64_arith.h"
#include "port/math/look_at.h"

namespace hr::port::shadow {

namespace {

using a64::fadd;
using a64::fdiv;
using a64::fmadd;
using a64::fmul;
using a64::fsqrt;

constexpr uint32_t kUnitEpsilonBits = 0x29cccccdu;   // g_83e604ac: 9.09e-14
constexpr uint32_t kNegRescaleBits = 0x9f13cd3bu;    // g_83e60efc: -3.13e-20 (d and c: the negation is in the scale)
constexpr uint32_t kRescaleBits = 0x1f13cd3bu;       // g_83e60ccc: 3.13e-20 (up)
constexpr uint32_t kParallelBits = 0x34000000u;      // movi v1.2s, #0x34, lsl #24: 2^-23

/// The identity 3x4 at [g_84c9dee0] (0x83f04fc4)
constexpr float kIdentity34[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

float bits(uint32_t u) { return std::bit_cast<float>(u); }
float fneg(float v) { return std::bit_cast<float>(std::bit_cast<uint32_t>(v) ^ 0x80000000u); }
float fabs_(float v) { return std::bit_cast<float>(std::bit_cast<uint32_t>(v) & 0x7fffffffu); }
/// fnmul s, sn, sm: -(sn * sm)
float fnmul(float n, float m) { return fneg(fmul(n, m)); }
/// fmsub s, sn, sm, sa: sa - sn * sm, fused (FPMulAdd(sa, -sn, sm))
float fmsub(float n, float m, float a) { return fmadd(fneg(n), m, a); }

/// -unit(row 2) as B2..B4 / B20 and B5..B7 / B21 compute it: the squares y, x, z; the scale first in the finite path's
/// products (of the negated row), the scaled component first in the infinite path's (the row times -3.13e-20)
void neg_unit(float x, float y, float z, float& ox, float& oy, float& oz) {
    const float len = fsqrt(fmadd(z, z, fmadd(x, x, fmul(y, y))));
    if (len <= bits(kUnitEpsilonBits)) {                                // b.ls
        ox = oy = oz = 0.0f;
    } else if (len == INFINITY) {                                       // B20 / B21
        const float k = bits(kNegRescaleBits);
        const float sy = fmul(y, k), sx = fmul(x, k), sz = fmul(z, k);
        const float inv = fdiv(1.0f, fsqrt(fmadd(sz, sz, fmadd(sx, sx, fmul(sy, sy)))));
        ox = fmul(sx, inv);
        oy = fmul(sy, inv);
        oz = fmul(sz, inv);
    } else {
        const float inv = fdiv(1.0f, len);
        ox = fmul(inv, fneg(x));
        oy = fmul(inv, fneg(y));
        oz = fmul(inv, fneg(z));
    }
}

}  // namespace

void cascade_light_basis(const CascadeFitState& state, float light_view[12], float light_proj[16],
                         const float camera_view[12]) {
    if (light_view != nullptr && (state.fit_type & 1) != 0) {          // B0 / B1
        const float* m = state.view;
        // B2..B4 / B20: c = -unit(camera row 2) (s10, s11, s9)
        float cx, cy, cz;
        neg_unit(camera_view[8], camera_view[9], camera_view[10], cx, cy, cz);
        // B5..B7 / B21: d = -unit(state row 2) (s20, s13, s14)
        float dx, dy, dz;
        neg_unit(m[8], m[9], m[10], dx, dy, dz);
        // B8: the eye -(R^T t)
        const float ex = fmadd(fneg(m[8]), m[11], fmsub(m[0], m[3], fnmul(m[7], m[4])));
        const float ey = fmadd(fneg(m[9]), m[11], fmsub(m[1], m[3], fnmul(m[7], m[5])));
        const float ez = fmadd(fneg(m[10]), m[11], fmsub(m[2], m[3], fnmul(m[7], m[6])));
        // |d x c| (the components' squares y, x, z)
        const float kz = fmadd(dx, cy, fnmul(cx, dy));
        const float ky = fmadd(dz, cx, fnmul(cz, dx));
        const float kx = fmadd(dy, cz, fnmul(cy, dz));
        if (fsqrt(fmadd(kz, kz, fmadd(kx, kx, fmul(ky, ky)))) < bits(kParallelBits)) {   // b.mi: B22
            const bool horizontal = fsqrt(fmadd(dx, dx, fmul(dz, dz))) > fabs_(dy);       // fcsel gt
            cx = 0.0f;
            cy = horizontal ? 1.0f : 0.0f;
            cz = horizontal ? 0.0f : 1.0f;
        }
        // B9..B12 / B23 / B24: the camera
        math::LookAtInput cam;
        const float atx = fadd(dx, ex), aty = fadd(dy, ey), atz = fadd(dz, ez);
        cam.eye[0] = ex;
        cam.eye[1] = ey;
        cam.eye[2] = ez;
        cam.at[0] = atx;
        cam.at[1] = aty;
        cam.at[2] = atz;
        const float len = fsqrt(fmadd(cz, cz, fmadd(cx, cx, fmul(cy, cy))));
        if (len <= bits(kUnitEpsilonBits)) {                            // B23
            cam.up[0] = cam.up[1] = cam.up[2] = 0.0f;
        } else if (len == INFINITY) {                                   // B24
            const float k = bits(kRescaleBits);
            const float sy = fmul(cy, k), sx = fmul(cx, k), sz = fmul(cz, k);
            const float inv = fdiv(1.0f, fsqrt(fmadd(sz, sz, fmadd(sx, sx, fmul(sy, sy)))));
            cam.up[0] = fmul(sx, inv);
            cam.up[1] = fmul(sy, inv);
            cam.up[2] = fmul(sz, inv);
        } else {                                                        // B11
            const float inv = fdiv(1.0f, len);
            cam.up[0] = fmul(cx, inv);
            cam.up[1] = fmul(cy, inv);
            cam.up[2] = fmul(cz, inv);
        }
        float view[12];
        std::memcpy(view, kIdentity34, sizeof view);                    // libc_memcpy (sp+8, [g_84c9dee0], 0x30)
        math::look_at_camera_update(cam, view);                         // f_807339c0 (sp, sp+8)
        std::memcpy(light_view, view, sizeof view);                     // B13 / B14
    } else if (light_view != nullptr) {                                 // B18 / B19
        std::memcpy(light_view, state.view, sizeof state.view);
    }
    if (light_proj != nullptr) std::memcpy(light_proj, state.proj, sizeof state.proj);   // B15 / B16
}

}  // namespace hr::port::shadow
