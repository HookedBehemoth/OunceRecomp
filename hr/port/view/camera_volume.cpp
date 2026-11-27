// Verified against 0x8035a240 .. 0x8035a404, 0x8035a410 .. 0x8035a70c by line on 2026-11-27: 0 deviations fixed
// view_main_records_set 0x8035a240 and view_camera_set 0x8035a410; the overview is in view/camera_volume.h. The B<n>
// names are the blocks `tools/re/re --game games/oot fn <address>` prints.
#include "port/view/camera_volume.h"

namespace hr::port::view {

namespace {

/// One world plane of F into volume plane k: the normal's three lanes and lane 3 = 0 (ldr s0 clears the upper lanes,
/// ld1 {v0.s}[1], [2] fill lanes 1, 2; str q0), then d (str s0). The volume plane's bytes +0x14..+0x1f are not written.
void volume_plane_store(cull::CullVolume& v, int64_t k, const FrustumWorldPlane& p) {
    v.planes[k].normal[0] = p.normal[0];
    v.planes[k].normal[1] = p.normal[1];
    v.planes[k].normal[2] = p.normal[2];
    v.planes[k].normal[3] = 0.0f;
}
void volume_plane_d_store(cull::CullVolume& v, int64_t k, const FrustumWorldPlane& p) { v.planes[k].d = p.d; }

}  // namespace

/// Phases: the camera matrix into the view (+0..+0x2f) and F through sead_persp_proj_inline_b; the view re-indexed
/// (the count and array re-read after the call); the inverse view matrix, F's when the view matrix equals F's (each
/// of the 12 floats compared, b.ne taken on NaN: a NaN anywhere computes the inverse), else mtx34_inverse; the flags
/// byte; then the cull volume from F: world planes 0, 1, (2 unless kSkipPlane2), (3 unless kSkipPlane3), 4, 5, the
/// test-box word 0 and the volume box = F's world box with lane 3 = 0.
void view_camera_set(CameraViewArray& pipe, uint32_t index, const Mtx34* view, const void* projection,
                     const Mtx34* frustum_camera, const uint64_t* unk_470_source) {
    // B0, B21, B1 (0x8035a428..0x8035a474): the view, its matrix, F
    const uint32_t i0 = index < pipe.view_count ? index : 0u;            // cmp w1, w10; b.hs -> w9 = 0
    CameraView& v0 = pipe.views[(int64_t)(int32_t)i0];                   // smaddl x23, w9, #0x480, x8
    v0.view = *view;                                                     // ldr / str q0, three rows
    sead_persp_proj_inline_b(v0.frustum, frustum_camera, projection);    // 0x8035a474
    v0.unk_470 = *unk_470_source;                                        // 0x8035a478
    const uint32_t i1 = index < pipe.view_count ? index : 0u;            // 0x8035a480..0x8035a48c: re-read, csel lo
    CameraView& v = pipe.views[(int64_t)(int32_t)i1];                    // x19 (smaddl)

    // B1..B13, B22 (0x8035a494..0x8035a578, 0x8035a6f0..0x8035a704): the inverse
    const float* a = &v.view.rows[0][0];
    const float* b = &v.frustum.view.rows[0][0];
    bool same = true;
    for (int k = 0; k < 12; k++) {                                       // fcmp; b.ne (taken on NaN)
        if (!(a[k] == b[k])) {
            same = false;
            break;
        }
    }
    uint8_t flags;
    if (same) {                                                          // B13
        v.inverse_view = v.frustum.inverse_view;                         // +0x138.. -> +0x30.. (q loads, stp / str)
        flags = (uint8_t)(v.flags | CameraViewFlag::kInverseFromFrustum);
    } else {                                                             // B22
        mtx34_inverse(v.inverse_view, v.view);                           // 0x8035a6f8
        flags = (uint8_t)(v.flags & ~CameraViewFlag::kInverseFromFrustum);   // and w8, w8, #0xfffffffd
    }
    // B14, B15, B23 (0x8035a57c..0x8035a584, 0x8035a708)
    if (v.frustum.flags >> FrustumFlag::kProjectionSignBit & 1) flags = (uint8_t)(flags | CameraViewFlag::kProjectionSign);
    else flags = (uint8_t)(flags & ~CameraViewFlag::kProjectionSign);

    // B16 (0x8035a588..0x8035a5d8): planes 0 and 1
    const FrustumWorldPlane* wp = v.frustum.world_planes;
    v.flags = flags;                                                     // strb w8, [x19, #0x46a]
    const uint16_t plane_flags = v.plane_flags;                          // ldrh w11, [x19, #0x468]
    uint32_t n = 2;                                                      // w10
    v.volume.plane_count = 2;                                            // str w10, [x19, #0x3d0]
    volume_plane_store(v.volume, 0, wp[0]);                              // +0x310
    volume_plane_d_store(v.volume, 0, wp[0]);                            // +0x320
    volume_plane_store(v.volume, 1, wp[1]);                              // +0x330
    volume_plane_d_store(v.volume, 1, wp[1]);                            // +0x340
    // B17 (0x8035a5dc..0x8035a600): plane 2
    if (!(plane_flags & CameraPlaneFlag::kSkipPlane2)) {
        n = 3;
        v.volume.plane_count = 3;
        volume_plane_store(v.volume, 2, wp[2]);                          // +0x350
        volume_plane_d_store(v.volume, 2, wp[2]);                        // +0x360
    }
    // B18, B19 (0x8035a604..0x8035a638): plane 3 at index n (ubfiz: n zero-extended)
    if (!(plane_flags & CameraPlaneFlag::kSkipPlane3)) {
        const uint64_t k = (uint64_t)n;
        n = n + 1;
        v.volume.plane_count = (int32_t)n;
        volume_plane_store(v.volume, (int64_t)k, wp[3]);
        volume_plane_d_store(v.volume, (int64_t)k, wp[3]);
    }
    // B20 (0x8035a63c..0x8035a6d8): planes 4 and 5, the test-box word, the box
    volume_plane_store(v.volume, (int64_t)(uint64_t)n, wp[4]);           // ubfiz x10, x10, #5, #0x20
    {
        const int64_t k = v.volume.plane_count;                          // ldrsw x10, [x19, #0x3d0]
        volume_plane_d_store(v.volume, k, wp[4]);
        v.volume.plane_count = (int32_t)(k + 1);                         // str w10
        volume_plane_store(v.volume, k + 1, wp[5]);                      // lsl x10, x10, #5 (k + 1)
    }
    v.volume.test_box = 0;                                               // str wzr, [x19, #0x3d4]
    {
        const int64_t k = v.volume.plane_count;                          // ldrsw x9, [x19, #0x3d0]
        volume_plane_d_store(v.volume, k, wp[5]);
        v.volume.plane_count = (int32_t)k + 1;                           // add w8, w9, #1
    }
    v.volume.min[0] = v.frustum.world_min[0];                            // ld1 lanes 0..2, lane 3 = 0 (ldr s0 / s1)
    v.volume.min[1] = v.frustum.world_min[1];
    v.volume.min[2] = v.frustum.world_min[2];
    v.volume.min[3] = 0.0f;
    v.volume.max[0] = v.frustum.world_max[0];
    v.volume.max[1] = v.frustum.world_max[1];
    v.volume.max[2] = v.frustum.world_max[2];
    v.volume.max[3] = 0.0f;                                              // stp q0, q1, [x19, #0x2f0]
}

namespace {

/// The use test of the other camera on the flags (cmp w9, #0; ccmp w8, #0, #4, ne; b.ne): both parts nonzero
bool alt_flags(uint32_t any, uint32_t enable) { return any != 0 && enable != 0; }

}  // namespace

/// Phases: F's camera holder x22, once: the main holder (or the default) unless the other camera is in use and arg bit
/// 0 is clear, then the other camera's; per view 0, 1, 2: the camera matrix and projection, the other camera's when its
/// flags test passes and it exists (the flags and pointers re-read after each call), else the main holder's and
/// projection (or the defaults), and view_camera_set; then the tail call with view 0's F (the view array re-read).
void view_main_records_set(CameraPipeline& pipe, uint32_t arg, const CameraDefaults& defaults) {
    // B0, B1, B2, B10, B17, B18 (0x8035a25c..0x8035a290, 0x8035a390..0x8035a3ac, 0x8035a3ec..0x8035a400)
    const MainCamera* cam = pipe.camera;                                 // x20
    const CameraMatrixHolder* const default_holder = defaults.view_holder;   // x21
    const CameraMatrixHolder* frustum_holder;                            // x22
    uint32_t any, enable;                                                // w9, w8
    if (arg >> MainRecordsArg::kFrustumFromMainBit & 1) {                // B10
        const CameraMatrixHolder* h = cam->view_holder;
        frustum_holder = h == nullptr ? default_holder : h;
        const uint16_t f = cam->flags;
        any = f & MainCameraFlag::kAltAny;
        enable = f & MainCameraFlag::kAltEnable;
    } else {                                                             // B1
        const uint16_t f = cam->flags;
        any = f & MainCameraFlag::kAltAny;
        enable = f & MainCameraFlag::kAltEnable;
        const AltCamera* alt = alt_flags(any, enable) ? cam->alt : nullptr;   // B17
        if (alt != nullptr) {                                            // B18
            frustum_holder = &alt->holder;
            enable = 1;
            any = 1;
        } else {                                                         // B2
            const CameraMatrixHolder* h = cam->view_holder;
            frustum_holder = h == nullptr ? default_holder : h;
        }
    }
    // B3 (0x8035a294..0x8035a2a8)
    const void* const default_projection = defaults.projection;          // x24
    const uint64_t* const unk_470_source = &pipe.unk_54c0;               // x19 + 0x54c0

    // B3..B9 with B11..B16: the three views
    for (uint32_t view = 0; view < 3; view++) {
        const Mtx34* matrix;                                             // x8 + 8
        const void* projection;                                          // x3
        const AltCamera* alt = alt_flags(any, enable) ? cam->alt : nullptr;   // B11 / B13 / B15
        if (alt != nullptr) {                                            // B12 / B14 / B16
            projection = alt->projection;
            matrix = &alt->holder.matrix;
        } else {                                                         // B4 / B6 / B8 (ldp x8, x9, [x20, #0x78])
            const CameraMatrixHolder* h = cam->view_holder;
            const void* p = cam->projection;
            matrix = &(h == nullptr ? default_holder : h)->matrix;
            projection = p == nullptr ? default_projection : p;
        }
        view_camera_set(pipe.views, view, matrix, projection, &frustum_holder->matrix, unk_470_source);   // B5 / B7 / B9
        if (view == 2) break;
        const uint16_t f = cam->flags;                                   // 0x8035a2d8 / 0x8035a320: re-read
        any = f & MainCameraFlag::kAltAny;
        enable = f & MainCameraFlag::kAltEnable;
    }
    // B9 (0x8035a368..0x8035a38c): the tail call
    pipeline_frustum_tail(pipe.unk_3160, &pipe.views.views[0].frustum);
}

}  // namespace hr::port::view
