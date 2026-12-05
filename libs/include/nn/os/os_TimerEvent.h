#pragma once

#include "nn/os/os_Event.h"
#include "nn/types.h"

namespace nn::os {

struct alignas(8) TimerEventType {
    u8 storage[0x40] = {};
};
static_assert(sizeof(TimerEventType) == 0x40);

void InitializeTimerEvent(TimerEventType* pEvent, EventClearMode clearMode);
void FinalizeTimerEvent(TimerEventType* pEvent);
void StartPeriodicTimerEvent(TimerEventType* pEvent, s64 firstNs, s64 intervalNs);
void WaitTimerEvent(TimerEventType* pEvent);

}  // namespace nn::os
