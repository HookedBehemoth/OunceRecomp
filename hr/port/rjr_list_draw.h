// Verified against 0x80087740 .. 0x8008780c, 0x80088610 .. 0x800886c4, 0x80088640 .. 0x80088654 by line on 2026-11-27: 0 deviations fixed
//   No deviation.
// render_job_record's list path: the item's per-view submesh runs for its LOD, drawn one draw per run.
//
// Ranges: render_job_record 0x80087740..0x8008780c (the runs alone), 0x80088610..0x800886c4 (with a second run list:
// their intersection in the per-core scratch), 0x80088640 / 0x80088650 (nothing drawn: 0 triangles).
//
// Callers: rjr_draw_path (0x8008773c: w9 bit 1, Lr = [SI+0x78] + 0x18·ctx+0x38 non-null, L == sb[Lr+0x10]).
//
// Fields read:
//   Lr+0 the runs, Lr+8 the second list (owner port: cull_cpu_shapes' runs, hr/port/ccs_submesh_runs.cpp; Lr+8's
//     writer U);
//   S = [SR+8]: S+0x18 the LOD meshes (0x38 each), b[S+0x5b] the LOD count (file + load);
//   ctx+0x168 the scratch, w[ctx+0x170] its size in bytes (game logic: the job's per-core scratch, U);
//   the mesh fields of hr/port/rjr_submesh_draw.h.
//
// Each run {h00 first, h02 count, h04 LOD}: draws the submeshes [h00, h00 + h02) of the mesh S.q18[h04], instances
// 1, base instance 1, and adds the index count / 3. The walk ends at the first run with count 0 (C: 0x8008775c,
// 0x80087808; the second form 0x8008867c, 0x800886c0). With a second list: n = f_835b4c50(b[S+0x5b],
// meshes[L].h34); when (int64)n·6 > (u64)w[ctx+0x170] nothing is drawn (C: 0x80088638 b.ls).
#pragma once

#include <cstdint>

#include "port/rjr_types.h"

namespace hr::port {

/// The list path: returns the triangles drawn (w22). L = the record's LOD.
int32_t rjr_list_draw(const RjrCtx& ctx, const RjrSubmeshList& lr, const RjrShapeRes& sr, uint32_t L);

}  // namespace hr::port
