// Verified against 0x8002e240..0x8002e3f8 by line on 2026-11-27: 0 deviations fixed
// (g_84ca2cb0 = 0x808387d0, g_84ca2cb8 = 0x80559f60 in the image). Tested by unicorn differential
// (vfx_draw_list test: hr/port/tests/vfx_draw_list/).
// The gsys VfxSystemCallback's renderer draw check: span 0x8002e240..0x8002e3f8 (f_8002e240, slot +0x110 of vtable
// 0x84b3ffb8; f_8002e3f0). Likely original unit: the game's gsys vfx system callback (I).
//
// What decides the draws (C): by the renderer resource's type and the renderer's flag bits it refuses a renderer
// per variation selector (CB+0xc0, 1 = the depth-copy draws of pass_water_depth_copy): types 4 / 16 / 25 of an eset
// with +0x360 set never draw; with flag bit 0, types 21 / 26 / 28 draw only with selector 1 unless flag bit 1 is
// clear, DrawPass 1 / 7 / 22 renderers of other types skip selector 1, and DrawPass 5 skips selector 1 when flag bit 2.
#pragma once

#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// f_8002e3f0: [eset+0x360]
inline uint64_t vfx_eset_value_360(const VfxEmitterSet* e) { return e->value_360; }

/// f_8002e240 (cb, r, ri): false = the renderer does not draw
bool gsys_renderer_draw_check(VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);

}  // namespace hr::port::vfx
