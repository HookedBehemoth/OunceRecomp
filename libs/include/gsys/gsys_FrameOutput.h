#pragma once

#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

/// What is known of the view when its picture is done
struct FrameOutputState {
    bool isHdrDrawn = false;         // the anti-aliasing is on
    bool hasToneTarget = false;      // something is still drawn into the tone mapped picture
    bool needsBarrier = false;       // the picture was written last by the output object
};

/// The view's picture goes into its output, and the textures of its passes are given back (layer3d_frame_output)
void DrawFrameOutput(RenderPipeline& pipeline, agl::DrawHolder& holder, RmViewRecord& view, const FrameOutputState& state);

}  // namespace gsys
