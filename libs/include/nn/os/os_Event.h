#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::os {

enum EventClearMode {
    EventClearMode_ManualClear = 0,
    EventClearMode_AutoClear = 1,
};

struct alignas(4) EventType {
    u8 storage[0x28] = {};
};
static_assert(sizeof(EventType) == 0x28);

struct alignas(4) SystemEventType {
    u8 storage[0x30] = {};
};
static_assert(sizeof(SystemEventType) == 0x30);
/// The C++ class of the SDK's, which begins with the C one
class SystemEvent {
public:
    SystemEventType base;
};

GUEST_REPLACE_SDK() void InitializeEvent(EventType* pEvent, bool initiallySignaled, EventClearMode clearMode);
GUEST_REPLACE_SDK() void FinalizeEvent(EventType* pEvent);
GUEST_REPLACE_SDK() void SignalEvent(EventType* pEvent);
GUEST_REPLACE_SDK() void ClearEvent(EventType* pEvent);
GUEST_REPLACE_SDK() void WaitEvent(EventType* pEvent);
GUEST_REPLACE_SDK() bool TryWaitEvent(EventType* pEvent);
/// Waits at most the time span (ns; 0 or less: only looks); whether it was signalled
GUEST_REPLACE_SDK(_ZN2nn2os14TimedWaitEventEPNS0_9EventTypeENS_8TimeSpanE) bool TimedWaitEvent(EventType* pEvent, s64 timeout);

/// A system event has no kernel object behind it: what the runtime's devices signal, and the game's own
void InitializeSystemEvent(SystemEventType* pEvent, bool initiallySignaled, EventClearMode clearMode);
/// 0
GUEST_REPLACE_SDK() u32 CreateSystemEvent(SystemEventType* pEvent, EventClearMode clearMode, bool isInterProcess);
GUEST_REPLACE_SDK() void DestroySystemEvent(SystemEventType* pEvent);
GUEST_REPLACE_SDK() void SignalSystemEvent(SystemEventType* pEvent);
GUEST_REPLACE_SDK() void ClearSystemEvent(SystemEventType* pEvent);
GUEST_REPLACE_SDK() void WaitSystemEvent(SystemEventType* pEvent);
GUEST_REPLACE_SDK() bool TryWaitSystemEvent(SystemEventType* pEvent);
GUEST_REPLACE_SDK(_ZN2nn2os20TimedWaitSystemEventEPNS0_15SystemEventTypeENS_8TimeSpanE)
bool TimedWaitSystemEvent(SystemEventType* pEvent, s64 timeout);
/// An event over kernel handles: without a kernel nothing signals them, as an idle device would not
GUEST_REPLACE_SDK() void AttachReadableHandleToSystemEvent(SystemEventType* pEvent, u32 handle, bool isHandleManaged, EventClearMode clearMode);
GUEST_REPLACE_SDK() void AttachWritableHandleToSystemEvent(SystemEventType* pEvent, u32 handle, bool isHandleManaged, EventClearMode clearMode);
GUEST_REPLACE_SDK()
void AttachSystemEvent(SystemEventType* pEvent, u32 readableHandle, bool isReadableManaged, u32 writableHandle, bool isWritableManaged,
                       EventClearMode clearMode);
GUEST_ANSWER_SDK(0xFFFF0001, "a handle that nothing takes: there is no kernel behind it") u32 DetachReadableHandleOfSystemEvent(SystemEventType* pEvent);
GUEST_ANSWER_SDK(0xFFFF0002, "as the readable one") u32 DetachWritableHandleOfSystemEvent(SystemEventType* pEvent);
GUEST_ANSWER_SDK(0xFFFF0001, "as the detached one") u32 GetReadableHandleOfSystemEvent(const SystemEventType* pEvent);
GUEST_ANSWER_SDK(0xFFFF0002, "as the detached one") u32 GetWritableHandleOfSystemEvent(const SystemEventType* pEvent);

}  // namespace nn::os
