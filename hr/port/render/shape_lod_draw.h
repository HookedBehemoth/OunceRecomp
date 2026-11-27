// Verified against 0x8359f530..0x8359f5a0 by line on 2026-11-27: 0 deviations fixed
//
// Translation unit: 0x8359f530..0x8359f5a0, one function (28 instructions) with no ported neighbour. Likely original
// unit (I): the shape resource's draw helpers (the instanced shape item's; render_job_record's whole-mesh path runs the
// same three cases inline, render/job_record.cpp draw_whole_mesh).
//
// shape_lod_draw: one draw of a shape resource's whole LOD by its mesh kind: the indexed LOD mesh (all its submeshes,
// `instances` instances, base instance 0), or the mesh tasks (the task count, or its groups of 32); any other kind draws
// nothing. The instance loops (render/instance_drawers.h) call it with 1 instance per drawn instance; 66 callers.
#pragma once

#include <cstdint>

#include "port/render/job_record.h"

namespace hr::port::render {

/// f_8359f530 (shape, job, lod, instances)
void shape_lod_draw(const ShapeResource& shape, const JobHolder* job, int32_t lod, int32_t instances);

}  // namespace hr::port::render
