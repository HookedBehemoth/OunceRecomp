#include "nn/os/os_MessageQueue.h"
#include "os_Futex.h"
#include "os_ObjectState.h"
#include "os_WaitLog.h"

#include <atomic>
#include <cstdlib>
#include <cstring>

namespace nn::os {

namespace {

struct FutexMessageQueue {
    u64* pBuffer;
    s32 capacity;
    s32 head;
    std::atomic<s32> count;
    std::atomic<u32> seq;
    std::atomic<u32> mutexState;
};
static_assert(sizeof(FutexMessageQueue) == 32);
static_assert(sizeof(FutexMessageQueue) <= sizeof(MessageQueueType));
static_assert(alignof(FutexMessageQueue) <= alignof(MessageQueueType));
static_assert(sizeof(FutexMessageQueue) <= sizeof(LightMessageQueueType));
static_assert(alignof(FutexMessageQueue) <= alignof(LightMessageQueueType));

FutexMessageQueue* AsFutex(MessageQueueType* pQueue) { return reinterpret_cast<FutexMessageQueue*>(pQueue->storage); }
FutexMessageQueue* AsFutex(LightMessageQueueType* pQueue) {
    return reinterpret_cast<FutexMessageQueue*>(pQueue->storage);
}
// (a peek changes the lock in it alone)
FutexMessageQueue* AsFutex(const MessageQueueType* pQueue) { return AsFutex(const_cast<MessageQueueType*>(pQueue)); }
FutexMessageQueue* AsFutex(const LightMessageQueueType* pQueue) { return AsFutex(const_cast<LightMessageQueueType*>(pQueue)); }

void InitImpl(FutexMessageQueue* q, usize count) {
    std::memset(q, 0, sizeof(*q));
    q->capacity = static_cast<s32>(count) > 0 ? static_cast<s32>(count) : 1;
    q->pBuffer = static_cast<u64*>(std::calloc(static_cast<usize>(q->capacity), sizeof(u64)));
}

void FiniImpl(FutexMessageQueue* q) {
    std::free(q->pBuffer);
    std::memset(q, 0, sizeof(*q));
}

/// A negative timeout: for ever; 0: only looks (as GetImpl)
bool PutImpl(FutexMessageQueue* q, u64 data, bool jam, s64 timeoutNs) {
    if (detail::GetWaitSettings().isQueueLogged) [[unlikely]] detail::LogQueuePut(jam ? "jam" : "send", reinterpret_cast<u64>(q), data);
    const s64 deadline = detail::GetDeadline(timeoutNs);
    detail::LockWord(&q->mutexState);
    while (q->count.load(std::memory_order_relaxed) == q->capacity) {
        if (timeoutNs == 0 || detail::NowNs() >= deadline) {
            detail::UnlockWord(&q->mutexState);
            return false;
        }
        const u32 seq = q->seq.load(std::memory_order_acquire);
        detail::UnlockWord(&q->mutexState);
        detail::FutexSleep(&q->seq, seq, deadline);
        detail::LockWord(&q->mutexState);
    }
    const s32 count = q->count.load(std::memory_order_relaxed);
    if (jam) {
        q->head = (q->head + q->capacity - 1) % q->capacity;
        q->pBuffer[q->head] = data;
    } else {
        q->pBuffer[(q->head + count) % q->capacity] = data;
    }
    q->count.store(count + 1, std::memory_order_release);
    q->seq.fetch_add(1u, std::memory_order_release);
    detail::UnlockWord(&q->mutexState);
    detail::FutexWakeAll(&q->seq);
    detail::NotifyHolders(reinterpret_cast<u64>(q), MultiWaitHolderType::Kind::QueueNotEmpty);
    return true;
}

bool GetImpl(FutexMessageQueue* q, u64* pOutData, bool take, s64 timeoutNs) {
    const s64 start = timeoutNs != 0 && detail::GetWaitSettings().isWakeLatencyLogged ? detail::NowNs() : 0;
    const s64 deadline = detail::GetDeadline(timeoutNs);
    detail::LockWord(&q->mutexState);
    while (q->count.load(std::memory_order_relaxed) == 0) {
        if (timeoutNs == 0 || detail::NowNs() >= deadline) {
            detail::UnlockWord(&q->mutexState);
            return false;
        }
        const u32 seq = q->seq.load(std::memory_order_acquire);
        detail::UnlockWord(&q->mutexState);
        detail::FutexSleep(&q->seq, seq, deadline);
        detail::LockWord(&q->mutexState);
    }
    *pOutData = q->pBuffer[q->head];
    if (take) {
        q->head = (q->head + 1) % q->capacity;
        q->count.store(q->count.load(std::memory_order_relaxed) - 1, std::memory_order_release);
        q->seq.fetch_add(1u, std::memory_order_release);
    }
    detail::UnlockWord(&q->mutexState);
    if (take) {
        detail::FutexWakeAll(&q->seq);
        detail::NotifyHolders(reinterpret_cast<u64>(q), MultiWaitHolderType::Kind::QueueNotFull);
    }
    if (start != 0) [[unlikely]] detail::LogQueueWait(detail::NowNs() - start);
    return true;
}

}  // namespace

bool detail::IsEmpty(const MessageQueueType& queue) {
    return reinterpret_cast<const FutexMessageQueue*>(queue.storage)->count.load(std::memory_order_acquire) == 0;
}
bool detail::IsFull(const MessageQueueType& queue) {
    const FutexMessageQueue* q = reinterpret_cast<const FutexMessageQueue*>(queue.storage);
    return q->count.load(std::memory_order_acquire) >= q->capacity;
}

void InitializeMessageQueue(MessageQueueType* pQueue, u64*, usize count) { InitImpl(AsFutex(pQueue), count); }
void FinalizeMessageQueue(MessageQueueType* pQueue) { FiniImpl(AsFutex(pQueue)); }
void SendMessageQueue(MessageQueueType* pQueue, u64 data) { PutImpl(AsFutex(pQueue), data, false, -1); }
bool TrySendMessageQueue(MessageQueueType* pQueue, u64 data) { return PutImpl(AsFutex(pQueue), data, false, 0); }
void JamMessageQueue(MessageQueueType* pQueue, u64 data) { PutImpl(AsFutex(pQueue), data, true, -1); }
bool TryJamMessageQueue(MessageQueueType* pQueue, u64 data) { return PutImpl(AsFutex(pQueue), data, true, 0); }
void ReceiveMessageQueue(u64* pOutData, MessageQueueType* pQueue) { GetImpl(AsFutex(pQueue), pOutData, true, -1); }
bool TryReceiveMessageQueue(u64* pOutData, MessageQueueType* pQueue) { return GetImpl(AsFutex(pQueue), pOutData, true, 0); }

void PeekMessageQueue(u64* pOutData, const MessageQueueType* pQueue) { GetImpl(AsFutex(pQueue), pOutData, false, -1); }
bool TryPeekMessageQueue(u64* pOutData, const MessageQueueType* pQueue) { return GetImpl(AsFutex(pQueue), pOutData, false, 0); }
bool TimedSendMessageQueue(MessageQueueType* pQueue, u64 data, s64 timeout) { return PutImpl(AsFutex(pQueue), data, false, detail::AtLeastZero(timeout)); }
bool TimedJamMessageQueue(MessageQueueType* pQueue, u64 data, s64 timeout) { return PutImpl(AsFutex(pQueue), data, true, detail::AtLeastZero(timeout)); }
bool TimedReceiveMessageQueue(u64* pOutData, MessageQueueType* pQueue, s64 timeout) {
    return GetImpl(AsFutex(pQueue), pOutData, true, detail::AtLeastZero(timeout));
}
bool TimedPeekMessageQueue(u64* pOutData, const MessageQueueType* pQueue, s64 timeout) {
    return GetImpl(AsFutex(pQueue), pOutData, false, detail::AtLeastZero(timeout));
}

void InitializeLightMessageQueue(LightMessageQueueType* pQueue, u64*, usize count) { InitImpl(AsFutex(pQueue), count); }
void FinalizeLightMessageQueue(LightMessageQueueType* pQueue) { FiniImpl(AsFutex(pQueue)); }
void SendLightMessageQueue(LightMessageQueueType* pQueue, u64 data) { PutImpl(AsFutex(pQueue), data, false, -1); }
bool TrySendLightMessageQueue(LightMessageQueueType* pQueue, u64 data) {
    return PutImpl(AsFutex(pQueue), data, false, 0);
}
void JamLightMessageQueue(LightMessageQueueType* pQueue, u64 data) { PutImpl(AsFutex(pQueue), data, true, -1); }
bool TryJamLightMessageQueue(LightMessageQueueType* pQueue, u64 data) {
    return PutImpl(AsFutex(pQueue), data, true, 0);
}
void ReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue) {
    GetImpl(AsFutex(pQueue), pOutData, true, -1);
}
bool TryReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue) {
    return GetImpl(AsFutex(pQueue), pOutData, true, 0);
}
bool TimedSendLightMessageQueue(LightMessageQueueType* pQueue, u64 data, s64 timeout) {
    return PutImpl(AsFutex(pQueue), data, false, detail::AtLeastZero(timeout));
}
bool TimedJamLightMessageQueue(LightMessageQueueType* pQueue, u64 data, s64 timeout) {
    return PutImpl(AsFutex(pQueue), data, true, detail::AtLeastZero(timeout));
}
bool TimedReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue, s64 timeout) {
    return GetImpl(AsFutex(pQueue), pOutData, true, detail::AtLeastZero(timeout));
}
void PeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue) { GetImpl(AsFutex(pQueue), pOutData, false, -1); }
bool TryPeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue) {
    return GetImpl(AsFutex(pQueue), pOutData, false, 0);
}
bool TimedPeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue, s64 timeoutNs) {
    return GetImpl(AsFutex(pQueue), pOutData, false, detail::AtLeastZero(timeoutNs));
}

}  // namespace nn::os
