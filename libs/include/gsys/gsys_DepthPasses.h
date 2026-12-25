#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"

// The view's depths after its depth is drawn: the linear depths of its sizes, the raw ones

namespace gsys {

struct RmViewRecord;

/// Where in the frame DrawLinearDepthSteps is called, which says what it makes
enum class LinearDepthPoint : s32 {
    Early = 0,         // before the colour passes: the full size's linear depth allocated and cleared to 1.0
    Full = 1,          // the full size's, unless it was made in the frame
    Sizes = 2,         // the full, half and quarter sizes', those not made yet
    RawHalf = 3,       // the half size's raw depth, unless it was made
    Rest = 4,          // the sizes the entry asks for that were not made yet (the others' targets are kept)
    All = 5,           // all the sizes the entry asks for, made again
};

/// The half (isQuarter: the quarter) size, those of its depths the mask has; those not made yet are allocated (pass_nld_level)
GUEST_REPLACE(pass_nld_level) void DrawReducedDepth(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, DepthSizeFlag mask, bool usesSecondSampler, bool isQuarter,
                      bool fromLinear);
/// The sizes the view's entry asks for (pass_nld_levels)
GUEST_REPLACE(pass_nld_levels) void DrawLinearDepths(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot);
/// The view's depths the point asks for, and the view's texture table slots of the full and half linear depth set to
/// them (linear_depth_steps)
GUEST_REPLACE(linear_depth_steps) void DrawLinearDepthSteps(RenderPipelineDeferred& deferred, agl::DrawHolder& holder,
                                                           LinearDepthPoint point, RmViewRecord& view);

}  // namespace gsys
