#pragma once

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

void InitializeMessageQueue(MessageQueueType* pQueue, u64* pBuffer, s32 count);
void FinalizeMessageQueue(MessageQueueType* pQueue);
void SendMessageQueue(MessageQueueType* pQueue, u64 data);
void ReceiveMessageQueue(u64* pOutData, MessageQueueType* pQueue);

void InitializeLightMessageQueue(LightMessageQueueType* pQueue, u64* pBuffer, s32 count);
void FinalizeLightMessageQueue(LightMessageQueueType* pQueue);
void SendLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
bool TrySendLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
void JamLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
bool TryJamLightMessageQueue(LightMessageQueueType* pQueue, u64 data);
void ReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue);
bool TryReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue);
bool TryPeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue);
bool TimedPeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue, s64 timeoutNs);

}  // namespace nn::os
