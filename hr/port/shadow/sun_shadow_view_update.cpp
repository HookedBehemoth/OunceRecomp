// UNVERIFIED. sun_shadow_view_update 0x80731040, f_80730cc0, f_83566020 / f_83566660; see the header.
#include "port/shadow/sun_shadow_view_update.h"

#include <bit>
#include <cstring>

#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"
#include "port/math/vec3_normalize.h"
#include "port/shadow/cascade_light_basis.h"
#include "port/shadow/sun_shadow_cascade_ranges.h"
#include "port/shadow/sun_shadow_record_refit.h"

namespace hr::port::shadow {

using namespace hr::port::a64;

namespace {

constexpr float kUnitEpsilon = std::bit_cast<float>(0x29cccccdu);   // g_83e604ac (9.09e-14)
constexpr float kRescale = std::bit_cast<float>(0x1f13cd3bu);       // g_83e60ccc (3.13e-20)
constexpr float kRescaleNeg = std::bit_cast<float>(0x9f13cd3bu);    // g_83e60efc (-3.13e-20)
constexpr float kLenRescale = std::bit_cast<float>(0x5fddb3d6u);    // g_83e610e0 (3.2e19)
constexpr float kParallel = std::bit_cast<float>(0x3f7ffffeu);      // g_83e60678 (0.9999999)
constexpr float kUpEpsilon = std::bit_cast<float>(0x34000000u);     // movi v16.2s, #0x34, lsl #24 (2^-23)
constexpr float kInf = std::bit_cast<float>(0x7f800000u);
constexpr float kNegZero = std::bit_cast<float>(0x80000000u);
/// [g_84c9ddc0] = 0x83f04f90: three zero floats in the image's rodata (the LookAt's eye)
constexpr float kOrigin[3] = {0.0f, 0.0f, 0.0f};

float sq3(float a, float b, float c) { return fsqrt(fmadd(c, c, fmadd(b, b, fmul(a, a)))); }   // a² first

}  // namespace

void sun_light_fit_set(CascadeFitState& state, const float dir[3]) {
    const float x = dir[0], y = dir[1], z = dir[2];                     // s7, s6, s3
    float nx = 0.0f, ny = 0.0f, nz = 0.0f;                              // s0, s1, s2 (movi)
    const float len = sq3(y, x, z);                                     // fmul s6², fmadd s7², fmadd s3²
    if (!(len <= kUnitEpsilon)) {                                       // b.ls B3
        if (len == kInf) {                                              // B10
            const float y2 = fmul(y, kRescale), x2 = fmul(x, kRescale), z2 = fmul(z, kRescale);
            const float inv = fdiv(1.0f, sq3(y2, x2, z2));
            nx = fmul(x2, inv), ny = fmul(y2, inv), nz = fmul(z2, inv);
        } else {                                                        // B2
            const float inv = fdiv(1.0f, len);
            nx = fmul(x, inv), ny = fmul(y, inv), nz = fmul(z, inv);
        }
    }
    // B3: c = n x (0, 0, -1) as computed (s5 = +0, s7 = -0)
    const float s3 = fmul(nz, kNegZero);
    const float cy = fadd(nz, fmul(nx, kNegZero));                      // fmul s7, s0, s7; fadd s16, s2, s7
    const float cx = fmadd(ny, 0.0f, s3);                               // fmadd s6, s1, s5, s3
    const float cz = fnmsub(nx, 0.0f, ny);                              // fnmsub s7, s0, s5, s1
    float up[3];
    bool fallback = true;
    float clen = sq3(cy, cx, cz);                                       // fmul s16², fmadd s6², fmadd s7²
    if (!(clen <= kUnitEpsilon)) {                                      // b.ls B9
        float ux, uy, uz;
        if (clen == kInf) {                                             // B11
            const float x2 = fmul(cx, kRescale), y2 = fmul(cy, kRescale), z2 = fmul(cz, kRescale);
            const float l2 = sq3(y2, x2, z2);
            const float inv = fdiv(1.0f, l2);
            ux = fmul(x2, inv), uy = fmul(y2, inv), uz = fmul(z2, inv);
            clen = fmul(l2, kLenRescale);
        } else {                                                        // B5
            const float inv = fdiv(1.0f, clen);
            ux = fmul(cx, inv), uy = fmul(cy, inv), uz = fmul(cz, inv);
        }
        up[0] = ux, up[1] = uy, up[2] = uz;                             // B6: stp s4, s6; str s7
        if (!(clen < kUpEpsilon)) {                                     // b.mi B9
            const float dot = fmadd(uz, nz, fmadd(ux, nx, fmul(ny, uy)));   // B7
            if (!(fabs_(dot) > kParallel)) fallback = false;            // b.gt B9
        }
    }
    if (fallback) {                                                     // B9
        up[0] = fadd(ny, s3);                                           // fadd s3, s1, s3
        up[1] = fnmsub(nz, 0.0f, nx);                                   // fnmsub s2, s2, s4, s0
        up[2] = fmadd(nx, 0.0f, fmul(ny, kNegZero));                    // fmul s1, s1, s5; fmadd s0, s0, s4, s1
    }
    light_view_look_at(state.view, kOrigin, dir, up);                   // B8: bl sun_shadow_light_look_at
    static constexpr float kProj[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1};
    std::memcpy(state.proj, kProj, sizeof kProj);
    state.fit_type = 1;                                                 // strb w8, [x19, #0x70]
}

void sun_shadow_bodies_clip(SunShadowView& f, const float plane[4]) {
    const int32_t n = f.cascade_count;                                  // ldr w21, [x0, #0x250]
    if (n < 1) return;                                                  // b.lt B3
    for (uint64_t k = 0; k != (uint64_t)(int64_t)n; k++) {
        const uint64_t r = k < (uint64_t)f.record_count ? k : 0;        // csel lo
        CascadeFitRecord& rec = f.records[r];
        const float neg[4] = {fneg(plane[0]), fneg(plane[1]), fneg(plane[2]), fneg(plane[3])};   // f_83566660
        shadow_body_clip(&rec.body, neg);                               // f_835671e0 (R+0x80, sp)
    }
}

void sun_shadow_view_update(SunShadowModuleView& a, const SunShadowViewElement& v,
                            const FocusMatrixObject* default_camera, const void* default_projection) {
    const DepthShadowConfig* cfg = a.config;
    if (cfg->create_depth_shadow != 1) return;                          // B0
    if (cfg->unk_4e0 != 1) return;                                      // B1
    if (cfg->unk_19f8 & 1) return;                                      // B2
    if (!((a.view_enable >> (v.index & 31)) & 1)) return;               // B3: lsr w8, w9, w8
    // B4..B9, B62..B66: the camera and the projection object
    const FocusOwner* o = v.holder;
    const float* view;
    bool alt;                                                           // w11 != 0 && w10 != 0
    if (a.flags & ViewUpdateFlag::kMainCamera) {                        // B62
        view = (o->transform ? o->transform : default_camera)->matrix[0];
        alt = (o->flags & 0x21) != 0 && (o->flags & 2) != 0;
    } else {
        alt = (o->flags & 0x21) != 0 && (o->flags & 2) != 0;            // B5
        if (alt && o->attachment) view = reinterpret_cast<const float*>(o->attachment + 0x10);   // B64
        else view = (o->transform ? o->transform : default_camera)->matrix[0];                   // B6
    }
    const void* projection_object;
    if (alt && o->attachment) {                                         // B65 / B66
        std::memcpy(&projection_object, o->attachment + 0x160, sizeof projection_object);
    } else {
        projection_object = o->projection ? o->projection : default_projection;   // B8
    }
    const float* proj = view_update_projection(projection_object);      // bl sead_persp_proj_inline_a
    const uint32_t idx = v.index;
    SunShadowView& f = a.shadows[a.shadow_count > idx ? idx : 0];       // csel hi; umaddl 0x15d0
    auto clamped = [&f]() {
        int32_t c = f.cascade_count > 1 ? f.cascade_count : 1;          // csinc gt
        return c < (int32_t)f.record_count ? c : (int32_t)f.record_count;   // csel lt
    };
    view_update_target_sync(f.target, clamped());                       // bl f_807319e0
    const uint32_t bit = 1u << (v.index & 31);                          // lsl w8, w10, w8
    uint32_t mask = a.config->unk_1b98 == 1 ? a.view_mask | bit : a.view_mask & ~bit;   // B10 / B67
    a.view_mask = mask;                                                 // B11: str w8, [x20, #0x364]
    // B11..B13, B74..B81: the override
    if ((a.override_on & 1) && a.override_a && a.override_b) {
        const int32_t vi = v.index;                                     // ldrb w24
        const int32_t s = a.override_shadow, w = a.override_view;       // ldrsb w9 / w25
        bool take = false;
        if (vi == s) {                                                  // B75
            f.unk_4a8 = 1;
            if (!(v.holder->unk_8e9 & 8)) view_update_target_alloc(f.target, nullptr, clamped(), f.unk_270);   // B76
            if (vi == w) a.view_mask &= ~(1u << (v.index & 31));        // B78 / B80 (re-read)
            take = true;                                                // B81
        } else if (vi == w) {                                           // B79 -> B80
            a.view_mask = mask & ~(1u << (vi & 31));
            take = true;
        }
        if (take) view = a.override_camera, proj = a.override_projection;
    }
    // B14..B21: the light direction
    float d[3] = {kNegZero, -1.0f, kNegZero};                           // stur x8 (0xbf80000080000000), w8 0x80000000
    if (a.light_source) {
        ShadowLight* light = view_update_light(a.light_source);         // B15..B16: blr [[x0]+0x58]
        LightViewArgs args;
        std::memcpy(args.view, view, sizeof args.view);                 // ldp q0, q1 / ldr q0 [x22]
        const float* m = view;
        const float m0 = m[0], m1 = m[1], m2 = m[2], m4 = m[4], m5 = m[5], m6 = m[6], m8 = m[8], m9 = m[9],
                    m10 = m[10];
        const float cof00 = fmadd(m5, m10, fnmul(m6, m9));              // s18
        const float cof01 = fmadd(m6, m8, fnmul(m10, m4));              // s16
        const float cof02 = fmadd(m4, m9, fnmul(m5, m8));               // s16 (second)
        const float det = fmadd(m2, cof02, fmadd(m0, cof00, fmul(m1, cof01)));   // s19
        if (!(det == 0.0f)) {                                           // b.eq B18
            const float inv = fdiv(1.0f, det);
            const float t20 = fmadd(m4, m10, fmul(m8, fneg(m6)));
            const float t21 = fmadd(m1, m10, fnmul(m2, m9));
            const float t22 = fmadd(m1, m6, fnmul(m2, m5));
            const float t0 = fmadd(m0, m9, fnmul(m1, m8));
            const float t2 = fmadd(m0, m6, fnmul(m2, m4));
            const float t1 = fmadd(m0, m5, fnmul(m1, m4));
            const float t3 = fmadd(m0, m10, fnmul(m2, m8));
            const float m3 = m[3], m7 = m[7], m11 = m[11];
            const float r21 = fnmul(t21, inv);
            const float r3 = fmul(t3, inv);
            const float r0 = fnmul(t0, inv);
            const float r18 = fmul(cof00, inv);
            const float r20 = fnmul(t20, inv);
            const float r16 = fmul(cof02, inv);                         // s16 is cof02 by now
            const float r22 = fmul(t22, inv);
            const float r2 = fnmul(t2, inv);
            const float r1 = fmul(t1, inv);
            const float e0 = fmsub(r22, m11, fmsub(r18, m3, fnmul(m7, r21)));
            const float e1 = fmsub(r2, m11, fmsub(r20, m3, fnmul(m7, r3)));
            const float e2 = fmsub(r1, m11, fmsub(r16, m3, fnmul(m7, r0)));
            const float out[12] = {r18, r21, r22, e0, r20, r3, r2, e1, r16, r0, r1, e2};
            std::memcpy(args.inverse, out, sizeof out);
        }
        std::memcpy(args.projection, proj, sizeof args.projection);     // B18: ldr q0 [x23] ..
        view_update_light_view(light, &args, v.index);                  // blr [[x24]+0x88]
        const uint32_t li = light->direction_count > v.index ? v.index : 0;   // csel hi
        const float* src = light->directions[li];
        const float x = src[0], y = src[1], z = src[2];
        const float len = sq3(y, x, z);                                 // fmul s1², fmadd s2², fmadd s0²
        if (len <= kUnitEpsilon) {                                      // B49
            d[0] = d[1] = d[2] = 0.0f;
        } else {
            float x2 = x, y2 = y, z2 = z, l = len;
            if (len == kInf) {                                          // B56
                y2 = fmul(y, kRescale), x2 = fmul(x, kRescale), z2 = fmul(z, kRescale);
                l = sq3(y2, x2, z2);
            }
            const float inv = fdiv(1.0f, l);                            // B20
            d[0] = fmul(x2, inv), d[1] = fmul(y2, inv), d[2] = fmul(z2, inv);
        }
        f.unk_1528 = 1;                                                 // B21
        sun_light_fit_set(*static_cast<CascadeFitState*>(f.fit_state), d);   // f_80730cc0 (F+0x152c, &d)
    }
    // B22, B44..B47, B50..B55: the splits
    cfg = a.config;
    if (!(a.flags & ViewUpdateFlag::kKeepSplits)) {
        int32_t n = f.cascade_count;                                    // B44
        if (n >= 1) {
            f.cascade_near[0] = cfg->cascade_near[0];
            if (n != 1) {
                f.cascade_near[1] = cfg->cascade_near[1];
                if (n != 2) {
                    f.cascade_near[2] = cfg->cascade_near[2];
                    if (n != 3) {
                        f.cascade_near[3] = cfg->cascade_near[3];
                        if (n != 4) {
                            const float v0 = cfg->cascade_near[0];      // B53: +0x1db8 for every further split
                            for (uint64_t k = 4; k != (uint64_t)(uint32_t)n; k++) f.cascade_near[k] = v0;
                        }
                    }
                }
            }
            n = f.cascade_count;                                        // B46: ldr w9 again
        }
        *reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(f.cascade_near) + (uintptr_t)((int64_t)n * 4)) =
            cfg->cascade_far;                                           // B47: str s0, [x10, w9, sxtw #2]
    }
    // B23..B27: the view axis against the light
    const float vx = view[8], vy = view[9], vz = view[10];              // s2, s1, s0
    float ax, ay, az;
    const float vlen = sq3(vy, vx, vz);                                 // fmul s1², fmadd s2², fmadd s0²
    if (vlen <= kUnitEpsilon) {                                         // B48
        ax = ay = az = 0.0f;
    } else if (vlen == kInf) {                                          // B57
        const float y2 = fmul(vy, kRescaleNeg), x2 = fmul(vx, kRescaleNeg), z2 = fmul(vz, kRescaleNeg);
        const float inv = fdiv(1.0f, sq3(y2, x2, z2));
        ax = fmul(x2, inv), ay = fmul(y2, inv), az = fmul(z2, inv);
    } else {                                                            // B25 / B26
        const float inv = fdiv(1.0f, vlen);
        ax = fmul(inv, fneg(vx)), ay = fmul(inv, fneg(vy)), az = fmul(inv, fneg(vz));
    }
    const float s0 = fmadd(ax, d[0], fmul(ay, d[1]));                   // B27
    const float dot = fmadd(az, d[2], s0);                              // fmadd s3, s1, s2, s0
    const float ndot = fnmadd(az, d[2], s0);                            // fnmadd s0, s1, s2, s0
    const float t = (dot < 0.0f || is_nan(dot)) ? ndot : dot;         // fcsel s0, s0, s3, lt (taken unordered)
    const float near_scale = cfg->lispsm_near_scale, far_scale = cfg->lispsm_far_scale;
    const bool raw = (a.flags & ViewUpdateFlag::kRawOffsets) != 0;      // tst w8, #0x40
    f.lispsm_near_offset = raw ? near_scale : fmul(near_scale, fsub(1.0f, t));
    f.lispsm_far_offset = raw ? far_scale : fmul(far_scale, t);
    sun_shadow_cascade_ranges(f, view, proj);                           // 0x80731464
    // B27..B31, B70..B73: the config's clip planes (the mask re-read after each)
    for (int k = 0; k < 4; k++) {
        cfg = a.config;
        if (!((cfg->clip_plane_mask >> k) & 1)) continue;
        const DepthShadowConfig::ClipPlane& cp = cfg->clip_planes[k];
        float plane[4] = {cp.normal[0], cp.normal[1], cp.normal[2], 0.0f};
        const float w = cp.d;                                           // ldr s8 (before the call)
        math::math_vec3_normalize(plane);
        plane[3] = w;
        sun_shadow_bodies_clip(f, plane);
    }
    // B31..B35, B58..B61: the module's clip plane entries
    const int32_t np = a.clip_plane_count;
    if (np > 0) {
        for (uint64_t k = 0; k != (uint64_t)(uint32_t)np; k++) {
            const uint32_t count = (uint32_t)a.clip_plane_count;        // ldr w8 (re-read)
            const ShadowClipPlaneEntry* e = a.clip_planes;
            const ShadowClipPlaneEntry* p = k >= count ? e : e + k;     // b.hs B58
            if (p->enabled & 1) sun_shadow_bodies_clip(f, p->plane);
        }
    }
    // B36..B38: the refits
    const int32_t n = f.cascade_count;
    if (n >= 1) {
        for (uint64_t k = 0; k != (uint64_t)(int64_t)n; k++)
            sun_shadow_record_refit(f.records[k < (uint64_t)f.record_count ? k : 0]);
    }
    // B39..B42: the light direction's receiver
    if (a.config->unk_600 != 1) return;
    LightDirReceiver* p = a.light_dir_receiver;
    if (!p) return;
    if (!(p->flags & 1)) return;
    LightDirRecord& r = p->records[p->record_count > v.index ? v.index : 0];
    std::memcpy(r.direction, d, sizeof d);                              // str s0 +0xfcc; str x10 +0xfc4
    r.unk_fd0 = 0.0f;
}

}  // namespace hr::port::shadow
