// draw_mesh_submesh_range 0x8029fef0 (the whole span 0x8029fef0..0x8029ff8c) and the range's index count; the
// overview is in draw/submesh_range.h.
#include "port/draw/submesh_range.h"

#include "port/render/job_record.h"

namespace hr::port::draw {

int32_t submesh_range_index_count(const LodMesh& mesh, int32_t first, int32_t count, uint32_t* first_offset) {
    return submesh_range_index_count_inline(mesh, first, count, first_offset);
}

void draw_mesh_submesh_range(const LodMesh& mesh, uint64_t cmd, int32_t first, int32_t count, int32_t instances,
                             int32_t base_instance) {
    uint32_t offset = 0;
    const int32_t n = submesh_range_index_count_inline(mesh, first, count, &offset);
    uint64_t address[2] = {0, 0};                                      // 0x8029ff44
    render::index_buffer_address(mesh.index_buffer, address);                        // f_8002a5f0
    address[0] = address[0] + offset;                                  // 0x8029ff70 (u32 offset, zero-extended)
    render::draw_elements_instanced_inline(cmd, mesh.primitive, mesh.index_format, address, n, (int32_t)mesh.base_vertex, instances,
                                           base_instance);             // bl draw_elements_instanced (0x8029ff7c)
}

}  // namespace hr::port::draw
