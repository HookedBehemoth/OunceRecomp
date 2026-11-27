// Verified against 0x802fd360..0x802fd730 by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind
// The particle renderer's program and fixed-function state binds: span 0x802fd360..0x802fd730 (the emitter getters
// f_802fd360 / f_802fd630 / f_802fd640, vfx_render_state_bind f_802fd650, vfx_renderer_program_bind f_802fd6a0).
// Likely original unit: the game's Vfx3 renderer glue (each has 6 callers, the renderer resources' +0x358) (I).
//
// What they do (C): the program bind binds the variation's shader with every g3d stage (0x1ff), then lets the
// renderer's sub-modules (+0x518 -> +0x358) and the system's program callbacks (list +0xcd0) see it; the state bind
// binds the resource's blend, depth / stencil and polygon / multisample objects in that order.
#pragma once

#include <cstdint>

#include "port/vfx/bind_types.h"
#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// f_802fd360 (em): em + 0x2e0, the particle buffer
inline const VfxEmitterBuffer* vfx_emitter_particle_buffer(const VfxEmitter* em) {
    return reinterpret_cast<const VfxEmitterBuffer*>(reinterpret_cast<const uint8_t*>(em) + 0x2e0);
}
/// f_802fd630 (em): em + 0x288
inline const VfxEmitterBuffer* vfx_emitter_buffer_288(const VfxEmitter* em) {
    return reinterpret_cast<const VfxEmitterBuffer*>(reinterpret_cast<const uint8_t*>(em) + 0x288);
}
/// f_802fd640 (em): w em+0x20 == 1 (the emitter kind 1: its +0x288 copy follows the render info's +0xa0)
inline bool vfx_emitter_kind_1(const VfxEmitter* em) { return em->kind == 1; }

/// f_802fd650 (cmd, ri unused, blend, depth, raster): gfx_bind_blend_state, gfx_bind_depth_state,
/// gfx_bind_polygon_state (tail call)
void vfx_render_state_bind(VfxCmd8 cmd, const VfxBlendStateObject* blend, const VfxDepthStateObject* depth,
                           const VfxRasterStateObject* raster, VfxBindHooks& hooks);

/// f_802fd6a0 (cmd, r, shader, ri): gfx_bind_program(cmd, shader, 0x1ff); the renderer's slot +0x518 (every renderer
/// vtable: f_81252c80, the modules' +0x358) with (r, cmd, r, shader, ri); then, when the system's list +0xcd0 is not
/// empty (f_812ac800), its +0x120 / +0x128 callbacks (f_812ad9e0, tail call)
void vfx_renderer_program_bind(VfxCmd8 cmd, VfxRenderer* r, const VfxGfxShader* shader, VfxRenderInfo& ri,
                               VfxHooks& hooks);

}  // namespace hr::port::vfx
