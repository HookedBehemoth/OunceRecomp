#pragma once

#include "gsys/gsys_ColorCopy.h"

namespace gsys {

/// The image of how finely the parts of the picture are shaded: by the depth and the fog, then the rectangles that were
/// asked for (shading_rate_draw)
void DrawShadingRateImage(ColorCopyPass::OptionalPart& part, agl::DrawHolder& holder, RmViewRecord& view, const RenderPassConfig& config,
                          const void* pTextureB, const void* pTextureD, bool hasSurface);

}  // namespace gsys
