// Verified bitwise 2026-11-27: the camera planes' distances (the only floats the unit stores, 0x8043e080..0x8043e600)
// on math/a64_arith.h / a64_fused.h in the code's operand order (NaN results A64's); the box and occluder tests keep
// x86 arithmetic, whose NaN sign / payload no compare, fcvtzs or fmin / fmax result depends on. tests/terrain_view_mask
// seeds 1..3, 20000 cases of each of 4 kinds: 0 differ.
// Verified against 0x8043d720..0x8043e080, 0x8043e080..0x8043e600, 0x834bcd60..0x834bcefc and 0x834bcf00..0x834bd0d4 by line on 2026-11-27: 3 deviations fixed
//   tera_view_mask_build: the deformable group is compared with the whole stack word [sp+8] (ldr w at 0x8043da8c), the
//   camera index is all of w3 (mov w25, w3; both were a byte); the cascade view index is signed (smaddl at 0x8043d9e4).
//   Comments: the function locks the deformable list's mutex itself; the local list of 16 nodes. The ortho near plane
//   (camera +0x210) goes through the near point, only +0x220 through the far point, as ported.
//   Also run bitwise from the image under unicorn: hr/port/tests/terrain_view_mask/ (80000 cases a seed, seeds 1..3, 7).
// The Ground stage drawer's per-view record mask: tera_view_mask_build 0x8043d720..0x8043e080 (598 instructions) and
// its callees tera_view_mask_camera_planes f_8043e080 (0x8043e080..0x8043e600), cull_occluder_box_test f_834bcf00
// (0x834bcf00..0x834bd0d4) and cull_occluder_rect_test f_834bcd60 (0x834bcd60..0x834bcefc). Same unit as
// terrain/ground_draw.{h,cpp} (I): the drawer of TeraTerrain's Ground stage. Its one caller in the drawer is
// 0x80436d10 (the mask cache 0x80435fd4..0x80436140 calls it on a miss; the cache is the caller's).
//
// The mask holds two bits per record (by TeraRecord::index): bit 0 = drawn in this view. A record is tested only when
// its parent's bit 0 is set (record 0 is pre-set), so the walk from the last record down relies on the selection's
// order (parents after children in the list). Each tested record's box (its centre, size and height range widened by
// the deformables' height range) goes through the camera's box and planes, or a cascade's planes, then the occluder.
//
// Inputs by kind (all game state unless said): the camera record (its matrix, planes, box, near / far: the frame's
// camera), the cascade system ([[[g_84eb0cf8]+0x68]+0x138]: the shadow cascades of the frame, its settings X are
// config set by the game), the occluder (the occlusion read-back, passes 0 / 3 only), the deformable list on the
// drawer (game objects that dig into the ground) and the stage's selected records (ground_select's output).
#pragma once

#include <cstdint>

#include "port/cull/occluder_sphere.h"
#include "port/terrain/ground_select.h"

