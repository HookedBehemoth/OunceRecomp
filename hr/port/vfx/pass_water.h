// Verified against 0x80279400..0x802795b4, 0x802795c0..0x80279898 and 0x83539270..0x83539288 by line on 2026-11-27:
// 0 deviations fixed (one listed deviation: the null-manager return at 0x802795a0, see pass_water.cpp)
// The water pass's effect draws: span 0x80279400..0x8027989c (pass_water, vfx_draw_methods_14_15 f_802795c0,
// vfx_draw_methods_11_12 f_80279730) and f_83539270 0x83539270..0x8353928c (the colour-write switch, another unit:
// six instructions, kept here with its only effect callers). Likely original unit: the game's water pass (gsys),
// with pass_water_caller 0x80279b30 (water_caller.cpp) (I).
//
// What it decides (C): pass_water (pass key 2 / 3 of pass_water_caller) first calls the drawer's pre-draw function
// (+0x150, when set). When the view set record's water object has no mask bits (+0x510 | +0xaa8, low 5) or the
// manager's flags hold bit 20, it draws methods 0x14 / 0x15 (kind 1) and 0x11 / 0x12 (kind 2), each pair with the
// colour writes off. Then, the colour writes off when a manager and a context exist, it draws methods 0xc and 0xd
// (DrawPass 12 / 13: e.g. the HF cut-grass debris) through vfx_draw_view_kind_method with kind 3 (selector
// [mgr+0x1404]: the `_1` variation) and the view's camera record 0, and turns the colour writes back on (0xf).
#pragma once

#include <cstdint>

#include "port/vfx/hooks.h"
#include "port/vfx/types.h"
#include "port/vfx/view_kind_method.h"

namespace hr::port::vfx {

/// The holder whose +0x18 is the view set the kind-1 / kind-2 fallbacks pass to vfx_draw_scene_method
/// (pass_water: [drawer+0x128] + 0x1b58)
struct VfxViewSetHolder {
    uint8_t unk_00[0x18];
    const VfxViewSet* views;             // +0x18 (re-read per call)
};
static_assert(offsetof(VfxViewSetHolder, views) == 0x18);

/// pass_water's a0 (pass_water_caller's a0, render_job_record's vfx item owner)
struct VfxWaterDrawer {
    uint8_t unk_000[0x128];
    uint8_t* scene;                      // +0x128 (its +0x1b58 is the VfxViewSetHolder)
    uint8_t unk_130[0x150 - 0x130];
    uint64_t pre_draw;                   // +0x150 (guest function; 0: none)
};
static_assert(offsetof(VfxWaterDrawer, scene) == 0x128);
static_assert(offsetof(VfxWaterDrawer, pre_draw) == 0x150);

/// f_83539270 0x83539270 (sys = x0, unused; on = w1 bit 0; gfx = x2): when gfx is set, f_80105fa0(gfx + 8, on ? 0xf :
/// 0) (the colour writes of all eight targets on or off)
void vfx_colour_writes_set(bool on, VfxGfxContext* gfx, VfxHooks& hooks);

/// f_802795c0 0x802795c0 (holder = x0, gfx = x1, view = x2, x3 unused, draw_view = w4 bit 0, w5 -> scene_method's
/// unused a5): unless [g_84ea2ea8]'s flags hold bit 24 (+0x137b bit 0), methods 0x14 / 0x15 through
/// vfx_draw_view_kind_method kind 1 (camera record 0, colour writes off around them when the manager is set), or,
/// without draw_view, through vfx_draw_scene_method (variation 0, no context, kind 0). mgr = [g_84ea2ea8].
void vfx_draw_methods_14_15(const VfxViewSetHolder& holder, VfxGfxContext* gfx, VfxDrawView& view, bool draw_view,
                            VfxManager* mgr, const VfxPrimitiveTextures& prims, VfxHooks& hooks);

/// f_80279730 0x80279730 (holder = x0, gfx = x1, view = x2, x3 / x4 unused, draw_view = w5 bit 0, w6 -> scene_method's
/// unused a5): the same as f_802795c0 for methods 0x11 / 0x12 and kind 2
void vfx_draw_methods_11_12(const VfxViewSetHolder& holder, VfxGfxContext* gfx, VfxDrawView& view, bool draw_view,
                            VfxManager* mgr, const VfxPrimitiveTextures& prims, VfxHooks& hooks);

/// pass_water 0x80279400 (drawer = a0, gfx = a1, views = a2, view = a3, index = w4 (the view set record), ctx = a5,
/// only passed to the pre-draw function). mgr = [[g_84ca2bc8]] (= [g_84ea2ea8]: the callees read it directly; null:
/// the engine faults at 0x802795a0 when the water mask is set, the port returns), prims = [[g_84ca2d50]].
void pass_water(const VfxWaterDrawer& drawer, VfxGfxContext* gfx, const VfxViewSet& views, VfxDrawView& view,
                uint32_t index, VfxPassContext* ctx, VfxManager* mgr, const VfxPrimitiveTextures& prims,
                VfxHooks& hooks);

}  // namespace hr::port::vfx
