#pragma once

#include "agl/agl_DrawHolder.h"

namespace gsys {

struct JobContext;
struct RenderPassConfig;
struct RmViewRecord;

/// Draws a view's effects of one draw method (gsys::VfxManager::DrawSceneMethod). With a job's state: inside of that
/// job's draws
void DrawVfxSceneMethod(const RmViewRecord& view, agl::DrawHolder& holder, const RenderPassConfig& config, u32 method,
                        JobContext* pJob = nullptr);

}  // namespace gsys
