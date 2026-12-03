#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

/// A view's light clusters, made by a compute list; the view's event is signalled after it (pass_compute_242).
/// waitsForParent: the list waits for what the parent has recorded
void DispatchViewClusters(RenderPipeline& pipeline, agl::DrawHolder& parent, s32 viewIndex, bool waitsForParent);

}  // namespace gsys
