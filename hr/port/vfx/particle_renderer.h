// Verified against vfx_particle_renderer_inst_draw 0x81291e00..0x812920e0 (with f_812616e0, f_805ea950, f_802fd640) by line on 2026-11-27: 0 deviations fixed
// The Vfx2ParticleRenderer instance's draw: span 0x81291e00..0x812920e0 (vfx_particle_renderer_inst_draw, vtable
// 0x84895c20 slot +0x2b8). Likely original unit: nn::vfx3::ParticleRenderer (I).
//
// What decides the draws (C): nothing when the emitter has no live particles (+0xd0) or the set-up refuses
// (vfx_renderer_draw_setup: the DrawPass bit). The primitive is the first module's +0x370 override, else the
// renderer's own (+0x1f8). Unsorted: one instanced draw of n = +0x378(live count) instances, the primitive's (when
// present and its ready word [[r+0x1f0]] is set) or a 4-vertex quad strip. Sorted ([[r+0x218]] != 0): the engine's
// particle sort (hook) writes the order, then one draw per sorted particle of n = +0x378(1) instances at base
// index * n. Afterwards the modules' +0x368 and the system's +0x148 callbacks.
#pragma once

#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// vfx_particle_renderer_inst_draw 0x81291e00 (r, cmd, ri)
void vfx_particle_renderer_inst_draw(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks);

}  // namespace hr::port::vfx
