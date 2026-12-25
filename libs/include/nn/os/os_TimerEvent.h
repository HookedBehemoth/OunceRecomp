#pragma once

#include "engine/engine_Boundary.h"
#include "nn/os/os_Event.h"
#include "nn/types.h"

namespace nn::os {

struct alignas(8) TimerEventType {
    u8 storage[0x40] = {};
};
static_assert(sizeof(TimerEventType) == 0x40);

GUEST_REPLACE_SDK() void InitializeTimerEvent(TimerEventType* pEvent, EventClearMode clearMode);
GUEST_REPLACE_SDK() void FinalizeTimerEvent(TimerEventType* pEvent);
/// Signalled `firstNs` from now, once
GUEST_REPLACE_SDK(_ZN2nn2os22StartOneShotTimerEventEPNS0_14TimerEventTypeENS_8TimeSpanE)
void StartOneShotTimerEvent(TimerEventType* pEvent, s64 firstNs);
/// Signalled `firstNs` from now, then every `intervalNs`
GUEST_REPLACE_SDK(_ZN2nn2os23StartPeriodicTimerEventEPNS0_14TimerEventTypeENS_8TimeSpanES3_)
void StartPeriodicTimerEvent(TimerEventType* pEvent, s64 firstNs, s64 intervalNs);
GUEST_REPLACE_SDK() void StopTimerEvent(TimerEventType* pEvent);
/// The signal alone: a timer that runs goes on
GUEST_REPLACE_SDK() void SignalTimerEvent(TimerEventType* pEvent);
GUEST_REPLACE_SDK() void ClearTimerEvent(TimerEventType* pEvent);
GUEST_REPLACE_SDK() void WaitTimerEvent(TimerEventType* pEvent);
GUEST_REPLACE_SDK() bool TryWaitTimerEvent(TimerEventType* pEvent);

}  // namespace nn::os
