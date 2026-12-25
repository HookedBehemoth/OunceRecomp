#pragma once

#include "engine/engine_Boundary.h"
#include "nn/os/os_Event.h"
#include "nn/types.h"

namespace nn::os {

/// The SDK's light event: an event without a multi-wait (the same futex event as EventType)
struct alignas(4) LightEventType {
    u8 storage[0xc] = {};
};
static_assert(sizeof(LightEventType) == 0xc);

GUEST_REPLACE_SDK() void InitializeLightEvent(LightEventType* pEvent, bool initiallySignaled, EventClearMode clearMode);
GUEST_REPLACE_SDK() void FinalizeLightEvent(LightEventType* pEvent);
GUEST_REPLACE_SDK() void SignalLightEvent(LightEventType* pEvent);
GUEST_REPLACE_SDK() void ClearLightEvent(LightEventType* pEvent);
GUEST_REPLACE_SDK() void WaitLightEvent(LightEventType* pEvent);
GUEST_REPLACE_SDK() bool TryWaitLightEvent(LightEventType* pEvent);
/// Waits at most the time span (ns; 0 or less: only looks); whether it was signalled
GUEST_REPLACE_SDK(_ZN2nn2os19TimedWaitLightEventEPNS0_14LightEventTypeENS_8TimeSpanE) bool TimedWaitLightEvent(LightEventType* pEvent, s64 timeout);

}  // namespace nn::os
