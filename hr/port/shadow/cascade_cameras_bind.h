// UNVERIFIED. The cascade cameras' bind: view_slots_shadow_bind 0x803594d0's first part (0x803594d0..0x803596e0: the
// gate, f_80732900 and the cascade loop; the rest of the function, from 0x803596e4 (the projection items and the static
// shadow bounds), is not ported) and f_80359c80 (direct_projection_set; 68 instructions, 0x80359c80..0x80359d8c,
// whole; 8 callers). Test: hr/port/tests/cascade_cameras_bind/.
//
// view_slots_shadow_bind (x0 the shadow module A, x1 the view's pipeline: its index b[+8], its view array +0x10 /
// +0x18). Nothing unless [A+8]+0xa40 == 1, +0x4e0 == 1, +0x19f8 bit 0 clear and A+0x360 bit (view & 31) (as
// sun_shadow_view_update). F = [A+0x280] + 0x15d0 · (view < A+0x278 ? view : 0); f_80732900 (F)
// (shadow/cascade_record_fit.h); then for each cascade k < F+0x250 (read after it; signed, from 1):
//  - the camera C = [A+0x290] + 0x68 · i, i = (k < A+0x28c and A+0x288 > view (unsigned)) ? view + (int32)
//    (A+0x288 · k) : 0; C+0x38 = the record's planes_view (R+0x238, R = [F+0x390] + 0x628 · (k < F+0x388 ? k : 0));
//    C's vfunc +0x20 (C, C+8) (a hook: the camera's matrix from +0x38);
//  - the projection P = [A+0x2a0] + 0xf8 · j (j the same with A+0x298 / A+0x29c); when none of R's planes_proj
//    (R+0x268, 16 floats) is NaN (fcmp / fccmp vc chain), f_80359c80 (P, R+0x268, 0); else P is left as it was;
//  - view_camera_set (pipeline views, k + 5, C+8, P, C+8, [g_84ca23c0]) (view/camera_volume.h).
//
// f_80359c80 (x0 P, x1 a 4x4, w2 the rotation): P+0x98..+0xd7 = the matrix; then by w2 (signed): 1: row 0 = -row 1,
// row 1 = row 0; 2: row 0 = row 1, row 1 = -row 0; 3: both rows negated; 4: row 0 negated; 5: row 1 negated (fneg:
// the sign bit only); else nothing more. P+8 = 1, P+0xf0 = 1.
//
// Game state read (hr takes it from captures): the config bytes above, A+0x278 / 0x280 / 0x288..0x2a0 / 0x360, the
// view index, F+0x250 / 0x388 / 0x390 and the records (after f_80732900), the camera and projection slots
// (their vtables and the objects view_camera_set reads), [g_84ca23c0].
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/shadow/depth_shadow_types.h"
#include "port/shadow/sun_shadow_view_update.h"
#include "port/view/camera_volume.h"

namespace hr::port::shadow {

/// A cascade camera slot ([A+0x290] + 0x68 · i; exact layout)
struct ShadowCascadeCamera {
    uint64_t vtable = 0;                  // +0x00: its vfunc +0x20 updates `view` from `source`
    view::Mtx34 view;                     // +0x08: view_camera_set's x2 / x4
    float source[12] = {};                // +0x38: the record's planes_view (copied by q words)
};
static_assert(offsetof(ShadowCascadeCamera, view) == 8 && offsetof(ShadowCascadeCamera, source) == 0x38 &&
              sizeof(ShadowCascadeCamera) == 0x68);

/// A cascade projection slot ([A+0x2a0] + 0xf8 · j; exact layout over the fields f_80359c80 writes)
struct ShadowCascadeProjection {
    uint64_t vtable = 0;                  // +0x00
    uint8_t dirty = 0;                    // +0x08: = 1
    uint8_t unk_09 = 0;                   // +0x09
    uint8_t depth_swap = 0;               // +0x0a (ldrb): != 0: f_80353bc0's near and far NDC depths swapped
    int8_t depth_mode = 0;                // +0x0b (ldrsb): f_80353bc0's depth mode; 2: the global one ([[g_84ca5858]])
    uint8_t unk_0c[0x98 - 0xc] = {};
    float matrix[16] = {};                // +0x98: the direct matrix (row-major)
    // (f_80353bc0's, direct_projection_update.h: from the matrix's inverse at the NDC corners)
    float near_z = 0;                     // +0xd8: -(corner 0's z)
    float far_z = 0;                      // +0xdc: -(corner 4's z)
    float fovy = 0;                       // +0xe0: 2 atan2f(height / 2, near) when matrix[3][2] < -0.5, else 0
    float aspect = 0;                     // +0xe4: width / height
    float offset[2] = {};                 // +0xe8: the centre over the width / height
    uint8_t dirty_f0 = 0;                 // +0xf0: = 1 (f_80353bc0 runs on it, then 0)
    uint8_t unk_f1[7] = {};
};
static_assert(offsetof(ShadowCascadeProjection, matrix) == 0x98 && offsetof(ShadowCascadeProjection, dirty_f0) == 0xf0 &&
              sizeof(ShadowCascadeProjection) == 0xf8);

// ---- hooks ----------------------------------------------------------------------------------------------------

/// The camera's vfunc +0x20 (x0 C, x1 C+8)
void cascade_camera_update(ShadowCascadeCamera* camera, view::Mtx34* view);

// ---- the ports ------------------------------------------------------------------------------------------------

/// f_80359c80 (x0 P, x1 the matrix, w2 the rotation)
void direct_projection_set(ShadowCascadeProjection& p, const float m[16], int32_t rotation);
/// view_slots_shadow_bind 0x803594d0..0x803596e0 (x0 A, x1's index `view` and view array +0x10); `unk_470_source`
/// is [g_84ca23c0]
void sun_shadow_cascade_cameras_bind(SunShadowModuleView& a, uint8_t view, view::CameraViewArray& views,
                                     const uint64_t* unk_470_source);

}  // namespace hr::port::shadow
