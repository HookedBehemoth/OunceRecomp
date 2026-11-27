// Verified against vfx_particle_renderer_draw 0x812902e0..0x8129052c (phase 2, resource vtable 0x84895858 slot
//   +0x358) and the resource bind dispatch by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind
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

#include "port/vfx/bind_types.h"
#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// vfx_particle_renderer_draw 0x812902e0 (res, cmd, r, ri; the particle resource's +0x358): the bind of one draw.
/// The variation byte res[8 + ri.variation] picks the record (< 0: nothing). In order: the program (and its
/// observers), c13 (when the upload does not fit, nothing more), the blend / depth / polygon state, the system's
/// three textures, the c14 buffers, the resource's texture list, the emitter's +0x288 buffer (copy ri+0xa0 for an
/// emitter of kind 1, else 0), the particle buffer em+0x2e0 (vertex slot only, by the resource's +0x58 record), the
/// vertex state when present, and the primitive's vertex buffers when the record asks for them.
void vfx_particle_renderer_draw(VfxParticleResource* res, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri,
                                VfxHooks& hooks);

/// The resource's slot +0x358 (vfx_renderer_draw_setup 0x805e5ad4): the particle resource is ported, any other is a
/// hook
void vfx_resource_bind(VfxRendererResource* res, VfxCmd8 cmd, VfxRenderer* r, VfxRenderInfo& ri, VfxHooks& hooks);

/// vfx_particle_renderer_inst_draw 0x81291e00 (r, cmd, ri)
void vfx_particle_renderer_inst_draw(VfxRenderer* r, VfxCmd8 cmd, VfxRenderInfo& ri, VfxHooks& hooks);

}  // namespace hr::port::vfx
