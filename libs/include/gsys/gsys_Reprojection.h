#pragma once

#include "agl/agl_DepthBufferDraw.h"
#include "gsys/gsys_ColorCopy.h"

namespace gsys {

/// The last frame's textures of the view, each moved to where this frame's camera sees it (pass_depth_buffer)
void DrawReprojection(ColorCopyPass::SampledViews& views, agl::DrawHolder& holder, u32 viewSlot, agl::DepthBufferDraw& depth);

}  // namespace gsys
