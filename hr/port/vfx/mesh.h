// UNVERIFIED: written from the listings on 2026-11-27, not yet checked by line or run against the image.
// The static mesh primitive's instanced draw: span 0x812aaad0..0x812aab2c (vfx_mesh_draw_instanced, vtable
// 0x848989f8 slot +0x80). Likely original unit: nn::vfx3 primitive (I).
//
// What decides the draw (C): one indexed triangle draw of the mesh's index buffer when its sub-count (+0x8) is at
// least 1; the caller gives the instance count and base instance (a particle renderer's live particles).
#pragma once

#include "port/vfx/hooks.h"
#include "port/vfx/types.h"

namespace hr::port::vfx {

/// vfx_mesh_draw_instanced 0x812aaad0 (mesh, cmd, instances, base, mesh info)
void vfx_mesh_draw_instanced(VfxPrimitive* m, VfxCmd8 cmd, int32_t instances, int32_t base_instance, VfxMeshInfo& mi,
                             VfxHooks& hooks);

/// A primitive's slot +0x80: the static mesh is ported, any other primitive type is a hook
void vfx_primitive_draw(VfxPrimitive* p, VfxCmd8 cmd, int32_t instances, int32_t base_instance, VfxMeshInfo& mi,
                        VfxHooks& hooks);

}  // namespace hr::port::vfx
