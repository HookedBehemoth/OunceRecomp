// Verified against 0x8029fef0 .. 0x8029ff8c by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/rjr_submesh_draw.{h,cpp}; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//
// Translation unit: 0x8029fef0..0x8029ff8c, one function (43 instructions) with no ported neighbour. Likely original
// unit (I): a mesh-drawing helper of g3d's shape (it takes a LOD mesh of the FSHP).
//
// draw_mesh_submesh_range: one indexed draw of the submeshes [first, first + count) of a LOD mesh. It computes the
// range's index count from the submesh table (the inline sequence below, which every render_job_record draw path
// repeats), takes the index buffer's GPU address (f_8002a5f0) plus the first submesh's byte offset, and calls
// draw_elements_instanced (bl at 0x8029ff7c). render_job_record's whole-mesh path calls it (0x80088490).
//
// The index count of [first, first + count): last.index_count + ((u64)last.offset − (u64)first.offset) asr format,
// with first = T[first] and last = T[first + count − 1] (sbfiz / sxtw: signed indices; a 64-bit difference, a 32-bit
// sum). Fields read (owner file + load: the FSHP's LOD mesh): mesh+0 T, +0x10 the index buffer, +0x24 the primitive,
// +0x28 the index format (log2 of the index size; asr by its low 6 bits), +0x30 the base vertex.
#pragma once

#include <cstdint>

#include "port/draw/types.h"

namespace hr::port::draw {

/// The index count of the submeshes [first, first + count) and the first one's byte offset (*first_offset). The
/// engine has no function for it: the draw paths repeat the sequence inline. Header-inline so draw_mesh_submesh_range
/// and draw_mesh_submesh_range_tris compile it in place, as the literal form did.
inline int32_t submesh_range_index_count_inline(const LodMesh& mesh, int32_t first, int32_t count, uint32_t* first_offset) {
    const Submesh* table = mesh.submeshes;
    const uint32_t offset = table[(int64_t)first].index_offset;                          // sbfiz x9, x2
    const Submesh& last = table[(int64_t)(int32_t)(first + count) - 1];         // add w10; sxtw #3; [x10 - 8]
    const int64_t span = (int64_t)((uint64_t)last.index_offset - (uint64_t)offset) >> (mesh.index_format & 63);   // sub x8; asr
    *first_offset = offset;
    return (int32_t)((uint32_t)last.index_count + (uint32_t)span);                      // add w4, w24, w25
}

/// The same, out of line (render_job_record's view-list path calls it: render/job_record.cpp)
int32_t submesh_range_index_count(const LodMesh& mesh, int32_t first, int32_t count, uint32_t* first_offset);

/// draw_mesh_submesh_range 0x8029fef0: draws [first, first + count) of mesh with the command buffer cmd
void draw_mesh_submesh_range(const LodMesh& mesh, uint64_t cmd, int32_t first, int32_t count, int32_t instances,
                             int32_t base_instance);

}  // namespace hr::port::draw
