// f_80733620 (231 instructions, whole), f_8356a8f0 (76, whole) with f_8356aa20 (43), f_8356aad0 (33) and
// f_80730ec0 (95, whole); verified by line on 2026-11-27 (see the header)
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

/// The eye of a 3x4 view, -(R^T t): per axis fnmul (row 1), fmsub (row 0), fmsub / fmadd of -row 2 (the same bits)
void view_eye(const float m[12], float e[3]) {
    for (int i = 0; i < 3; i++) e[i] = fmadd(fneg(m[8 + i]), m[11], fmsub(m[i], m[3], fnmul(m[7], m[4 + i])));
}

/// f_8356aad0 (and f_80733620's B8 / B22): u, unless |d x u| < 2^-23 (the squares y, x, z); then (0, 1, 0)
/// ([g_84c9e518]) when sqrt(d.x^2 + d.z^2) > |d.y|, else (0, 0, 1) ([g_84c9e680])
void up_choose(const float d[3], const float u[3], float out[3]) {
    const float kx = fmadd(d[1], u[2], fnmul(u[1], d[2]));
    const float ky = fmadd(d[2], u[0], fnmul(u[2], d[0]));
    const float kz = fmadd(d[0], u[1], fnmul(u[0], d[1]));
    if (fsqrt(fmadd(kz, kz, fmadd(kx, kx, fmul(ky, ky)))) < bits(kParallelBits)) {   // b.mi
        const bool horizontal = fsqrt(fmadd(d[0], d[0], fmul(d[2], d[2]))) > fabs_(d[1]);   // csel / fcsel gt
        out[0] = 0.0f;
        out[1] = horizontal ? 1.0f : 0.0f;
        out[2] = horizontal ? 0.0f : 1.0f;
        return;
    }
    out[0] = u[0], out[1] = u[1], out[2] = u[2];
}

/// The LookAt camera of f_80730ec0 (B0..B5) / f_80733620 (B9..B14, B23, B24): up = unit(up) (the squares y, x, z;
/// the component first in the products; 0 at or under 9.09e-14; +3.13e-20 rescale), the matrix from the identity
/// through f_807339c0
void look_at_view(const float eye[3], const float at[3], const float up[3], float out[12]) {
    math::LookAtInput cam;
    for (int i = 0; i < 3; i++) cam.eye[i] = eye[i], cam.at[i] = at[i];   // fcvt d, s
    const float ux = up[0], uy = up[1], uz = up[2];
    const float len = fsqrt(fmadd(uz, uz, fmadd(ux, ux, fmul(uy, uy))));
    if (len <= bits(kUnitEpsilonBits)) {                                // b.ls
        cam.up[0] = cam.up[1] = cam.up[2] = 0.0f;
    } else if (len == INFINITY) {
        const float k = bits(kRescaleBits);
        const float sy = fmul(uy, k), sx = fmul(ux, k), sz = fmul(uz, k);
        const float inv = fdiv(1.0f, fsqrt(fmadd(sz, sz, fmadd(sx, sx, fmul(sy, sy)))));
        cam.up[0] = fmul(sx, inv);
        cam.up[1] = fmul(sy, inv);
        cam.up[2] = fmul(sz, inv);
    } else {
        const float inv = fdiv(1.0f, len);
        cam.up[0] = fmul(ux, inv);
        cam.up[1] = fmul(uy, inv);
        cam.up[2] = fmul(uz, inv);
    }
    float view[12];
    std::memcpy(view, kIdentity34, sizeof view);                        // libc_memcpy (sp+8, [g_84c9dee0], 0x30)
    math::look_at_camera_update(cam, view);                             // f_807339c0 (sp, sp+8)
    std::memcpy(out, view, sizeof view);
}

/// Both bases' tail (f_80733620 B15 / B16, f_8356a8f0 B3 / B4): x2 = the state's projection, when non-null
void copy_tail(const CascadeFitState& state, float light_proj[16]) {
    if (light_proj != nullptr) std::memcpy(light_proj, state.proj, sizeof state.proj);
}

}  // namespace

void light_view_look_at(float out[12], const float eye[3], const float dir[3], const float up[3]) {
    const float at[3] = {fadd(eye[0], dir[0]), fadd(eye[1], dir[1]), fadd(eye[2], dir[2])};   // fadd s0, s0, s3
    look_at_view(eye, at, up, out);
}

void cascade_light_basis(const CascadeFitState& state, float light_view[12], float light_proj[16],
                         const float camera_view[12]) {
    if (light_view != nullptr && (state.fit_type & 1) != 0) {          // B0 / B1
        const float* m = state.view;
        float c[3], d[3], eye[3], up[3];
        neg_unit(camera_view[8], camera_view[9], camera_view[10], c[0], c[1], c[2]);   // B2..B4 / B20
        neg_unit(m[8], m[9], m[10], d[0], d[1], d[2]);                                 // B5..B7 / B21
        view_eye(m, eye);                                                               // B8
        up_choose(d, c, up);                                                            // B8 / B22
        const float at[3] = {fadd(d[0], eye[0]), fadd(d[1], eye[1]), fadd(d[2], eye[2])};   // fadd s1, s1, s15
        look_at_view(eye, at, up, light_view);                                          // B9..B14
    } else if (light_view != nullptr) {                                 // B18 / B19
        std::memcpy(light_view, state.view, sizeof state.view);
    }
    copy_tail(state, light_proj);
}

void cascade_light_basis_type2(const CascadeFitState& state, float light_view[12], float light_proj[16],
                               uint64_t g_84c9e680) {
    if (light_view != nullptr && (state.fit_type & 1) != 0) {          // B0 / B1
        const float* m = state.view;                                    // libc_memcpy (sp+0x10, state, 0x30)
        float d[3], eye[3], up[3];
        neg_unit(m[8], m[9], m[10], d[0], d[1], d[2]);                  // f_8356aa20 (sp+0x44, sp+0x10)
        view_eye(m, eye);                                               // 0x8356a940..0x8356a99c
        const float* u = reinterpret_cast<const float*>(g_84c9e680);    // x3: the vector (0, 0, 1) in the image
        up_choose(d, u, up);                                            // f_8356aad0 (sp+0x10, sp+0x44, x3)
        light_view_look_at(light_view, eye, d, up);                     // f_80730ec0 (x1, eye, d, up)
    } else if (light_view != nullptr) {                                 // B6 / B7
        std::memcpy(light_view, state.view, sizeof state.view);
    }
    copy_tail(state, light_proj);                                       // B3 / B4
}

}  // namespace hr::port::shadow
