// UNVERIFIED: written from the listings on 2026-11-27, not yet checked by line or run against the image.
// One emitter's draw: span 0x81261320..0x812615b4 (vfx_emitter_draw); f_8126a0b0 (the emitter owner's ready bit) is
// inline here. Likely original unit: nn::vfx3::Emitter (I).
//
// What decides the draws (C): an emitter of an owner-gated set needs its owner ([+0x88]) present and ready. Each of
// its renderers in order gets the render info with its DrawPass (+0x10) and the variation selector (CB+0xc0, 0 when
// the renderer lacks that variation), the modules' +0x340, the system's +0x108 callbacks (the game's may move
// DrawPass 7 to 6), then draws when the modules' +0x348, the +0x110 callbacks (gsys_renderer_draw_check), the
// modules' +0x350 and the +0x118 callbacks all pass. The draw is the renderer type's +0x2b8.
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
