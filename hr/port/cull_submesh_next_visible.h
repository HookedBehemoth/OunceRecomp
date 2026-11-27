// Verified against 0x800a8120 .. 0x800a83e4 by line on 2026-11-27: 0 deviations fixed, 1 listed
//   Bitwise against the image's code under qemu-aarch64 (300000 cases: cursors negative, past n, near INT_MAX; LODs
//   past the count): work/re-scratch/p2/verify/ccs_shapes/ (arm2.c, host2.cpp).
//   Listed: c.next == INT_MAX at entry: the engine's next + 1 wraps to INT_MIN < n and the extension loop reads box
//   INT_MIN (out of bounds); the port stores the wrapped next and count = 1 and returns 0.
// The next run of visible submeshes: cull_submesh_next_visible(entry, c, V, L), 0x800a8120..0x800a83e4
// (170 instructions). docs/graphics/shadows.md "Recipe: per-submesh selection", step 5, is the prose.
//
// From c.next (c+0): c.start (c+8) = c.next, then the first submesh j >= c.start of LOD L whose world box passes V
// (the test of cull_frustum_aabb, hr/port/cull_frustum_aabb.h; c.start is stored at each culled one). With one found:
// c.next = j + 1, then extended while c.next < n(L) and that box passes (c.next++); c.count (c+0xc) = c.next − j;
// returns 1. With none: c.next = n(L) + 1, c.count = 1, returns 0. With c.next >= n(L) at entry: c.next + 1, c.count = 1,
// returns 0. L >= b[S+0x5b] returns 0 and writes nothing. c+4 is not read.
//
// Callers: 17 bl sites (render_job_record 0x80084de0's run loop, draw_occlusion_helper, draw_state_polygon,
// draw_occlusion_gated, f_836063a0, cull_cpu_shapes 0x800a1ad8 / 0x800a2bc4 / 0x800a2c0c: hr/port/ccs_submesh_runs.cpp).
//
// Fields read (owner: the model's shape entry and its bfres FSHP; the boxes: submesh_boxes_world_update 0x800acd20):
//   entry+0x00 S (the FSHP), entry+0x40 the world boxes (0x20 bytes each; LOD L's at base(L) = n(0) + .. + n(L − 1))
//   b[S+0x5b] the LOD count (compared signed with L), S+0x18 the LOD meshes (0x38 bytes each), h[mesh+0x34] n (the
//   submesh count). V: hr/port/cull_frustum_aabb.h.
#pragma once

#include <cstdint>

#include "port/cull_frustum_aabb.h"

namespace hr::port {

/// The LOD mesh's submesh table entry (8 bytes; [mesh+0])
struct CcsSubmesh {
    uint32_t w00 = 0;   // the first index's byte offset into the index buffer
    int32_t w04 = 0;    // the index count (cull_cpu_shapes 0x800a097c also tests its bit 31: skip the occluder test)
};

/// A LOD mesh (0x38 bytes; [S+0x18] + 0x38·L)
struct CcsMesh {
    const CcsSubmesh* q00 = nullptr;   // the submesh table
    const void* q10 = nullptr;         // the index buffer (f_8002a5f0's object: its address through [g_84ca9c40])
    uint32_t w24 = 0;                  // the primitive
    uint32_t w28 = 0;                  // the index format (its low 6 bits: log2 of the index size)
    uint32_t w30 = 0;                  // the base vertex
    uint16_t h34 = 0;                  // the submesh count n
};

/// S, the shape's bfres FSHP (file)
struct CcsFshp {
    const CcsMesh* q18 = nullptr;      // the LOD meshes
    uint8_t b5b = 0;                   // the LOD count
};

/// The model's shape entry ([model+0x100] + 0x70·h[item+0x18]; port: the model's matrices and boxes)
struct CcsShapeEntry {
    const CcsFshp* q00 = nullptr;
    const float* q38 = nullptr;        // the world sphere record: centre +0..+8, radius +0x10 (shape_sphere_world_update)
    const CullBox* q40 = nullptr;      // the world boxes (submesh_boxes_world_update)
};

/// The cursor c (cull_cpu_shapes: sp+0x8c0, 0x14 bytes; initialised {0, −1, 0, 0, 0})
struct CullSubmeshCursor {
    int32_t w00 = 0;    // next
    int32_t w04 = -1;   // not read
    int32_t w08 = 0;    // start
    int32_t w0c = 0;    // count
    int32_t w10 = 0;
};

/// cull_submesh_next_visible: 1 with a run in c (start, count)
bool cull_submesh_next_visible(const CcsShapeEntry& entry, CullSubmeshCursor& c, const CullVolume& v, int32_t lod);

}  // namespace hr::port
