#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_PassKeyDraw.h"

namespace gsys {

/// A pass of a view by its index: the jobs recorded for its key, else its items drawn here (pass_job_caller). False when
/// the pass is off
GUEST_REPLACE(pass_job_caller) bool CallPassJobs(RmViewRecord& view, agl::DrawHolder& holder, u32 pass);

/// The same for a key the caller made (pass_key_draw)
GUEST_REPLACE(pass_key_draw) void DrawPassKey(RmViewRecord& view, agl::DrawHolder& holder, const PassCallKey& key);

}  // namespace gsys
