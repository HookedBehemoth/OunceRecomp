#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

/// The volume mask of a view: what it reads is set, then it is drawn (pass_volume_mask)
void DrawVolumeMask(const ViewItemRenderer& items, agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config,
                    SunShadowModule& shadows);

}  // namespace gsys
