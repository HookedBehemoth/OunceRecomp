#pragma once

#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace SceneDepthOption {
constexpr u32 LinearDepth = 1u << 0;
constexpr u32 GridOption = 1u << 1;   // an option of the depth grid's programs
}  // namespace SceneDepthOption

/// The view's depth, and what is drawn beside it, get their textures; the camera's depth range is written for the
/// passes that make the linear depth (pass_scene_depth_helper)
void PrepareSceneDepth(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, u32 options, const sead::Frustum& frustum);

/// The depth drawn so far is copied, for the blended models that are drawn with soft edges (pass_soft_edge_depth).
/// staysInList: in the holder's list, and what is drawn next goes into the copy; else by a job beside it
void CopySoftEdgeDepth(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, bool staysInList, bool movesFormat);

}  // namespace gsys
