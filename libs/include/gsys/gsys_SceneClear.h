#pragma once

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace SceneClearFlag {
constexpr u32 KeepsColor = 1u << 0;      // the colour drawn before is copied into the target
constexpr u32 ClearsColor = 1u << 1;
constexpr u32 DepthToZero = 1u << 2;     // the depth is cleared to 0, not 1
}  // namespace SceneClearFlag

/// The view's targets cleared, the depth grid's constants written and its cells cleared (pass_compute_12x1)
void ClearSceneTargets(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, u32 flags, const f32 (&color)[4]);

/// The same with what the view's camera and the debug display ask for; then the view reads the scene's colour and depth
/// (pass_compute_12x1_gate)
void ClearScene(RenderPassConfig& config, agl::DrawHolder& holder, RmViewRecord& view, const ViewWorkEnd* pDebug);

}  // namespace gsys
