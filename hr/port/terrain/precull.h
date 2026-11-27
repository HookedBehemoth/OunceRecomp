// Verified against f_83a741c0 0x83a741c0..0x83a7468c (tera_drawable_precull 0x83398530 inlined) by line on 2026-11-27: 0 deviations fixed
// The terrain drawables' per-camera pre-cull: f_83a741c0 (307 instructions; called by terrain_views_update 0x8079d830
// at +0x7fc) walks the scene's drawable list and calls each drawable's vfunc +0x38; the deformable drawable's
// tera_drawable_precull 0x83398530 (178 instructions) is inlined there (0x83a74248..0x83a743c0 with the blocks
// 0x83a74460..0x83a74688) when the slot holds it.
//
// What it does (C): with no camera (x5 null) every cached record mask of the drawable is released (key -1). With a
// camera, the first released entry of the drawable's mask cache (terrain/mask_cache.h; none: nothing) is tagged with
// the key (drawer view << 16 | tera view << 8 | camera index) and the camera's stamp and built by tera_view_mask_build
// for the view entry's Ground stage (the first stage of type 0x24950135, through the stage's RTTI cast when its
// vtable[0] is not the Ground stage's 0x83ab61f0; none: nothing). The occluder is the view entry's +0xd0 for camera
// index 0, else none; the far override -1; the cascade flag camera index 5..9 (sub w8, w3, #5; cmp #5; cset lo);
// the deformable group 0. The draw-time lookup (mask_cache.cpp) then finds the entry by its key and stamp.
#pragma once

#include <cstdint>

#include "port/terrain/mask_cache.h"
#include "port/terrain/shape_lookup.h"

namespace hr::port::terrain {

/// A terrain drawable (the list's element; only the fields read)
struct TeraDrawable {
    const uint64_t* vtable;             // +0x00 (guest code addresses; +0x38 the pre-cull)
    uint8_t unk_08[0x10];
    const TeraDrawer* drawer;           // +0x18 (S)
    uint8_t unk_20[0x90 - 0x20];
    TeraMaskCache cache;                // +0x90 (count) / +0x98 (entries)
};
static_assert(__builtin_offsetof(TeraDrawable, cache) == 0x90);

/// The scene's drawable list link (prev +0, next +8)
struct TeraDrawableLink {
    TeraDrawableLink* prev;
    TeraDrawableLink* next;
};

/// The scene fields the walk reads
struct TeraPrecullScene {
    uint8_t unk_0000[0x2c90];
    TeraDrawableLink head;              // +0x2c90 (the sentinel; its next +0x2c98 is the first)
    uint8_t unk_2ca0[0x4];
    int32_t link_offset;                // +0x2ca4 (ldrsw: the link's offset in the drawable)
};
static_assert(__builtin_offsetof(TeraPrecullScene, head) == 0x2c90);
static_assert(__builtin_offsetof(TeraPrecullScene, link_offset) == 0x2ca4);

/// The pre-cull's arguments (x1..x5) and the cascade system tera_view_mask_build reads
struct TeraPrecullArgs {
    uint32_t drawer_view;               // w1
    uint32_t tera_view;                 // w2
    uint32_t camera_index;              // w3
    const uint32_t* stamp;              // x4 (the camera record's stamp word)
    const TeraMaskCamera* camera;       // x5 (null: release every entry)
    const TeraCascadeSystem* cascades;
};

/// The vtable[0] of the Ground stage (0x84c77a20 +0: the RTTI cast is skipped when the stage's slot holds it)
constexpr uint64_t kTeraGroundStageCast = 0x83ab61f0;
/// The deformable drawable's pre-cull, inlined by the walk when the vfunc +0x38 slot holds it
constexpr uint64_t kTeraDrawablePrecull = 0x83398530;

/// tera_drawable_precull 0x83398530 (and its inline copy in f_83a741c0)
void tera_drawable_precull(TeraDrawable* d, const TeraPrecullArgs& a);
/// f_83a741c0: every drawable of the scene's list, in list order
void tera_scene_precull(TeraPrecullScene* scene, const TeraPrecullArgs& a);

// ---- engine functions the integration defines ----

/// The stage's vtable[0](stage, g_84ca7bf0's type info) when it is not kTeraGroundStageCast: the cast (null: no build)
void* tera_stage_cast(void* stage);
/// A drawable's own vfunc +0x38(d, w1, w2, w3, x4, x5) when it is not kTeraDrawablePrecull
void tera_drawable_precull_virtual(TeraDrawable* d, const TeraPrecullArgs& a);

}  // namespace hr::port::terrain
