#pragma once

#include "engine/engine_Boundary.h"
#include "guest/guest_Context.h"
#include "nn/types.h"

namespace nn::os {

/// The SDK's nn::os::Tick and nn::TimeSpan (nanoseconds), each a class of one s64
using Tick = s64;
/// The count of the whole process, the game's and libs' (guest::GetTick): both keep ticks in the same objects and subtract
/// one's from the other's
Tick GetSystemTick();
/// The same, asked by the game
GUEST_REPLACE_SDK(_ZN2nn2os13GetSystemTickEv) Tick GetSystemTickForGame(guest::ReturnAddress caller);
GUEST_REPLACE_SDK() s64 GetSystemTickFrequency();
GUEST_REPLACE_SDK(_ZN2nn2os13ConvertToTickENS_8TimeSpanE) Tick ConvertToTick(s64 timeSpan);
GUEST_REPLACE_SDK(_ZN2nn2os17ConvertToTimeSpanENS0_4TickE) s64 ConvertToTimeSpan(Tick tick);
/// libs' own sleep: none for 0 or less (the game's: SleepThreadForGame, os_Thread.h)
void SleepThread(s64 timeSpan);

}  // namespace nn::os
