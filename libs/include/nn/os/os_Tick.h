#pragma once

#include "nn/types.h"

namespace nn::os {

// The system's functions (the SDK's). They only measure time.
using Tick = s64;
Tick GetSystemTick();
s64 ConvertToTimeSpan(Tick tick);
s64 GetSystemTickFrequency();
void SleepThread(s64 timeSpan);

}  // namespace nn::os
