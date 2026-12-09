#pragma once

#include "nn/os/os_Event.h"
#include "nn/types.h"

namespace nn::os {

/// The SDK's light event: an event without a multi-wait (the same futex event as EventType)
struct alignas(4) LightEventType {
    u8 storage[0xc] = {};
};
static_assert(sizeof(LightEventType) == 0xc);

void InitializeLightEvent(LightEventType* pEvent, bool initiallySignaled, EventClearMode clearMode);
void FinalizeLightEvent(LightEventType* pEvent);
void SignalLightEvent(LightEventType* pEvent);
void ClearLightEvent(LightEventType* pEvent);
void WaitLightEvent(LightEventType* pEvent);
bool TryWaitLightEvent(LightEventType* pEvent);
/// Waits at most the time span (ns); whether it was signalled
bool TimedWaitLightEvent(LightEventType* pEvent, s64 timeout);

}  // namespace nn::os
