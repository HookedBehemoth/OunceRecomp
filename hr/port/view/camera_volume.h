// Verified against 0x8035a240 .. 0x8035a404, 0x8035a410 .. 0x8035a70c by line on 2026-11-27: 0 deviations fixed
//   Checked and true: planes 2 / 3 left out on h[view+0x468] bit 0 / bit 1 (tbnz w11, #0 / #1); the other camera used
//   when (h[cam+0x8a] & 0x21) != 0 and (& 2) != 0 (cmp; ccmp #4, ne; b.ne) and [cam+0x1f0] != 0, re-read per view;
//   the 12 compares b.ne (NaN: computed inverse); index csel lo (unsigned) with smaddl (signed) stride 0x480.
//   Header text corrected: the function at 0x8035a710 (unlabelled, F's defaults then a tail call of
//   sead_persp_proj_inline_b) lies between view_camera_set and sead_persp_proj_inline_b; not ported.
//   (ported from the asm of 0x8035a240 .. 0x8035a404 and 0x8035a410 .. 0x8035a70c, `tools/re/re --game games/oot fn`)
//
// Translation unit: 0x8035a240..0x8035a8c0: view_main_records_set 0x8035a240 and view_camera_set 0x8035a410 (adjacent:
// no function between them; then an unlabelled function at 0x8035a710..0x8035a8a0 that writes F's default fields and
// tail-calls sead_persp_proj_inline_b 0x8035a8c0, the next function, which view_camera_set calls; neither ported here). The next ported neighbour, ubo_block_member_copy 0x80355380 (view/view_pool), lies 15 functions
// away, so this is its own file. Likely original unit (I): the engine's model-scene view (the 0x480-byte view records
// of a render pipeline: their camera, frustum and cull volume), the same class view/view_pool writes the c3 block of.
//
// view_camera_set fills one 0x480-byte view record of a render pipeline from a camera: the view matrix, the frustum F
// (at view+0x60, through sead_persp_proj_inline_b), the inverse view matrix and the cull volume at view+0x2f0. That
// volume is the one render_job_record's per-submesh paths test each submesh box against (PassView::cull_volume,
// hr/port/render/job_record_types.h: [P+0x18] + 0x480·view + 0x2f0, with P the pass's RenderPass, whose +0x10 / +0x18
// are this function's x0+0x10 / +0x18) and that cull_cpu_shapes' per-view submesh lists use. It is F's world planes
// and world box copied: no arithmetic. view_main_records_set sets the main pipeline's views 0, 1 and 2 from its
// camera ([pipe+0x5f0]; job_calc_runner 0x800998a0 calls it once a frame).
//
// So the volume is a function of the camera's view matrix and projection alone (what sead_persp_proj_inline_b makes of
// them: F+0x1f0..+0x264) plus the view's h[+0x468] bits 0 and 1 (planes 2 and 3 left out; their writer is U).
// Rule C: the meaning of the planes' order in F (which world plane is near / far / a side) is U here (it is
// sead_persp_proj_inline_b's, 0x8035b230..0x8035b674); the meaning of F+0x268 bit 1 (set by sead_persp_proj_inline_b
// at 0x8035abe0 when the projection matrix's element +0x28 or +0x2c is > 0, I) is U; the object at pipe+0x3160 that
// the tail call takes and the word at pipe+0x54c0 copied to each view's +0x470 are U.
#pragma once

#include <cstdint>

#include "port/cull/frustum_aabb.h"

