#pragma once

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

void InitializeEvent(EventType* pEvent, bool initiallySignaled, EventClearMode clearMode);
void FinalizeEvent(EventType* pEvent);
void SignalEvent(EventType* pEvent);
void ClearEvent(EventType* pEvent);
void WaitEvent(EventType* pEvent);
bool TryWaitEvent(EventType* pEvent);

void InitializeSystemEvent(SystemEventType* pEvent, bool initiallySignaled, EventClearMode clearMode);
void FinalizeSystemEvent(SystemEventType* pEvent);
void SignalSystemEvent(SystemEventType* pEvent);
void ClearSystemEvent(SystemEventType* pEvent);
void WaitSystemEvent(SystemEventType* pEvent);
bool TryWaitSystemEvent(SystemEventType* pEvent);

}  // namespace nn::os
