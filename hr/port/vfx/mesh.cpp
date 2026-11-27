// Verified against vfx_mesh_draw_instanced 0x812aaad0..0x812aab04 by line on 2026-11-27: 0 deviations fixed
// Sections (see mesh.h for the unit):
//   vfx_mesh_draw_instanced 0x812aaad0..0x812aab04
#include "port/vfx/mesh.h"

namespace hr::port::vfx {

void vfx_mesh_draw_instanced(VfxPrimitive* m, VfxCmd8 cmd, int32_t instances, int32_t base_instance,
                             VfxMeshInfo& /*mi: x4 is overwritten, unread*/, VfxHooks& hooks) {
    if (m->sub_count < 1) return;
    hooks.draw_elements_instanced(cmd, 3, 2, reinterpret_cast<const uint8_t*>(m) + 0x10, m->index_count, 0, instances,
                                  base_instance);
}

void vfx_primitive_draw(VfxPrimitive* p, VfxCmd8 cmd, int32_t instances, int32_t base_instance, VfxMeshInfo& mi,
                        VfxHooks& hooks) {
    if (p->vtable == kMeshPrimitiveVtable) vfx_mesh_draw_instanced(p, cmd, instances, base_instance, mi, hooks);
    else hooks.primitive_draw(p, cmd, instances, base_instance, mi);
}

}  // namespace hr::port::vfx
