// Verified against vfx_emitter_draw 0x81261320..0x812615b4, f_8126a0b0 and the ten renderer vtables' +0x2b8 / +0x2d0 / +0x2e0 / +0x300 / +0x3b0 / +0x500..+0x538 (image.bin) by line on 2026-11-27: 0 deviations fixed
// One emitter's draw: span 0x81261320..0x812615b4 (vfx_emitter_draw); f_8126a0b0 (the emitter owner's ready bit) is
// inline here. Likely original unit: nn::vfx3::Emitter (I).
//
// What decides the draws (C): an emitter of an owner-gated set needs its owner ([+0x88]) present and ready. Each of
// its renderers in order gets the render info with its DrawPass (+0x10) and the variation selector (CB+0xc0, 0 when
// the renderer lacks that variation), the modules' +0x340, the system's +0x108 callbacks (the game's may move
// DrawPass 7 to 6), then draws when the modules' +0x348, the +0x110 callbacks (gsys_renderer_draw_check), the
// modules' +0x350 and the +0x118 callbacks all pass. The draw is the renderer type's +0x2b8.
//
// The selector names the program (C): the resource's byte table res+8 holds, at index N, the record index of the
// ptcl variation named `_N` (f_8087fec0 0x8087ff10..0x8087ff4c: strtoul of the name after '_'; -1 when absent), and
// vfx_particle_renderer_draw 0x812902e0 binds record res+8[ri+0xac] (none when negative). So selector 0 draws `_0`,
// 1 draws `_1`. The selector comes from the camera block's +0xc0: 0 from vfx_draw_scene_method's w4 = 0 callers
// (pass_water_caller's methods 0xc / 0xd / 0x14 / 0x15), 1 from pass_water_depth_copy (methods 1 / 0x16 / 7 through
// vfx_draw_scene_method and f_80277e30), and [mgr + 0x1404] (kinds 1..3) / [mgr + 0x1408] (kind 4) from
// vfx_draw_view_kind_method 0x8027b740, which pass_water (the depth pass, colour writes off) calls for 0xc / 0xd.
#pragma once

#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// f_8126a0b0 (x = [em+0x88]): the owner's state is ready
inline bool vfx_emitter_owner_ready(const VfxEmitterOwner* o) { return o->state ? (o->state->ready & 1) : false; }

/// vfx_emitter_draw 0x81261320 (em, cmd, emi)
void vfx_emitter_draw(VfxEmitter* em, VfxCmd8 cmd, VfxEmitterInfo& emi, VfxHooks& hooks);

/// The renderer's slot +0x2b8 (r, cmd, ri) by its vtable (types.h RendererVtable)
void vfx_renderer_draw(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks);

}  // namespace hr::port::vfx
