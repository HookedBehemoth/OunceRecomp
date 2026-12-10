#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"

// The view's depths after its depth is drawn: the linear depths of its sizes, the raw ones

namespace gsys {

/// The half (isQuarter: the quarter) size, those of its depths the mask has; those not made yet are allocated (pass_nld_level)
GUEST_REPLACE(pass_nld_level) void DrawReducedDepth(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, u32 mask, bool usesSecondSampler, bool isQuarter,
                      bool fromLinear);
/// The sizes the view's entry asks for (pass_nld_levels)
GUEST_REPLACE(pass_nld_levels) void DrawLinearDepths(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot);

}  // namespace gsys
