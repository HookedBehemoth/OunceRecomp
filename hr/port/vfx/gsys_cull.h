// UNVERIFIED. vfx_gsys_eset_cull 0x82bf1020 (356 instructions, 0x82bf1020..0x82bf15b0, whole): the gsys
// VfxSystemCallback (vtable 0x84b3ffb8) slot +0xf8, called by vfx_eset_check (system_callbacks.cpp) for each emitter set
// before its draw list entry. Test: hr/port/tests/vfx_gsys_cull/.
//
// What it decides (C): whether the emitter set is drawn in this camera block's view (1: kept, 0: culled). Kept without a
// test: no eset or info (0), no camera block, the methods 4, 5, 16, 25, no cull view [[CB+0xe0]+8], the eset's cull
// state [eset+0x380] with +0xb bit 2, eset+0xb4 != 1, or the gsys object's b[+0x300] bit 2. Else its bounding sphere:
// radius r = max(scale) x (*[eset+0x108] when set and non-zero, else the gsys default [*g_84eb3030+0x13c]), centre p =
// the eset's world matrix (+0x270, columns) applied to [eset+0x110] x max(scale) (the origin when null), then
//   - CB+0xa8 != -1: culled when r <= 0 or outside one of the view record's planes (M = [[CB+0xe0]]: record
//     [M+0xd60] + 0x15d0 x view_index (clamped to 0 by [M+0xd58]), its sub-record [+0x390] + 0x628 x CB+0xa8 (clamped
//     by [+0x388]), [+0x490] planes at +0x494, index >= 24 reading plane 0);
//   - the camera extra E = [CB+0xa0] when set: culled by its near / far (+0x1c8 / +0x1cc) and its four side planes (+8,
//     interleaved) in E's view (+0x108, columns);
//   - eset+0xb0 == 1: the occluder test of V ([[CB+0xe0]+8]) in V's view rows (+0x930), skipped (kept) when the skip
//     depth is beyond the sphere's nearest depth; culled when the test gives exactly 1 (not proven visible, no cell
//     bits). The test is cull_occluder_sphere_test 0x834bca90's code inlined (0x82bf1250..0x82bf1474; see the README's
//     inlined duplicates), called here with O = V+0x608.
//
// Inputs. Game state (captures): the eset's fields, the camera block, the group set's M and V with V's occluder, E,
// the gsys object's byte +0x300 and the default radius. Nothing is computed upstream by hr.
// Hooks: the occluder of V (the adapter builds cull::Occluder from V+0x608; its projection is V+0xba8), and through
// cull_occluder_sphere_test the free hooks cull_occluder_rect_mode1 / mode2.
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/cull/occluder_sphere.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// M = [[CB+0xe0]] (VfxGroupSet::cull_scene): the view records
struct VfxCullScene {
    uint8_t unk_0[0xd58];
    uint32_t record_count;               // +0xd58 (unsigned compare)
    uint8_t unk_d5c[4];
    const uint8_t* records;              // +0xd60 (stride 0x15d0: VfxCullRecord)
};
static_assert(offsetof(VfxCullScene, records) == 0xd60);
struct VfxCullRecord {
    uint8_t unk_0[0x388];
    uint32_t sub_count;                  // +0x388
    uint8_t unk_38c[4];
    const uint8_t* subs;                 // +0x390 (stride 0x628: VfxCullPlanes)
};
static_assert(offsetof(VfxCullRecord, subs) == 0x390);
struct VfxCullPlanes {
    uint8_t unk_0[0x490];
    int32_t count;                       // +0x490 (signed: < 1 none)
    float planes[24][4];                 // +0x494 (a, b, c, d: a x + b y + c z - d)
};
static_assert(offsetof(VfxCullPlanes, planes) == 0x494);

/// E = [CB+0xa0] (VfxCameraBlock::camera_extra)
struct VfxCullCamera {
    uint8_t unk_0[8];
    float planes[4][4];                  // +0x008 (a, b, c, d; ld4)
    uint8_t unk_48[0x108 - 0x48];
    float view[4][4];                    // +0x108 (columns)
    uint8_t unk_148[0x1c8 - 0x148];
    float near_z;                        // +0x1c8
    float far_z;                         // +0x1cc
};
static_assert(offsetof(VfxCullCamera, view) == 0x108 && offsetof(VfxCullCamera, near_z) == 0x1c8);

/// V = [[CB+0xe0]+8] (VfxGroupSet::cull_view): its view rows; the occluder at +0x608 is the hook's
struct VfxCullView {
    uint8_t unk_0[0x930];
    float view_rows[3][4];               // +0x930
};
static_assert(offsetof(VfxCullView, view_rows) == 0x930);

/// The gsys globals the vfx gsys slots read (each the object its variable points at)
struct VfxGsysGlobals {
    const uint8_t* gsys = nullptr;       // *g_84e41668: +0x300 bit 2 (no eset cull), +0x30c, +0x3f0..+0x404 the camera,
                                         // +0xf2d0 the DrawPass switch records (gsys_pass_switch.h)
    const uint8_t* defaults = nullptr;   // *g_84eb3030: +0x13c the default eset cull radius
};

/// The engine calls of the gsys slots to the integration
struct VfxGsysHooks {
    virtual ~VfxGsysHooks() = default;
    /// The occluder of V (V+0x608 as cull::Occluder; projection = V+0xba8)
    virtual const cull::Occluder& view_occluder(const VfxCullView* v) = 0;
    /// r->vf18(r, &out, "NSurface/AfterDofAutoSwitchDist", 0x1f) (0x8003c348): the renderer's float parameter by
    /// name, null: none (gsys_pass_switch.cpp)
    virtual const float* renderer_param(const VfxRenderer* r, const char* name, int32_t length) = 0;
};

/// vfx_gsys_eset_cull 0x82bf1020 (obj, eset, ei): 1 kept, 0 culled
bool vfx_gsys_eset_cull(const VfxEmitterSet* eset, const VfxEsetInfo* ei, const VfxGsysGlobals& g, VfxGsysHooks& hooks);

}  // namespace hr::port::vfx
