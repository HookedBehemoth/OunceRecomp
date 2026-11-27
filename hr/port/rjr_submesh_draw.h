// Verified against 0x8008f840 .. 0x8008f8dc, 0x812c3470 .. 0x812c347c, 0x812c34e0 .. 0x812c34ec, 0x812c3500, 0x8029fef0 .. 0x8029ff8c, 0x83607840 .. 0x836078fc by line on 2026-11-27: 0 deviations fixed
//   No deviation. Tables read from the image: g_83e79c60 {0, 1, 3, 4, 5, 0xa, 0xb, 0xc, 0xd, 0xe}, g_83e7a994 {0, 1, 2}.
// The indexed draw of a submesh range, the leaf of every render_job_record draw path.
//
// Ranges:
//   draw_elements_instanced 0x8008f840..0x8008f8dc (40 instructions): the primitive and index type through the tables
//     f_812c3470 (g_83e79c60) and f_812c34e0 (g_83e7a994), the address through f_812c3500 (ret: the identity), then a
//     tail call of [[g_84ca9c48]] = nvnCommandBufferDrawElementsInstanced. The holder's +0xd0 is the command buffer.
//     The arguments: nvn's baseInstance = arg7 (w7), instanceCount = arg6 (w6) (C: 0x8008f8b4 / 0x8008f8b8).
//   f_8029fef0 0x8029fef0..0x8029ff8c: the submeshes [first, first + count) of a mesh, holder x1 (the whole-mesh path).
//   f_83607840 0x83607840..0x836078fc: the same, holder a1 + 8, returning count / 3 (the list path's second form).
//
// Callers: render_job_record 0x80084de0 (0x800877e4 the list path, 0x80088490 the whole-mesh path, the occluder path
// and the run loop), draw_occlusion_gated, cull_cpu_shapes (hr/port/ccs_submesh_runs.cpp keeps its own hook).
//
// Fields read (owner file + load: the FSHP's LOD mesh, CcsMesh): mesh+0 the submesh table T (8 bytes: w00 the first
// index's byte offset, w04 the index count), mesh+0x10 the index buffer, w[mesh+0x24] the primitive, w[mesh+0x28] the
// index format (log2 of the index size; asr by its low 6 bits), w[mesh+0x30] the base vertex.
//
// The index count of [first, first + count): last.w04 + (((u64)last.w00 - (u64)first.w00) asr fmt), with first =
// T[first] and last = T[first + count - 1] (sbfiz / sxtw: signed indices; 64-bit difference, a 32-bit sum) (C).
//
// Tables (I: read from the data, 0x83e79c60 / 0x83e7a994): primitive {0, 1, 3, 4, 5, 0xa, 0xb, 0xc, 0xd, 0xe} for
// g3d 0..9; index type {0, 1, 2} for 0..2. U: an index past a table (the code reads the next data, no bound).
#pragma once

#include <cstdint>

#include "port/ccs_submesh_runs.h"

namespace hr::port {

/// HOOK nvnCommandBufferDrawElementsInstanced ([[g_84ca9c48]], tail-called at 0x8008f8dc): (cmd, mode, type, count,
/// index address, base vertex, base instance, instance count)
void hook_rjr_nvn_draw_elements_instanced(uint64_t cmd, uint32_t mode, uint32_t type, int32_t count, uint64_t index_address,
                                          int32_t base_vertex, int32_t base_instance, int32_t instance_count);

/// f_812c3470: g3d primitive -> NVN draw primitive (g_83e79c60)
uint32_t rjr_nvn_primitive(uint32_t prim);
/// f_812c34e0: g3d index format -> NVN index type (g_83e7a994)
uint32_t rjr_nvn_index_type(uint32_t fmt);

/// draw_elements_instanced 0x8008f840: cmd = [holder + 0xd0]
void rjr_draw_elements_instanced(uint64_t cmd, uint32_t prim, uint32_t fmt, const uint64_t address[2], int32_t count,
                                 int32_t base_vertex, int32_t instances, int32_t base_instance);

/// The index count of the submeshes [first, first + count) (both forms below)
int32_t rjr_range_index_count(const CcsMesh& mesh, int32_t first, int32_t count, uint32_t* first_offset);

/// f_8029fef0: draws [first, first + count) of mesh with the holder's command buffer cmd
void rjr_mesh_draw(const CcsMesh& mesh, uint64_t cmd, int32_t first, int32_t count, int32_t instances, int32_t base_instance);

/// f_83607840 (x0 not read): the same with cmd = a1's (+8 +0xd0); returns the index count / 3 (signed)
int32_t rjr_mesh_draw_tris(const CcsMesh& mesh, uint64_t cmd, int32_t first, int32_t count, int32_t instances,
                           int32_t base_instance);

/// The triangle count the job adds for an index count (0x800877e8: smull 0x55555556, + the sign bit)
inline int32_t rjr_div3(int32_t n) {
    const int64_t p = (int64_t)n * 0x55555556LL;
    return (int32_t)((uint64_t)p >> 32) + (int32_t)((uint64_t)p >> 63);
}

}  // namespace hr::port
