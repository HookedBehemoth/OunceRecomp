// The shape entry's meshes and submesh runs as cull_cpu_shapes' region E2, its submesh leaves (cull_submesh_next_visible,
// the submesh runs) and render_job_record's draw paths read them (hr/port/render/cull_cpu_shapes.h,
// hr/port/render/job_record.h; draw/types.h names them for the draw side). Moved out of cull_cpu_shapes_types.h so the
// draw side can include them without the cull's model types.
#pragma once

#include <cstdint>

#include "port/cull/frustum_aabb.h"
#include "port/cull/occluder_sphere.h"

namespace hr::port::render {


/// A submesh of a LOD mesh (8 bytes)
struct MeshSubmesh {
    uint32_t index_offset = 0;   // +0x00: the first index's byte offset into the index buffer
    int32_t index_count = 0;     // +0x04: the index count; bit 31 set: no occluder test (0x800a097c)
};

/// A LOD mesh of the FSHP
struct ShapeLodMesh {
    const MeshSubmesh* submeshes = nullptr;   // +0x00
    const void* index_buffer = nullptr;       // +0x10: the index buffer (f_8002a5f0's object: its address through
                                              // [g_84ca9c40])
    uint32_t primitive = 0;                   // +0x24
    uint32_t index_format = 0;                // +0x28: its low 6 bits: log2 of the index size
    uint32_t base_vertex = 0;                 // +0x30
    uint16_t submesh_count = 0;               // +0x34
};

/// The shape's FSHP
struct ShapeFshp {
    const ShapeLodMesh* lod_meshes = nullptr;   // +0x18
    uint8_t lod_count = 0;                      // +0x5b
};

/// A shape entry (0x70 bytes) as the culls read it
struct ShapeCullEntry {
    const ShapeFshp* fshp = nullptr;             // +0x00
    const float* world_sphere = nullptr;         // +0x38: centre +0..+8, radius +0x10 (shape_sphere_world_update)
    const cull::CullBox* world_boxes = nullptr;  // +0x40: per LOD, per submesh (submesh_boxes_world_update)
};

/// cull_submesh_next_visible's cursor (5 words)
struct SubmeshCursor {
    int32_t next = 0;     // +0x00: the next submesh to test
    int32_t unk_04 = -1;  // +0x04: not read
    int32_t start = 0;    // +0x08: the run's first submesh
    int32_t count = 0;    // +0x0c: the run's length
    int32_t unk_10 = 0;   // +0x10: not read
};

/// The view's occluder as the submesh test reads it (O = [V+0x818])
struct SubmeshOccluder : cull::Occluder {
    float view_rows[3][4] = {};   // +0x328..+0x357: the view rows (x, y, z); row r = (R0, R1, R2, t)
    uint8_t corner_points = 0;    // +0x6df: 1: the box's 8 corners through cull_occluder_rect_points; else the inline
                                  // rectangle
};

/// A run of visible submeshes (6 bytes); a {0, 0, 0} entry ends the list
struct SubmeshRange {
    uint16_t first = 0;   // +0x00
    uint16_t count = 0;   // +0x02
    uint16_t lod = 0;     // +0x04
};

/// An item's per-view run list (L = [SI+0x78] + 0x18·view)
struct ItemSubmeshRuns {
    SubmeshRange* runs = nullptr;   // +0x00: written up to its end entry (U: its capacity); null: draw directly
    uint8_t lod = 0;                // +0x10: the LOD the list is for; kCulledLod: culled for the view
    uint8_t flags = 0;              // +0x11: see SubmeshRunsFlag
    static constexpr uint8_t kCulledLod = 0xff;
};
namespace SubmeshRunsFlag {
constexpr int kBuildBit = 0;   // build the list (else the item is only marked culled, 0x800a0700)
}  // namespace SubmeshRunsFlag

/// Hook: f_8002a5f0 (x0 = [g_84ca9c40], the index buffer ShapeLodMesh::index_buffer): the buffer's GPU address into
/// out (out[0] the address)
void index_buffer_address(const void* buffer, uint64_t out[2]);

}  // namespace hr::port::render
