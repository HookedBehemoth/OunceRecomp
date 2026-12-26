#pragma once

#include "nn/types.h"

namespace gsys {
struct RenderPassKey;
}

namespace ounce {

bool KnowsPass(const gsys::RenderPassKey& key);
void InlinePassNote(const void* pKey, void* pHolder, bool isViewPass, bool hasJobs);

}  // namespace ounce
