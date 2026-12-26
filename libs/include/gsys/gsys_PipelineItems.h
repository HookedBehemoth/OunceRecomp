#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace gsys {

struct JobContext;
class RenderPipeline;

/// The items the pipeline puts into its own queues
namespace PipelineItem {
constexpr u16 DepthGrid = 0;          // the nearest depths of the occlusion grid
constexpr u16 OcclusionQueries = 1;
constexpr u16 XluDepth = 2;           // the translucent decals, then the translucent models' depth
}  // namespace PipelineItem

/// Draws one among the job's models
GUEST_REPLACE() void DrawPipelineItem(RenderPipeline& pipeline, u32 kind, JobContext& ctx);

}  // namespace gsys
