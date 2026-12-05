#include "nn/os/os_MessageQueue.h"
#include "nn/os/os_SyncApi.h"
#include "os_Futex.h"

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
const FutexMessageQueue* AsFutex(const LightMessageQueueType* pQueue) {
    return reinterpret_cast<const FutexMessageQueue*>(pQueue->storage);
}

void InitImpl(FutexMessageQueue* q, s32 capacity) {
    std::memset(q, 0, sizeof(*q));
    q->capacity = capacity > 0 ? capacity : 1;
    q->pBuffer = static_cast<u64*>(std::calloc(static_cast<usize>(q->capacity), sizeof(u64)));
}

void FiniImpl(FutexMessageQueue* q) {
    std::free(q->pBuffer);
    std::memset(q, 0, sizeof(*q));
}

bool PutImpl(FutexMessageQueue* q, u64 data, bool jam, bool tryOnly) {
    detail::LockWord(&q->mutexState);
    while (q->count.load(std::memory_order_relaxed) == q->capacity) {
        if (tryOnly) {
            detail::UnlockWord(&q->mutexState);
            return false;
        }
        const u32 seq = q->seq.load(std::memory_order_acquire);
        detail::UnlockWord(&q->mutexState);
        detail::FutexWait(&q->seq, seq);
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
    return true;
}

bool GetImpl(FutexMessageQueue* q, u64* pOutData, bool take, s64 timeoutNs) {
    const s64 deadline = timeoutNs > 0 ? detail::NowNs() + timeoutNs : 0;
    detail::LockWord(&q->mutexState);
    while (q->count.load(std::memory_order_relaxed) == 0) {
        if (timeoutNs == 0) {
            detail::UnlockWord(&q->mutexState);
            return false;
        }
        if (timeoutNs > 0) {
            const s64 rem = deadline - detail::NowNs();
            if (rem <= 0) {
                detail::UnlockWord(&q->mutexState);
                return false;
            }
            const u32 seq = q->seq.load(std::memory_order_acquire);
            detail::UnlockWord(&q->mutexState);
            detail::FutexWaitTimeout(&q->seq, seq, rem);
            detail::LockWord(&q->mutexState);
        } else {
            const u32 seq = q->seq.load(std::memory_order_acquire);
            detail::UnlockWord(&q->mutexState);
            detail::FutexWait(&q->seq, seq);
            detail::LockWord(&q->mutexState);
        }
    }
    *pOutData = q->pBuffer[q->head];
    if (take) {
        q->head = (q->head + 1) % q->capacity;
        q->count.store(q->count.load(std::memory_order_relaxed) - 1, std::memory_order_release);
        q->seq.fetch_add(1u, std::memory_order_release);
    }
    detail::UnlockWord(&q->mutexState);
    if (take) detail::FutexWakeAll(&q->seq);
    return true;
}

}  // namespace

void InitializeMessageQueue(MessageQueueType* pQueue, u64*, s32 count) { InitImpl(AsFutex(pQueue), count); }
void FinalizeMessageQueue(MessageQueueType* pQueue) { FiniImpl(AsFutex(pQueue)); }
void SendMessageQueue(MessageQueueType* pQueue, u64 data) { PutImpl(AsFutex(pQueue), data, false, false); }
void ReceiveMessageQueue(u64* pOutData, MessageQueueType* pQueue) { GetImpl(AsFutex(pQueue), pOutData, true, -1); }

void InitializeLightMessageQueue(LightMessageQueueType* pQueue, u64*, s32 count) { InitImpl(AsFutex(pQueue), count); }
void FinalizeLightMessageQueue(LightMessageQueueType* pQueue) { FiniImpl(AsFutex(pQueue)); }
void SendLightMessageQueue(LightMessageQueueType* pQueue, u64 data) { PutImpl(AsFutex(pQueue), data, false, false); }
bool TrySendLightMessageQueue(LightMessageQueueType* pQueue, u64 data) {
    return PutImpl(AsFutex(pQueue), data, false, true);
}
void JamLightMessageQueue(LightMessageQueueType* pQueue, u64 data) { PutImpl(AsFutex(pQueue), data, true, false); }
bool TryJamLightMessageQueue(LightMessageQueueType* pQueue, u64 data) {
    return PutImpl(AsFutex(pQueue), data, true, true);
}
void ReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue) {
    GetImpl(AsFutex(pQueue), pOutData, true, -1);
}
bool TryReceiveLightMessageQueue(u64* pOutData, LightMessageQueueType* pQueue) {
    return GetImpl(AsFutex(pQueue), pOutData, true, 0);
}
bool TryPeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue) {
    return GetImpl(const_cast<FutexMessageQueue*>(AsFutex(pQueue)), pOutData, false, 0);
}
bool TimedPeekLightMessageQueue(u64* pOutData, const LightMessageQueueType* pQueue, s64 timeoutNs) {
    return GetImpl(const_cast<FutexMessageQueue*>(AsFutex(pQueue)), pOutData, false, timeoutNs > 0 ? timeoutNs : 0);
}

}  // namespace nn::os

extern "C" {

void nn_os_queue_init(void* queue, int capacity) {
    nn::os::InitializeMessageQueue(static_cast<nn::os::MessageQueueType*>(queue), nullptr, capacity);
}

void nn_os_queue_fini(void* queue) { nn::os::FinalizeMessageQueue(static_cast<nn::os::MessageQueueType*>(queue)); }

bool nn_os_queue_put(void* queue, uint64_t data, bool jam, bool try_only) {
    return nn::os::PutImpl(nn::os::AsFutex(static_cast<nn::os::MessageQueueType*>(queue)), data, jam, try_only);
}

bool nn_os_queue_get(void* queue, uint64_t* out_data, bool take, int64_t timeout_ns) {
    return nn::os::GetImpl(nn::os::AsFutex(static_cast<nn::os::MessageQueueType*>(queue)), out_data, take, timeout_ns);
}

bool nn_os_queue_is_empty(const void* queue) {
    const auto* q = reinterpret_cast<const nn::os::FutexMessageQueue*>(
        static_cast<const nn::os::MessageQueueType*>(queue)->storage);
    return q->count.load(std::memory_order_acquire) == 0;
}

bool nn_os_queue_is_full(const void* queue) {
    const auto* q = reinterpret_cast<const nn::os::FutexMessageQueue*>(
        static_cast<const nn::os::MessageQueueType*>(queue)->storage);
    return q->count.load(std::memory_order_acquire) >= q->capacity;
}

}  // extern "C"
