#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

// The smaller target some translucent things are drawn to. They are then drawn over the scene's color. The quarter target is
// drawn over the reduced one

/// The reduced target is made and drawn to; false: the view has none (reduced_target_begin). hasQuarter: for the passes that
/// also have the quarter target
bool BeginReducedTarget(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, bool hasQuarter);
/// It is drawn over the scene's color and given back (reduced_target_end)
void EndReducedTarget(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot);

/// The same for the quarter target, while the reduced one exists
bool BeginQuarterTarget(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot);
void EndQuarterTarget(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot);

}  // namespace gsys
