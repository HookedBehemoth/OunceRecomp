// Verified against vfx_mesh_bind_vertex_buffer 0x812aaa90..0x812aaacc (phase 2, slot +0x78) by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind
// Verified against vfx_mesh_draw_instanced 0x812aaad0..0x812aab04 (vtable 0x848989f8 slot +0x80, image.bin) by line on 2026-11-27: 0 deviations fixed
// The static mesh primitive's instanced draw: span 0x812aaad0..0x812aab04 (vfx_mesh_draw_instanced, vtable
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

/// f_812aaa90 (mesh, cmd, index; slot +0x78): when index >= 0, sub_count >= 1 and index < the vertex buffer count
/// [+0x28], binds the mesh's vertex buffer record [+0x20] + index * 0x20 at stream `index` (gfx_bind_vertex_buffer)
void vfx_mesh_bind_vertex_buffer(VfxPrimitive* m, VfxCmd8 cmd, int32_t index, VfxBindHooks& hooks);

/// A primitive's slot +0x78 (prim, cmd, buffer, &mi): the static mesh is ported, any other primitive type is a hook
void vfx_primitive_bind_vertex_buffer(VfxPrimitive* p, VfxCmd8 cmd, uint32_t buffer, VfxMeshInfo& mi,
                                      VfxHooks& hooks);

/// A primitive's slot +0x80: the static mesh is ported, any other primitive type is a hook
void vfx_primitive_draw(VfxPrimitive* p, VfxCmd8 cmd, int32_t instances, int32_t base_instance, VfxMeshInfo& mi,
                        VfxHooks& hooks);

}  // namespace hr::port::vfx
