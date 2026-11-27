// Verified against 0x80279b30..0x80279c60 by line on 2026-11-27: 0 deviations fixed
// The render job record's vfx item of kind 5 (the water / depth pass driver): span 0x80279b30..0x80279c60
// (pass_water_caller). Likely original unit: the game's water pass (gsys), next to pass_water 0x80279400 (I).
//
// What it decides (C): on the depth pass (ctx +0x9c == 1) it draws the effects of methods 0xc and 0xd (DrawPass 12 /
// 13: e.g. the HF grass debris) through vfx_draw_scene_method with variation 0, then 0x14 and 0x15 when the gate
// manager's flags hold bit 3 without bit 24; pass keys 2 and 3 go to pass_water (pass_water.cpp, UNVERIFIED). Every
// call passes kind 0, so the target set comes from the method and the view's flag bit 3.
#pragma once

#include <cstdint>

#include "port/vfx/hooks.h"
#include "port/vfx/pass_water.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// pass_water_caller 0x80279b30 (drawer = a0, gfx = a1, views = a2, view = a3, a4, ctx = a5). gate_mgr = [g_84ea2ea8]
/// (read without a null check at 0x80279bb4), mgr = [[g_84ca2bc8]] (the same variable), prims = [[g_84ca2d50]]
/// (pass_water's).
void pass_water_caller(const VfxWaterDrawer& drawer, VfxGfxContext* gfx, const VfxViewSet& views, VfxDrawView& view,
                       uint64_t a4, VfxPassContext& ctx, const VfxManager& gate_mgr, VfxManager* mgr,
                       const VfxPrimitiveTextures& prims, VfxHooks& hooks);

}  // namespace hr::port::vfx
