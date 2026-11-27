// Verified against 0x83607840 .. 0x836078fc by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/rjr_submesh_draw.{h,cpp}; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//
// Translation unit: 0x83607840..0x836078fc, one function (48 instructions). Its neighbours are the occlusion gating
// functions (occl_gating_b 0x83607730, occl_gating_c 0x83607e80, occl_gating_a 0x83607fc0), which are hooks, not
// ports. Likely original unit (I): the occlusion-gated draw helpers (draw_occlusion_gated's unit).
//
// draw_mesh_submesh_range_tris: draw_mesh_submesh_range's twin that takes the command holder (cmd = the job's, a1 + 8
// with its +0xd0) and returns the triangles drawn (the index count / 3). render_job_record calls it from the view-list
// path with a second run list (0x800886b4); its run loop and occluder path inline the same sequence (the C++ calls this
// function there: the code is the same instructions). Its x0 is not read.
#pragma once

#include <cstdint>

#include "port/draw/types.h"

namespace hr::port::draw {

/// draw_mesh_submesh_range_tris 0x83607840: draws [first, first + count) of mesh; returns the index count / 3 (signed)
int32_t draw_mesh_submesh_range_tris(const LodMesh& mesh, uint64_t cmd, int32_t first, int32_t count, int32_t instances,
                                     int32_t base_instance);

}  // namespace hr::port::draw
