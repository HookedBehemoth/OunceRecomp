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

GUEST_REPLACE_SDK() void InitializeLightMessageQueue(LightMessageQueueType* pQueue, u64* pBuffer, usize count);
GUEST_REPLACE_SDK() void FinalizeLightMessageQueue(LightMessageQueueType* pQueue);
GUEST_REPLACE_SDK() void SendLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
GUEST_REPLACE_SDK() bool TrySendLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
GUEST_REPLACE_SDK() void JamLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
GUEST_REPLACE_SDK() bool TryJamLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
GUEST_REPLACE_SDK() void ReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue);
GUEST_REPLACE_SDK() bool TryReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue);
GUEST_REPLACE_SDK() bool TryPeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue);
GUEST_REPLACE_SDK(_ZN2nn2os26TimedPeekLightMessageQueueEPmPKNS0_21LightMessageQueueTypeENS_8TimeSpanE)
bool TimedPeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue, s64 timeoutNs);

}  // namespace nn::os
