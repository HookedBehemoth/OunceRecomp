#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::os {

struct alignas(8) MessageQueueType {
    u8 storage[0x40] = {};
};
static_assert(sizeof(MessageQueueType) == 0x40);

struct alignas(8) LightMessageQueueType {
    u8 storage[0x28] = {};
};
static_assert(sizeof(LightMessageQueueType) == 0x28);

// The messages are in memory of the host's: `pBuffer`, the game's, is not used

GUEST_REPLACE_SDK() void InitializeMessageQueue(MessageQueueType* pQueue, u64* pBuffer, usize count);
GUEST_REPLACE_SDK() void FinalizeMessageQueue(MessageQueueType* pQueue);
GUEST_REPLACE_SDK() void SendMessageQueue(MessageQueueType* pQueue, u64 data);
GUEST_REPLACE_SDK() bool TrySendMessageQueue(MessageQueueType* pQueue, u64 data);
/// To the front
GUEST_REPLACE_SDK() void JamMessageQueue(MessageQueueType* pQueue, u64 data);
GUEST_REPLACE_SDK() bool TryJamMessageQueue(MessageQueueType* pQueue, u64 data);
GUEST_REPLACE_SDK() void ReceiveMessageQueue(u64* pOutData, MessageQueueType* pQueue);
GUEST_REPLACE_SDK() bool TryReceiveMessageQueue(u64* pOutData, MessageQueueType* pQueue);

GUEST_REPLACE_SDK() void PeekMessageQueue(u64* pOutData, const MessageQueueType* pQueue);
GUEST_REPLACE_SDK() bool TryPeekMessageQueue(u64* pOutData, const MessageQueueType* pQueue);
// The timed ones wait at most the time span (ns; 0 or less: only look)
GUEST_REPLACE_SDK(_ZN2nn2os21TimedSendMessageQueueEPNS0_16MessageQueueTypeEmNS_8TimeSpanE)
bool TimedSendMessageQueue(MessageQueueType* pQueue, u64 data, s64 timeout);
GUEST_REPLACE_SDK(_ZN2nn2os20TimedJamMessageQueueEPNS0_16MessageQueueTypeEmNS_8TimeSpanE)
bool TimedJamMessageQueue(MessageQueueType* pQueue, u64 data, s64 timeout);
GUEST_REPLACE_SDK(_ZN2nn2os24TimedReceiveMessageQueueEPmPNS0_16MessageQueueTypeENS_8TimeSpanE)
bool TimedReceiveMessageQueue(u64* pOutData, MessageQueueType* pQueue, s64 timeout);
GUEST_REPLACE_SDK(_ZN2nn2os21TimedPeekMessageQueueEPmPKNS0_16MessageQueueTypeENS_8TimeSpanE)
bool TimedPeekMessageQueue(u64* pOutData, const MessageQueueType* pQueue, s64 timeout);

GUEST_REPLACE_SDK() void InitializeLightMessageQueue(LightMessageQueueType* pQueue, u64* pBuffer, usize count);
GUEST_REPLACE_SDK() void FinalizeLightMessageQueue(LightMessageQueueType* pQueue);
GUEST_REPLACE_SDK() void SendLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
GUEST_REPLACE_SDK() bool TrySendLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
GUEST_REPLACE_SDK() void JamLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
GUEST_REPLACE_SDK() bool TryJamLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
GUEST_REPLACE_SDK() void ReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue);
GUEST_REPLACE_SDK() bool TryReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue);
GUEST_REPLACE_SDK(_ZN2nn2os26TimedSendLightMessageQueueEPNS0_21LightMessageQueueTypeEmNS_8TimeSpanE)
bool TimedSendLightMessageQueue(LightMessageQueueType* pQueue, u64 data, s64 timeout);
GUEST_REPLACE_SDK(_ZN2nn2os25TimedJamLightMessageQueueEPNS0_21LightMessageQueueTypeEmNS_8TimeSpanE)
bool TimedJamLightMessageQueue(LightMessageQueueType* pQueue, u64 data, s64 timeout);
GUEST_REPLACE_SDK(_ZN2nn2os29TimedReceiveLightMessageQueueEPmPNS0_21LightMessageQueueTypeENS_8TimeSpanE)
bool TimedReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue, s64 timeout);
GUEST_REPLACE_SDK() void PeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue);
GUEST_REPLACE_SDK() bool TryPeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue);
GUEST_REPLACE_SDK(_ZN2nn2os26TimedPeekLightMessageQueueEPmPKNS0_21LightMessageQueueTypeENS_8TimeSpanE)
bool TimedPeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue, s64 timeoutNs);

}  // namespace nn::os
