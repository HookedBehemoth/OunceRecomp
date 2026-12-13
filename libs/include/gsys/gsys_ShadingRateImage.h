#pragma once

#include "engine/engine_Boundary.h"
#include "gsys/gsys_ColorCopy.h"

namespace gsys {

/// Its texture: one point for 16 x 16 of the picture (pass_shading_rate_image)
void AllocateShadingRateImage(ColorCopyPass::OptionalPart& part, agl::DrawHolder& holder, u32 width, u32 height, u32 viewSlot);

/// The image of how finely the parts of the picture are shaded: by the depth and the fog, then the rectangles that were
/// asked for (shading_rate_draw)
void DrawShadingRateImage(ColorCopyPass::OptionalPart& part, agl::DrawHolder& holder, RmViewRecord& view, const RenderPassConfig& config,
                          const void* pTextureB, const void* pTextureD, bool hasSurface);
/// The view's image drawn over the picture, blended (the program's option 4, meaning U), and its texture freed
/// (shading_rate_overlay_draw)
GUEST_REPLACE(shading_rate_overlay_draw) void DrawShadingRateOverlay(ColorCopyPass::OptionalPart& part, agl::DrawHolder& holder, u32 viewSlot,
                                                                    RmViewRecord& view);
/// What was drawn to the image is waited for (shading_rate_finish)
GUEST_REPLACE(shading_rate_finish) void FinishShadingRateImage(const ColorCopyPass::OptionalPart& part, agl::DrawHolder& holder, u32 viewSlot);
/// The draws from here on are shaded by the image (if usesImage), with the part's rates (shading_rate_set)
GUEST_REPLACE(shading_rate_set) void BindShadingRates(const ColorCopyPass::OptionalPart& part, agl::DrawHolder& holder, u32 viewSlot, bool usesImage);

}  // namespace gsys
