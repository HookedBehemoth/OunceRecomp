#pragma once

#include "agl/agl_OcclusionQuery.h"
#include "gsys/gsys_ColorCopy.h"

namespace gsys {

/// The pipeline's listener (RenderPipeline::pListener): hands the points of a view's drawing on to those who asked for
/// them, and draws the occlusion queries between
struct PipelineListener {
    /// In the order of the lists
    enum Call : u32 { Call_Prepare, Call_Draw, Call_SceneLayers, Call_Effects, Call_Last, Call_Count };
    /// The point of Call_Draw with the late queries (after the scene's colors)
    static constexpr s32 Point_LateQueries = 0x10;

    agl::OcclusionQueryContext queries;

    void Send(Call call, agl::DrawHolder& holder, s32 point, RenderPipeline& pipeline, RmViewRecord& view);
};

}  // namespace gsys
