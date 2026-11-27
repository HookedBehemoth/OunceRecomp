// UNVERIFIED. view_slots_shadow_bind 0x803594d0..0x803596e0 and f_80359c80; see the header.
#include "port/shadow/cascade_cameras_bind.h"

#include <cstring>

#include "port/math/a64_fused.h"
#include "port/shadow/cascade_record_fit.h"

namespace hr::port::shadow {

void direct_projection_set(ShadowCascadeProjection& p, const float m[16], int32_t rotation) {
    using a64::fneg;
    std::memcpy(p.matrix, m, 64);                                       // stur q6 / q3 / q0 / q0, [x0, #0x98..]
    float* r0 = p.matrix;
    float* r1 = p.matrix + 4;
    const float a[4] = {m[0], m[1], m[2], m[3]}, b[4] = {m[4], m[5], m[6], m[7]};
    switch (rotation) {                                                 // signed compares
    case 1:                                                             // B8
        for (int i = 0; i < 4; i++) r0[i] = fneg(b[i]), r1[i] = a[i];
        break;
    case 2:                                                             // B3
        for (int i = 0; i < 4; i++) r0[i] = b[i], r1[i] = fneg(a[i]);
        break;
    case 3:                                                             // B9, B10
        for (int i = 0; i < 4; i++) r0[i] = fneg(a[i]), r1[i] = fneg(b[i]);
        break;
    case 4:                                                             // B11
        for (int i = 0; i < 4; i++) r0[i] = fneg(a[i]);
        break;
    case 5:                                                             // B10
        for (int i = 0; i < 4; i++) r1[i] = fneg(b[i]);
        break;
    default:
        break;
    }
    p.dirty = 1;                                                        // B7
    p.dirty_f0 = 1;
}

void sun_shadow_cascade_cameras_bind(SunShadowModuleView& a, uint8_t view, view::CameraViewArray& views,
                                     const uint64_t* unk_470_source) {
    const DepthShadowConfig& cfg = *a.config;
    if (cfg.create_depth_shadow != 1 || cfg.unk_4e0 != 1 || (cfg.unk_19f8 & 1)) return;   // B0..B2
    if (!((a.view_enable >> (view & 31)) & 1)) return;                  // B3: lsr; tbz
    SunShadowView& f = a.shadows[a.shadow_count > view ? view : 0];     // B4: csel hi
    cascade_records_fit(f);                                             // bl f_80732900
    const int32_t n = f.cascade_count;                                  // ldr w26, [x22, #0x250]
    if (n < 1) return;
    for (uint64_t k = 0; k != static_cast<uint32_t>(n); k++) {          // B6
        const int64_t ci = (k < a.camera_count && static_cast<uint32_t>(a.camera_stride) > view)
                               ? view + static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(a.camera_stride) * static_cast<uint32_t>(k)))
                               : 0;                                     // cmp; ccmp lo; mul w; add sxtw; csel hi
        ShadowCascadeCamera* c = reinterpret_cast<ShadowCascadeCamera*>(
            reinterpret_cast<uintptr_t>(a.cameras) + static_cast<uintptr_t>(ci * 0x68));
        CascadeFitRecord* r = &f.records[k < f.record_count ? k : 0];
        std::memcpy(c->source, r->planes_view, 48);                     // ldr q / stur q, C+0x38..+0x67
        cascade_camera_update(c, &c->view);                             // blr [[C] + 0x20]
        const int64_t pi = (k < a.projection_count && static_cast<uint32_t>(a.projection_stride) > view)
                               ? view + static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(a.projection_stride) * static_cast<uint32_t>(k)))
                               : 0;
        ShadowCascadeProjection* p = reinterpret_cast<ShadowCascadeProjection*>(
            reinterpret_cast<uintptr_t>(a.projections) + static_cast<uintptr_t>(pi * 0xf8));
        r = &f.records[k < f.record_count ? k : 0];                     // re-read F+0x388 / +0x390
        bool nan = false;
        for (float x : r->planes_proj) nan = nan || a64::is_nan(x);      // fcmp / fccmp vc; b.vs
        if (!nan) direct_projection_set(*p, r->planes_proj, 0);         // B8
        view::view_camera_set(views, static_cast<uint32_t>(k) + 5, &c->view, p, &c->view, unk_470_source);   // B9
    }
}

}  // namespace hr::port::shadow
