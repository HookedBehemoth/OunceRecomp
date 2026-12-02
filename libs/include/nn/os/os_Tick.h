#pragma once

#include "nn/types.h"

namespace nn::os {

// The system's functions (the SDK's). They only measure time.
using Tick = s64;
Tick GetSystemTick();
s64 ConvertToTimeSpan(Tick tick);

}  // namespace nn::os
