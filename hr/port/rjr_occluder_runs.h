// UNVERIFIED: not yet verified line by line
// render_job_record's occluder path: the LOD's submeshes tested one by one against the view's cull volume and the
// occluder, the visible ones drawn as runs.
//
// Ranges: render_job_record 0x80087dd4..0x80087e10 (the view, the entry, the mesh), 0x80087e14..0x800881b0 (the box
// base, the first test), 0x800881b0..0x80088258 (the draw of a run, the loop), the run's extension 0x80088a38..
// 0x80088b48 with its occluder test 0x80088a80..0x800890d0, its exits 0x800890d4..0x800890e0, 0x800893b0, and the
// prefetches 0x800889fc / 0x80089484 (no effect on the result).
//
// Callers: rjr_draw_path (0x80087dc4: w9 bit 7 and ctx+0xe8 non-null; with bit 1 the list did not match).
//
// Fields read:
//   the view V = [P+0x18] + 0x480·b[ctx+0x63] (unclamped; 0xff is not tested here, U): its cull volume V+0x2f0
//     (game logic: the view's camera, hr/port/cull_frustum_aabb.h);
//   the occluder O = ctx+0xe8 (= [V+0x2d0] at the job's start, 0x80085724..) with the test of
//     hr/port/ccs_submesh_runs.h ccs_submesh_occluded (the same instructions, C: compared block by block);
//   w[ctx+0x54] the index-count threshold (w[V+0x2e8]): a submesh with count < it (signed) skips the occluder test;
//   the entry [[SI+8]+0x100] + 0x70·h[SI+0x18]: +0 S, +0x40 the boxes (32 bytes each, the LODs' in order);
//   S+0x18 the LOD meshes: h34 the submesh count, +0 T (w04 the index count).
//
// The walk (C): i = 0; while i < n: box i outside the volume, or (T[i].w04 >= thr and occluded): i + 1. Else the run
// extends with j = i + 1 while j < n, box j inside, and (T[j].w04 < thr or not occluded); [i, j) is drawn
// (instances 1, base instance 1, index count / 3 added) and i = j + 1 (j failed or j = n).
#pragma once

#include <cstdint>

#include "port/rjr_types.h"

namespace hr::port {

/// The occluder path; returns the triangles drawn (w22). entry = the item's shape entry, L = the record's LOD.
int32_t rjr_occluder_runs(const RjrCtx& ctx, const CullVolume& volume, const CcsShapeEntry& entry, uint32_t L);

}  // namespace hr::port
