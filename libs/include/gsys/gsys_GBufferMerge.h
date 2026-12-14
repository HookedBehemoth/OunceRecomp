#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

/// The textures of the merged set's channels are made anew from those the models drew, and the G-buffer's targets go back to
/// the drawn ones (f_8067cfc0)
void MergeGBuffer(RenderTargetFormat& format, agl::DrawHolder& holder);

/// The merge, then the linear depth and the depth grid when the options ask for them here (pass_linear_depth_grid).
/// deferred: the object the pipeline's options and pass config are in
void DrawLinearDepthGrid(RenderPipelineDeferred& deferred, const DeferredOptions& options, RenderPassConfig& config,
                         RenderTargetFormat& format, agl::DrawHolder& holder, RmViewRecord& view);

/// The linear depth and the depth grid, after the opaque models (pass_depth_grid_late)
void DrawLateDepthGrid(RenderPipelineDeferred& deferred, const DeferredOptions& options, RenderPassConfig& config,
                       agl::DrawHolder& holder, RmViewRecord& view);

}  // namespace gsys
