// Verified (the offsets the two ports load and store) against 0x809cdb90 .. 0x809cdee8 and 0x80732f40 .. 0x80733108 by line on 2026-11-27: 0 deviations fixed
// Verified (CascadeFitRecord's and CascadeFitState's fields, by their load / store width and offset) against 0x80733120 .. 0x80733614 by line on 2026-11-27: 0 deviations fixed
// The objects the sun shadow's setup ports read and write (depth_shadow_set_init.cpp, sun_shadow_cascade_ranges.cpp):
// the shadow module's parameter nodes ([A+8], the config), its depth shadow set (A+0x240, which holds the per-view
// sun shadows F and the per-cascade skip limits cull_cpu_shapes reads at A+0x2a8 + 8k), a sun shadow F and its
// cascade records. Field models with the engine offsets in comments, not the engine's layout.
//
// A is the ModelScene's shadow module (ModelScene / the calc context + 0xae0). The other ports know the same
// objects by their readers' views: cull::ShadowContext / cull::SunShadow (cull/cascade_box.h: A+0x278, +0x280,
// +0x2a8 + 8k; F+0x1c0..+0x1d8, +0x250, +0x2b0, +0x388, +0x390), shadow::ShadowModule / SunShadowPass
// (shadow/types.h). They are kept apart so that each port keeps its own object code.
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/cull/cascade_box.h"