namespace hr::port::terrain {

/// A plane {n, d}: a point p is outside when dot(p, n) > d (16 bytes)
struct TeraMaskPlane {
    float normal[3];
    float distance;
};
static_assert(sizeof(TeraMaskPlane) == 0x10);

/// Bits of TeraMaskCamera::flags
enum class TeraMaskCameraFlag : uint8_t {
    kPerspective = 1u << 0,    // f_8043e080's tbz #0 at 0x8043e0b4 (set: the planes through the eye; written by
                               // frustum_from_projection 0x80360a60 as m[3][2] < -0.5, view/frustum.h)
};

/// The camera record the drawer passes (x4 = [[ctx+0x18]+0x18] + camera * 0x480 + 0x60); only the fields read
struct TeraMaskCamera {
    uint8_t unk_000[0xd8];
    float to_world[3][4];               // +0x0d8 (I: view to world, rows x / y / z, column 3 the eye)
    uint8_t unk_108[0x188 - 0x108];
    float frustum_terms[3][4];          // +0x188 (the inverse projection's rows 0..2; orthographic only: corner sums)
    uint8_t unk_1b8[0x1c8 - 0x1b8];
    float near_distance;                // +0x1c8 (the projection's near; perspective only)
    float far_distance;                 // +0x1cc (its far; perspective only, when the far override is not > 0)
    uint8_t unk_1d0[0x1f0 - 0x1d0];
    TeraMaskPlane planes[6];            // +0x1f0 (normals; the distances are rebuilt from the points)
    float box_min[3];                   // +0x250
    float box_max[3];                   // +0x25c
    uint8_t flags;                      // +0x268 (TeraMaskCameraFlag)
};
static_assert(__builtin_offsetof(TeraMaskCamera, to_world) == 0xd8);
static_assert(__builtin_offsetof(TeraMaskCamera, frustum_terms) == 0x188);
static_assert(__builtin_offsetof(TeraMaskCamera, near_distance) == 0x1c8);
static_assert(__builtin_offsetof(TeraMaskCamera, planes) == 0x1f0);
static_assert(__builtin_offsetof(TeraMaskCamera, box_min) == 0x250);
static_assert(__builtin_offsetof(TeraMaskCamera, flags) == 0x268);

/// One shadow cascade (0x628 bytes)
struct TeraCascade {
    uint8_t unk_000[0x490];
    int32_t plane_count;                // +0x490 (> 12: tested per record through the view; < 1: no planes)
    TeraMaskPlane planes[24];           // +0x494 (the per-record path reads index < 24, else plane 0)
    uint8_t unk_614[0x628 - 0x614];
};
static_assert(sizeof(TeraCascade) == 0x628);
static_assert(__builtin_offsetof(TeraCascade, planes) == 0x494);

/// The cascades of one view (0x15d0 bytes)
struct TeraCascadeView {
    uint8_t unk_000[0x388];
    uint32_t cascade_count;             // +0x388
    uint8_t unk_38c[0x4];
    TeraCascade* cascades;              // +0x390 (an index >= the count reads cascade 0)
    uint8_t unk_398[0x15d0 - 0x398];
};
static_assert(sizeof(TeraCascadeView) == 0x15d0);

/// The cascade settings X ([G2+0xae8]; config)
struct TeraCascadeSettings {
    uint8_t unk_000[0x4e0];
    uint8_t enabled_4e0;                // +0x4e0 (== 1 required)
    uint8_t unk_4e1[0xa40 - 0x4e1];
    uint8_t enabled_a40;                // +0xa40 (== 1 required)
    uint8_t unk_a41[0x19f8 - 0xa41];
    uint8_t flags_19f8;                 // +0x19f8 (bit 0 set: no cascade planes)
};
static_assert(__builtin_offsetof(TeraCascadeSettings, enabled_a40) == 0xa40);
static_assert(__builtin_offsetof(TeraCascadeSettings, flags_19f8) == 0x19f8);

/// The cascade system G2 = [[[g_84eb0cf8]+0x68]+0x138]
struct TeraCascadeSystem {
    uint8_t unk_000[0xae8];
    const TeraCascadeSettings* settings;   // +0xae8
    uint8_t unk_af0[0xd58 - 0xaf0];
    uint32_t view_count;                // +0xd58
    uint8_t unk_d5c[0x4];
    const TeraCascadeView* views;       // +0xd60 (an index >= the count reads view 0)
    uint8_t unk_d68[0xe40 - 0xd68];
    uint32_t view_mask;                 // +0xe40 (bit (view & 31): the view has cascade planes)
};
static_assert(__builtin_offsetof(TeraCascadeSystem, settings) == 0xae8);
static_assert(__builtin_offsetof(TeraCascadeSystem, views) == 0xd60);
static_assert(__builtin_offsetof(TeraCascadeSystem, view_mask) == 0xe40);

/// An intrusive list node (next at +8)
struct TeraListNode {
    TeraListNode* prev;                 // +0x0
    TeraListNode* next;                 // +0x8
};

/// The drawer's deformable list (S+0x2d58). tera_view_mask_build itself locks the mutex at S+0x2d38 around the walk
/// (os_lock_mutex 0x83c62460 / os_unlock_mutex 0x83c62470, only when the count is nonzero); the port reads the list as
/// handed over and takes no lock.
struct TeraDeformableList {
    TeraListNode head;                  // +0x00 (S+0x2d58; the walk stops back at it)
    uint32_t count;                     // +0x10 (S+0x2d68; 0: no walk)
    int32_t node_offset;                // +0x14 (S+0x2d6c; object = node - offset)
};

/// Bits of TeraDeformable::flags (both required)
enum class TeraDeformableFlag : uint32_t {
    kActive = 1u << 1,                  // U: the names
    kAffectsGround = 1u << 3,
};

/// One deformable object (only the fields read)
struct TeraDeformable {
    uint8_t unk_000[0x28];
    uint8_t group;                      // +0x028 (must equal the call's group; the drawer passes 0)
    uint8_t unk_029[0x50 - 0x29];
    float box[4];                       // +0x050 (copied into a local list of 16 nodes the function never reads; a 17th
                                        //  qualifying object makes the engine store to address 0: not modelled)
    uint8_t unk_060[0x8];
    float height_lo;                    // +0x068 (the minimum over the list, starting at 0)
    float height_hi;                    // +0x06c (the maximum, starting at 0)
    uint8_t unk_070[0x294 - 0x70];
    uint32_t flags;                     // +0x294 (TeraDeformableFlag)
};
static_assert(__builtin_offsetof(TeraDeformable, height_lo) == 0x68);
static_assert(__builtin_offsetof(TeraDeformable, flags) == 0x294);

/// The occluder fields the mask reads beyond the cell grid's (hr::port::cull::Occluder)
struct TeraMaskOccluder {
    const hr::port::cull::Occluder* grid;   // the cell grid, pyramid and projection
    float to_view[3][4];                // +0x328 (I: world to view; row 2 gives the depth, column 3 the offset)
    uint8_t box_corners;                // +0x6df (1: the box's 8 corners through cull_occluder_rect_points)
};

/// The local volume (sp+0x1a8 in tera_view_mask_build)
struct TeraMaskVolume {
    uint8_t use_planes = 0;             // +0x00 (1: the planes here; 0: the cascade view's own planes per record)
    uint8_t use_box = 0;                // +0x01 (1: the box test first)
    int8_t cascade = -1;                // +0x02 (0xff; the cascade index on the cascade path)
    uint8_t plane_count = 0;            // +0x03
    TeraMaskPlane planes[12] = {};      // +0x04 (initialised to {g_84c9e7d8's (1, 0, 0), 0})
    float box_min[3] = {};              // +0xc4 (FLT_MAX)
    float box_max[3] = {};              // +0xd0 (-FLT_MAX)
    const TeraCascadeView* cascade_view = nullptr;   // +0xe0
};
static_assert(__builtin_offsetof(TeraMaskVolume, planes) == 0x04);
static_assert(__builtin_offsetof(TeraMaskVolume, box_min) == 0xc4);
static_assert(__builtin_offsetof(TeraMaskVolume, box_max) == 0xd0);
static_assert(__builtin_offsetof(TeraMaskVolume, cascade_view) == 0xe0);
static_assert(sizeof(TeraMaskVolume) == 0xe8);

/// tera_view_mask_camera_planes f_8043e080(Q, camera, far): the camera's box and its 5 or 6 planes into Q (Q[0] = 1,
/// Q[1] = far < 0). far: the far override (> 0 replaces the camera's far distance; 0 drops the far plane).
void tera_view_mask_camera_planes(TeraMaskVolume& q, const TeraMaskCamera& camera, float far);

/// cull_occluder_rect_test f_834bcd60(O, rect, near): the pyramid then the depth grid over rect. 0: proven visible,
/// else hr::port::cull::OccluderResult bits (as cull_occluder_sphere_test's tail).
uint32_t cull_occluder_rect_test(const hr::port::cull::Occluder& o, const hr::port::cull::OccluderRect& rect, float near);

/// cull_occluder_box_test f_834bcf00(O, centre, extents, near): the view-space box (centre, extents along the
/// occluder's rows) as 8 corners through cull_occluder_rect_points, then cull_occluder_rect_test.
uint32_t cull_occluder_box_test(const TeraMaskOccluder& o, const float centre[3], const float extents[3], float near);

/// tera_view_mask_build's arguments (x0..x7, s0 and the two stack words)
struct TeraViewMaskArgs {
    const TeraDeformableList* deformables;   // x1 = S: its list at +0x2d58
    uint32_t tera_view;                 // w2 = b[ctx+0x38]
    uint32_t camera_index;              // w3 (all 32 bits; the drawer passes b[ctx+0x63])
    const TeraMaskCamera* camera;       // x4
    const TeraMaskOccluder* occluder;   // x5 (passes 0 / 3; else null)
    int32_t record_count;               // [x6] (ldrsw; the stage's list +0xa0)
    TeraRecord* const* records;         // [x6+8]
    uint32_t mask_records;              // w7 (the memset covers (2 * w7 + 7) / 8 bytes)
    float far_override;                 // s0 (pass 7: the alternate meshes' far distance, else -1)
    bool cascade_pass;                  // [sp] (pass 8)
    uint32_t deformable_group;          // [sp+8] (ldr w: the object's group byte against the whole word; the drawer
                                        //  passes 0)
    const TeraCascadeSystem* cascades;  // [[[g_84eb0cf8]+0x68]+0x138] (read only when cascade_pass with camera 5..8)
};

/// tera_view_mask_build 0x8043d720: fills mask (64-bit words, 2 bits per record) for the view.
void tera_view_mask_build(uint64_t* mask, const TeraViewMaskArgs& a);

}  // namespace hr::port::terrain
