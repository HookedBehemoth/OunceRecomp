// Verified against vfx_mesh_bind_vertex_buffer 0x812aaa90..0x812aaacc and the +0x78 dispatch (phase 2) by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind
// Verified against vfx_mesh_draw_instanced 0x812aaad0..0x812aab04 by line on 2026-11-27: 0 deviations fixed
// Sections (see mesh.h for the unit):
//   vfx_mesh_draw_instanced 0x812aaad0..0x812aab04
#include "port/vfx/mesh.h"

#include "port/vfx/vertex_bind.h"

namespace hr::port::vfx {

void vfx_mesh_draw_instanced(VfxPrimitive* m, VfxCmd8 cmd, int32_t instances, int32_t base_instance,
                             VfxMeshInfo& /*mi: x4 is overwritten, unread*/, VfxHooks& hooks) {
    if (m->sub_count < 1) return;
    hooks.draw_elements_instanced(cmd, 3, 2, reinterpret_cast<const uint8_t*>(m) + 0x10, m->index_count, 0, instances,
                                  base_instance);
}

// f_812aaa90: tbnz w2, #31; cmp w8 [+8], #1, ccmp w2, w9 [+0x28], #0, ge, b.ge (signed); the record [+0x20] +
// (uint32)index * 0x20, its +0x10 word the size (zero-extended), x3 = sxtw [rec+0x14] unread by the bind
void vfx_mesh_bind_vertex_buffer(VfxPrimitive* m, VfxCmd8 cmd, int32_t index, VfxBindHooks& hooks) {
    if (index < 0) return;
    if (!(m->sub_count >= 1 && index < load<int32_t>(m, 0x28))) return;
    const uint8_t* rec = load<const uint8_t*>(m, 0x20) + ((uint64_t)(uint32_t)index << 5);
    const VfxBufferRange range{load<uint64_t>(rec, 0), load<uint64_t>(rec, 8)};
    gfx_bind_vertex_buffer(cmd, index, range, load<uint32_t>(rec, 0x10), hooks);
}

void vfx_primitive_bind_vertex_buffer(VfxPrimitive* p, VfxCmd8 cmd, uint32_t buffer, VfxMeshInfo& mi,
                                      VfxHooks& hooks) {
    if (p->vtable == kMeshPrimitiveVtable) vfx_mesh_bind_vertex_buffer(p, cmd, (int32_t)buffer, hooks);
    else hooks.primitive_bind_vertex_buffer(p, cmd, buffer, mi);
}

void vfx_primitive_draw(VfxPrimitive* p, VfxCmd8 cmd, int32_t instances, int32_t base_instance, VfxMeshInfo& mi,
                        VfxHooks& hooks) {
    if (p->vtable == kMeshPrimitiveVtable) vfx_mesh_draw_instanced(p, cmd, instances, base_instance, mi, hooks);
    else hooks.primitive_draw(p, cmd, instances, base_instance, mi);
}

}  // namespace hr::port::vfx