namespace hr::port::shadow {

/// The module's parameter nodes ([A+8], gfx_param_nodes_ctor 0x80723ef0: 0x20-byte nodes, the value at node +0x18,
/// names crc32-hashed; the nodes' loader is generic by name hash, U which file or code fills these). The values the
/// depth shadow set's init reads; defaults are the constructor's.
struct DepthShadowConfig {
    // Added with shadow/sun_shadow_view_update.cpp (sun_shadow_view_update 0x80731040; widths by its loads):
    uint8_t unk_4e0 = 0;                  // +0x4e0 (ldrb): == 1 with create_depth_shadow: the view update runs
    uint8_t unk_600 = 0;                  // +0x600 (ldrb): == 1: the light direction goes to [A+0x228]'s records
    uint8_t create_depth_shadow = 0;      // +0xa40 (ldrb): == 1: the view update runs
    uint8_t unk_19f8 = 0;                 // +0x19f8 (ldrb): bit 0: the view update does nothing
    uint32_t clip_plane_mask = 0;         // +0x1a58 (ldr w): bit k: clip_planes[k] clips every cascade body
    struct ClipPlane {
        float normal[3] = {};             // +0x00 (ldr x + ldr s): normalised (math_vec3_normalize) before use
        float d = 0;                      // +0x0c
    } clip_planes[4];                     // +0x1a98 + 0x28k
    float shadow_bias = 0;                // +0x1b38: ubo_shadow_cascade_write's m9 = it / the texel counts (name not read)
    uint8_t unk_1b98 = 0;                 // +0x1b98 (ldrb): == 1: A+0x364 bit view set, else cleared
    float lispsm_near_scale = 0;          // +0x1e58: F+0x2d0 = it · (1 − |light · view dir|) (raw with A+0x234 bit 6)
    float lispsm_far_scale = 0;           // +0x1e78: F+0x2f0 = it · |light · view dir| (raw with bit 6)
    uint8_t unk_1bf8 = 0;                 // +0x1bf8: into SunShadowView::unk_468 (name not read)
    float near_far_margin = 0;            // +0x1c18: every cascade's margin (name not read; label: the cascade bias
                                          // node block starts here)
    float refvalue_threshold[4] = {-1.0f, -1.0f, -1.0f, -1.0f};   // +0x1c78 + 0x40k: "depth_shadow_refvalue_threshold_%d"
                                          // (default -1.0: 0x807273d8, 0x807274c4, 0x807275b0, 0x8072769c)
    int32_t matrix_calc_type[4] = {};     // +0x1c98 + 0x40k: "depth_shadow_mtx_calc_type_%d" (default 0)
    int32_t cascade_num = 1;              // +0x1d98: "depth_shadow_cascade_num_0" (default 1: 0x807278c8)
    float cascade_near[4] = {};           // +0x1db8 + 0x20k: "depth_shadow_near_0_%d"
    float cascade_far = 0;                // +0x1e38: the last split (name not read)
    // ubo_shadow_cascade_write 0x80425950:
    uint8_t unk_1bd8 = 0;                 // +0x1bd8 (ldrb): == 1: the c3 cascade matrices are times the view's inverse
};

/// A per-cascade entry of the depth shadow set (A+0x2a8 + 8k = set +0x68 + 8k; cull_cpu_shapes reads it as
/// ShadowContext::cascade_skip_limit[k])
struct CascadeLimit {
    float refvalue_threshold = 0;         // +0x00: cascade k is skipped for a record whose reference value s
                                          // (the model's screen size R+0x28, 1.0 for a shape or a box) is <= it.
                                          // The set's init writes the config's value once; sun_shadow_split_update
                                          // rewrites it per frame for k < n: fmadd(Q+0xf8 − Q+0xf4, Q+0xf0, Q+0xf4)
    int32_t matrix_calc_type = 0;         // +0x04: 2 / 1 / else 0 from the config's (MatrixCalcType)
};

/// CascadeLimit::matrix_calc_type and the record's copy (the value set, meaning by name only)
namespace MatrixCalcType {
constexpr int32_t kType0 = 0;
constexpr int32_t kType1 = 1;
constexpr int32_t kType2 = 2;
constexpr uint32_t kCount = 3;            // an entry at or past it reads entry 0 of the table g_84ca2d48 (0, 1, 2)
}  // namespace MatrixCalcType

/// A polygon of a ShadowBody (UNVERIFIED; read by sun_shadow_slice_body's f_80735d70, sun_shadow_body_nearest and
/// sun_shadow_lispsm_fit): exact layout
struct ShadowBodyPolygon {
    uint32_t capacity = 0;                // +0x00: vertex slots (an index at or past it writes / reads slot 0)
    uint32_t unk_04 = 0;
    float (*vertices)[3] = nullptr;       // +0x08: 12-byte vertices
    int32_t count = 0;                    // +0x10: vertices in use
    uint32_t unk_14 = 0;
};
static_assert(sizeof(ShadowBodyPolygon) == 0x18 && offsetof(ShadowBodyPolygon, count) == 0x10);

/// A list of polygons (exact layout; two per body, one current)
struct ShadowBodyPolygonList {
    uint32_t capacity = 0;                // +0x00: polygon slots (an index at or past it takes slot 0)
    uint32_t unk_04 = 0;
    ShadowBodyPolygon** items = nullptr;  // +0x08
    int32_t count = 0;                    // +0x10: polygons in use
    uint32_t unk_14 = 0;
};
static_assert(sizeof(ShadowBodyPolygonList) == 0x18);

/// The cascade record's convex body (R+0x80, exact layout over the fields read): the frustum slice's 8 corners and its
/// faces, as sun_shadow_slice_body 0x807352f0 builds them (UNVERIFIED)
struct ShadowBody {
    ShadowBodyPolygonList segments;       // +0x00: the cut segments of a plane clip (2-vertex polygons; f_835671e0
                                          // collects them, f_835676d0 chains them into the cap)
    ShadowBodyPolygonList lists[2];       // +0x18, +0x30: the current one is lists[current] (current >= 2: lists[0])
    uint32_t current = 0;                 // +0x48: f_80735d70 fills lists[current ^ 1 (bit 0)], then flips it
    float corners[8][3] = {};             // +0x4c: (-1, -1), (1, -1), (1, 1), (-1, 1) at the near z, then the far z
    float diameter = 0;                   // +0xac (R+0x12c): sqrt of the largest squared corner distance (0: none
                                          // above 0)
};
static_assert(offsetof(ShadowBody, lists) == 0x18 && offsetof(ShadowBody, current) == 0x48 &&
              offsetof(ShadowBody, corners) == 0x4c && offsetof(ShadowBody, diameter) == 0xac && sizeof(ShadowBody) == 0xb0);

/// A cascade record ([F+0x390] + 0x628·k): the field the set's init writes, and the fields sun_shadow_cascade_setup
/// 0x80733120 writes or reads (shadow/sun_shadow_cascade_setup.cpp)
struct CascadeFitRecord {
    uint64_t sphere_fn[2] = {};           // +0x38: a pointer to member {code, adj 0} (stp x8, xzr): the sphere function,
                                          // f_83566120 (fit type 1) or f_83566530: (centre, r) at x2 to the box
                                          // (centre - r, centre + r), then the box function (0x83566130..0x83566160)
    uint64_t box_fn[2] = {};              // +0x48: the box function (min xyz, max xyz at x2): f_83566170 (fit type 1;
                                          // it reads +0x138.. and the basis) or f_83566350
    int32_t matrix_calc_type = 0;         // +0x70 (ldr w): the cascade's matrix calc type (sun_shadow_split_update
                                          // rewrites it per frame: label); kType2 takes the light basis from f_8356a8f0
    ShadowBody body;                      // +0x80: the frustum slice body (sun_shadow_slice_body's x0)
    float same_point_epsilon = 0;         // +0x130: F's (s2); also the body's +0xb0, sun_shadow_body_nearest's depth
                                          // tolerance (the setup's str s10, [x19, #0x130])
    int32_t corner_min[3] = {};           // +0x138 (str x / str w): the corner k (0..7) of the light-space NDC box with
                                          // the least x, y, z (the last one equal to the minimum; -1 when none)
    float near_distance = 0;              // +0x144
    int32_t corner_max[3] = {};           // +0x148: the greatest
    float far_distance = 0;               // +0x154
    float light_view[12] = {};            // +0x158: 3x4 (the light basis' x1)
    float light_proj[16] = {};            // +0x188: 4x4 (x2)
    float warp_view[12] = {};             // +0x1c8: sun_shadow_lispsm_fit's LiSPSM path (type 0): the light-space
                                          // LookAt toward the light's post-projection direction (3x4)
    float warp_proj[16] = {};             // +0x1f8: that path's frustum projection times the near-plane translation
    float planes_view[12] = {};           // +0x238: light_view's copy (fit type != 1, else sun_shadow_lispsm_fit's)
    float planes_proj[16] = {};           // +0x268: light_proj's copy
    float tex_matrix[16] = {};            // +0x2a8: f_807329e0's shadow texture matrix: the depth mode's bias table times
                                          // planes_proj times light_view (shadow/cascade_record_fit.h)
    float camera_view[12] = {};           // +0x2e8: the caller's a1 (3x4); sun_shadow_lispsm_fit's x1
    float camera_proj[16] = {};           // +0x318: a2 (4x4)
    float boxes[12][6] = {};              // +0x358 + 0x18·k: (FLT_MAX ×3, -FLT_MAX ×3) on exit; f_807329e0 tests 0..5
                                          // and merges each one's light-space box into 6..11 (f_83566090)
    float union_box[6] = {};              // +0x478: f_807329e0's union of boxes 6..11 (min xyz, max xyz)
    cull::ShadowCascadePlanes planes;     // +0x490 / +0x494
    uint8_t fit_type = 0;                 // +0x614 (strb): the fit state's +0x70 byte
    float fit_offset[2] = {};             // +0x618 / +0x61c: sun_shadow_lispsm_fit's box offset in units of the box
                                          // (0 unless the type-2 snap: (min - (centre - diameter/2)) / extent)
    float fit_scale[2] = {};              // +0x620 / +0x624: 1, or the type-2 snap's extent / extent (1 or the NaN)
};

/// sun_shadow_cascade_setup's x1 (F+0x152c): the read fields
struct CascadeFitState {
    float view[12] = {};                  // +0x00: 3x4, the light's view (f_80733620 / f_8356a8f0 read it: ldp s /
                                          // ldr q; verified 2026-11-27)
    float proj[16] = {};                  // +0x30: 4x4, the light's projection (copied by ldr q +0x30..+0x60)
    uint8_t fit_type = 0;                 // +0x70 (F+0x159c; ldrb): 1: the LiSPSM fit and lit cull planes
};
static_assert(offsetof(CascadeFitState, proj) == 0x30);
static_assert(offsetof(CascadeFitState, fit_type) == 0x70);

/// The cascade delegate embedded in F (+0x15a8; F+0x15a0 points at it); shadow::CascadeDelegate is its reader's view
struct EmbeddedCascadeDelegate {
    uint64_t vtable = 0;                  // +0x15a8: 0x84c2ef48
    const void* object = nullptr;         // +0x15b0: the shadow module A
    uint64_t function = 0;                // +0x15b8: sun_shadow_cascade_job_call 0x80668820
    int64_t adjust = 0;                   // +0x15c0: 0
};

/// The sun shadow class functions' selector (F+0x2b0, "bounding_calc_type": sun_shadow_view_params_init 0x80cfbc70
/// sets 1, the module's init f_809ccbc0 0x809ccc94..0x809cccb0 sets 2 when the config byte +0x1bb8 != 0, else 1)
enum class BoundingCalcType : int32_t {
    kType0 = 0,                           // the plane tests and a bounds accumulation (0x83565ac0 / 0x83565bf0)
    kType1 = 1,                           // the plane tests and the record's bounds (by unk_1528, see the ranges)
    kPlanesOnly = 2,                      // the plane tests only (0x83565d60 / 0x83565e40: cull_cpu_shapes inlines
                                          // them); cull_cpu_shapes' multi-part branch is not taken (0x800a04e4)
};

/// A sun shadow F ([A+0x280] + 0x15d0·view): the fields the setup ports read and write
struct SunShadowView {
    uint64_t box_test_fn = 0;             // +0x1c0: the box class function's code address
    int64_t box_test_adj = 0;             // +0x1c8: its this adjustment << 1 | virtual (0)
    uint64_t sphere_test_fn = 0;          // +0x1d0: the sphere class function's code address
    int64_t sphere_test_adj = 0;          // +0x1d8: 0
    int32_t cascade_count = 0;            // +0x250: "cascade_num"
    uint32_t unk_270 = 0;                 // +0x270: pass_sun_shadow_alloc's x3 (the view update's override path)
    BoundingCalcType bounding_calc_type = BoundingCalcType::kType1;   // +0x2b0
    float lispsm_near_offset = 0;         // +0x2d0: the view update's; f_807329e0's s0 for cascade 0
    float lispsm_far_offset = 0;          // +0x2f0: the view update's; f_807329e0's s1 for the last cascade
    int32_t unk_310 = 0;                  // +0x310: f_80732900's divisor of +0x408 / +0x428 (sdiv; meaning U)
    float* cascade_near = nullptr;        // +0x330: the splits (cascade_count + 1 entries)
    float same_point_epsilon = 0;         // +0x358
    float* near_far_margin = nullptr;     // +0x378: per cascade
    uint32_t record_count = 0;            // +0x388: an index at or past it takes record 0
    CascadeFitRecord* records = nullptr;  // +0x390 (0x628 bytes each in the engine)
    void* target = nullptr;               // F+0x398: the render target object (embedded; here its address): the view
                                          // update's f_807319e0 and pass_sun_shadow_alloc take it
    uint32_t unk_3e8 = 0;                 // +0x3e8: 1: f_835688b0 after the cascades (shadow::SunShadowPass)
    int32_t unk_408 = 0;                  // +0x408: f_80732900: (+0x408 / +0x310, +0x428 / +0x310) is
    int32_t unk_428 = 0;                  // +0x428: sun_shadow_lispsm_fit's x3 pair (meaning U)
    uint8_t unk_468 = 0;                  // +0x468: the config's unk_1bf8
    uint8_t unk_488 = 0;                  // +0x488: the cascade keys' unk_b8 (0x5a when set)
    uint8_t unk_4a8 = 0;                  // +0x4a8: the view update sets 1 on its override path (strb)
    uint8_t unk_1528 = 0;                 // +0x1528: 1: BoundingCalcType::kType1 takes 0x83565260 / 0x835653f0
    void* fit_state = nullptr;            // F+0x152c: sun_shadow_cascade_setup's x1 (an embedded object; here its
                                          // address)
    EmbeddedCascadeDelegate* delegate = nullptr;   // +0x15a0: = &delegate_storage
    EmbeddedCascadeDelegate delegate_storage;      // +0x15a8..+0x15c7
};

/// The module's depth shadow set (A+0x240; constructed by f_80cfa2f0, destroyed by f_83623090)
struct DepthShadowSet {
    int32_t shadow_count = 0;             // +0x38 (A+0x278; ldrsw here)
    SunShadowView* shadows = nullptr;     // +0x40 (A+0x280; 0x15d0 bytes each)
    CascadeLimit limits[4];               // +0x68 + 8k (A+0x2a8 + 8k)
    uint64_t unk_118 = 0;                 // +0x118
};

}  // namespace hr::port::shadow