namespace hr::port::view {

/// A 3x4 matrix, 3 rows of (x, y, z, t) (0x30 bytes)
struct Mtx34 {
    float rows[3][4] = {};
};

/// A world plane of the frustum F (0x10 bytes: the normal, then d)
struct FrustumWorldPlane {
    float normal[3] = {};   // +0x00
    float d = 0;            // +0x0c
};

/// Bits of Frustum::flags (b[F+0x268])
namespace FrustumFlag {
constexpr int kProjectionSignBit = 1;   // into CameraViewFlag::kProjectionSign (meaning unknown, see the header)
}  // namespace FrustumFlag

/// The frustum F at view+0x60 (sead_persp_proj_inline_b fills it; 0x270 bytes in the engine): the fields
/// view_camera_set reads. Offsets on F, the view's in brackets.
struct Frustum {
    Mtx34 view;                              // +0xa8 [+0x108]: the view matrix sead_persp_proj_inline_b copies from its x1
    Mtx34 inverse_view;                      // +0xd8 [+0x138]: its inverse (written when the determinant != 0)
    FrustumWorldPlane world_planes[6];       // +0x1f0 [+0x250]: the 6 world planes
    float world_min[3] = {};                 // +0x250 [+0x2b0]: the world box of the corners
    float world_max[3] = {};                 // +0x25c [+0x2bc]
    uint8_t flags = 0;                       // +0x268 [+0x2c8]: see FrustumFlag
};

/// Bits of CameraView::plane_flags (h[view+0x468]; writer U)
namespace CameraPlaneFlag {
constexpr uint16_t kSkipPlane2 = 1u << 0;   // world plane 2 (F+0x210) is not put into the volume (meaning unknown)
constexpr uint16_t kSkipPlane3 = 1u << 1;   // world plane 3 (F+0x220) is not put into the volume (meaning unknown)
}  // namespace CameraPlaneFlag

/// Bits of CameraView::flags (b[view+0x46a]); bit 0 is view/types.h's SceneViewFlag::kWritten
namespace CameraViewFlag {
constexpr uint8_t kInverseFromFrustum = 1u << 1;   // the view matrix equals F's: the inverse is F's (else computed)
constexpr uint8_t kProjectionSign = 1u << 2;       // FrustumFlag::kProjectionSignBit (PassView::flags bit 2, which
                                                   // render_job_record puts into the pass word's bit 6)
}  // namespace CameraViewFlag

/// One view record of a render pipeline (0x480 bytes, CameraViewArray::views + 0x480·i): the fields view_camera_set
/// writes and reads. Owner: this port (from the camera, game logic).
struct CameraView {
    Mtx34 view;                    // +0x000: the camera's view matrix (x2's 0x30 bytes)
    Mtx34 inverse_view;            // +0x030
    Frustum frustum;               // +0x060: F (the instance cull's CameraRecord, cull/types.h, is this F)
    cull::CullVolume volume;       // +0x2f0: min +0x2f0, max +0x300, planes +0x310 + 0x20k, count +0x3d0, test_box +0x3d4
    uint16_t plane_flags = 0;      // +0x468: see CameraPlaneFlag
    uint8_t flags = 0;             // +0x46a: see CameraViewFlag
    uint64_t unk_470 = 0;          // +0x470: [x5] (meaning unknown)
};

/// x0 of view_camera_set: the pipeline's view array (the same object as render_job_record's RenderPass P: +0x10 the
/// view count, +0x18 the views)
struct CameraViewArray {
    uint32_t view_count = 0;       // +0x10: an index at or past it uses view 0 (b.hs / csel lo: unsigned)
    CameraView* views = nullptr;   // +0x18
};

/// Hook: sead_persp_proj_inline_b 0x8035a8c0 (F, camera matrix x1, projection x2), 1422 instructions: F's view matrix
/// (+0xa8 = [x1]), its inverse, the projection's update (its virtuals devirtualized), near / far / fovy / aspect,
/// the corners, the side planes, the world planes and the world box. Not ported (U beyond the fields above).
void sead_persp_proj_inline_b(Frustum& f, const Mtx34* camera, const void* projection);

/// Hook: mtx34_inverse (out, in): the 3x4 inverse (not ported here)
void mtx34_inverse(Mtx34& out, const Mtx34& in);

/// view_camera_set 0x8035a410 (192 instructions): view `index` (view 0 when index >= the count) from the camera
/// matrix `view` (x2), the projection (x3) and F's camera matrix (x4); [unk_470_source] into +0x470
void view_camera_set(CameraViewArray& pipe, uint32_t index, const Mtx34* view, const void* projection,
                     const Mtx34* frustum_camera, const uint64_t* unk_470_source);

// ---- view_main_records_set 0x8035a240 -------------------------------------------------------------------------------

/// A camera's matrix holder ([cam+0x78] and the other camera's +8): its 3x4 at +8
struct CameraMatrixHolder {
    Mtx34 matrix;                  // +0x08
};

/// The other camera [cam+0x1f0] (game logic; its meaning U): its holder at +8 (so its matrix at +0x10)
struct AltCamera {
    CameraMatrixHolder holder;     // +0x08
    const void* projection = nullptr;   // +0x160
};

/// Bits of MainCamera::flags (h[cam+0x8a]); the other camera is used when (flags & kAltAny) and (flags & kAltEnable)
/// and it exists. Meaning unknown (named by that use).
namespace MainCameraFlag {
constexpr uint16_t kAltAny = 0x21;      // bits 0 and 5: either
constexpr uint16_t kAltEnable = 0x2;    // bit 1
}  // namespace MainCameraFlag

/// The pipeline's camera [pipe+0x5f0] (game logic)
struct MainCamera {
    const CameraMatrixHolder* view_holder = nullptr;   // +0x78: null: the default holder
    const void* projection = nullptr;                  // +0x80: null: the default projection
    uint16_t flags = 0;                                // +0x8a: see MainCameraFlag
    const AltCamera* alt = nullptr;                    // +0x1f0
};

/// Bits of view_main_records_set's w1
namespace MainRecordsArg {
constexpr int kFrustumFromMainBit = 0;  // F's camera is the main holder even when the other camera is used (meaning U)
}  // namespace MainRecordsArg

/// x0 of view_main_records_set: the pipeline (game logic)
struct CameraPipeline {
    CameraViewArray views;                 // +0x10, +0x18
    void* unk_3160 = nullptr;              // &pipe+0x3160: the tail call's x0 (the object there: U)
    const MainCamera* camera = nullptr;    // +0x5f0
    uint64_t unk_54c0 = 0;                 // +0x54c0: view_camera_set's [x5]
};

/// The globals view_main_records_set takes when the camera's pointers are null
struct CameraDefaults {
    const CameraMatrixHolder* view_holder = nullptr;   // [g_84cb5840]
    const void* projection = nullptr;                  // [g_84cb5848]
};

/// Hook: f_80365cf0 (&pipe+0x3160, &view0's F), tail-called at 0x8035a38c (not read, U)
void pipeline_frustum_tail(void* object, Frustum* view0_frustum);

/// view_main_records_set 0x8035a240 (113 instructions): views 0, 1, 2 of the pipeline from its camera
void view_main_records_set(CameraPipeline& pipe, uint32_t arg, const CameraDefaults& defaults);

}  // namespace hr::port::view
