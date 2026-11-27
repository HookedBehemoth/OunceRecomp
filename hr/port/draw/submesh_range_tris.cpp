// draw_mesh_submesh_range_tris 0x83607840 (the whole span 0x83607840..0x836078fc); the overview is in
// draw/submesh_range_tris.h.
#include "port/draw/submesh_range_tris.h"

#include "port/draw/submesh_range.h"
#include "port/render/job_record.h"

namespace hr::port::draw {

int32_t draw_mesh_submesh_range_tris(const LodMesh& mesh, uint64_t cmd, int32_t first, int32_t count, int32_t instances,
                                     int32_t base_instance) {
    uint32_t offset = 0;
    const int32_t n = submesh_range_index_count_inline(mesh, first, count, &offset);
    uint64_t address[2] = {0, 0};
    render::index_buffer_address(mesh.index_buffer, address);                        // f_8002a5f0 (0x836078a0)
    address[0] = address[0] + offset;
    render::draw_elements_instanced_inline(cmd, mesh.primitive, mesh.index_format, address, n, (int32_t)mesh.base_vertex, instances,
                                           base_instance);             // bl draw_elements_instanced (0x836078cc)
    return triangles_from_indices(n);                                  // 0x836078d0
}

}  // namespace hr::port::draw
