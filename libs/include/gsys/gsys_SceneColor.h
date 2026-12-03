#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

/// The target the picture is drawn to before the anti-aliasing (pass_aa_color)
void BeginAntiAliasingColor(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot);
/// It becomes what the passes read (aa_color_end)
void EndAntiAliasingColor(RenderPassConfig& config, u32 viewSlot);
/// The scene's color copied at half size, kind 0: at the size of the view (pass_half_color)
void DrawHalfColor(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, u32 kind);

}  // namespace gsys
