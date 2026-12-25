#pragma once

#include "nn/types.h"

namespace ounce {

/// The CPU time that threads spend recording command buffers, while a benchmark measures. The calling thread begins or ends a
/// recording; one inside another is a part of it
void BeginDrawTime();
void EndDrawTime();

/// From now on
void MeasureDrawTime();
/// What a thread has spent since then
s64 GetDrawTimeNs(u32 threadId);

}  // namespace ounce
