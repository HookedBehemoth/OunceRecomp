#pragma once

#include "nn/types.h"

namespace agl {
struct DrawHolder;
}
namespace gsys {
struct RenderPassKey;
}

namespace ounce {

/// Whether the renderer knows the formats of the pass's targets, so that jobs can be recorded for it (docs/direct/jobs.md)
bool KnowsPass(const gsys::RenderPassKey& key);
/// The pass is about to be recorded by its own list, whose targets are set: their formats are the pass's from now on.
/// isViewPass: the key is the pass's own, not a copy of it. hasJobs: it has jobs that do not fit the targets
void InlinePassNote(const gsys::RenderPassKey& key, const agl::DrawHolder& holder, bool isViewPass, bool hasJobs);

}  // namespace ounce
