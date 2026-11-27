// Verified against 0x835c3140..0x835c31d4 by line on 2026-11-27: 0 deviations fixed
//
// Translation unit: 0x835c3140..0x835c31d4, one function (37 instructions) with no ported neighbour (cull/model_sphere
// 0x835c1d10..0x835c2668 lies 0xad8 before it, not adjacent). Likely original unit (I): the draw context of the
// engine's render job recorder (the same sequence render_job_record runs inline at 0x80087578 / 0x800882cc, and
// draw_occlusion_gated_b's first_instance_setup, render/occlusion_gated_draw.cpp).
//
// context_geometry_mode_set: the shape's geometry processing mode set on the job's command buffer when it differs from
// the one last set (DrawContext::geometry_mode), and the context's kGeometryMode1 flag kept equal to "the mode is
// GeometryMode::kMode1". Every instance loop (render/instance_drawers.h) calls it before the first drawn instance's
// material. 252 callers.
#pragma once

#include "port/render/job_record.h"

namespace hr::port::render {

/// f_835c3140 (ctx, shape): true when the mode changed (the callers ignore it)
bool context_geometry_mode_set(DrawContext& ctx, const ShapeResource& shape);

}  // namespace hr::port::render
