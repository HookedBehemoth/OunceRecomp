#include "nn/os/os_Semaphore.h"
#include "os_Futex.h"
#include "os_ObjectState.h"

#include <atomic>
#include <cstring>

namespace nn::os {

namespace {

struct FutexSemaphore {
    std::atomic<s32> count;
    s32 maxCount;
    std::atomic<u32> seq;
    std::atomic<u32> waiters;
};
static_assert(sizeof(FutexSemaphore) <= sizeof(SemaphoreType));
static_assert(alignof(FutexSemaphore) <= alignof(SemaphoreType));
static_assert(sizeof(FutexSemaphore) <= sizeof(LightSemaphoreType));
static_assert(alignof(FutexSemaphore) <= alignof(LightSemaphoreType));

FutexSemaphore* AsFutex(SemaphoreType* pSema) { return reinterpret_cast<FutexSemaphore*>(pSema->storage); }
FutexSemaphore* AsFutex(LightSemaphoreType* pSema) { return reinterpret_cast<FutexSemaphore*>(pSema->storage); }

void InitImpl(FutexSemaphore* s, s32 initialCount, s32 maxCount) {
    s->count.store(initialCount, std::memory_order_relaxed);
    s->maxCount = maxCount;
    s->seq.store(0, std::memory_order_relaxed);
    s->waiters.store(0, std::memory_order_release);
}

bool TryAcquireImpl(FutexSemaphore* s) {
    s32 c = s->count.load(std::memory_order_relaxed);
    while (c > 0) {
        if (s->count.compare_exchange_weak(c, c - 1, std::memory_order_acquire, std::memory_order_relaxed)) return true;
    }
    return false;
}

/// A negative timeout: for ever; 0: only looks
bool AcquireImpl(FutexSemaphore* s, s64 timeoutNs) {
    if (TryAcquireImpl(s)) return true;
    if (timeoutNs == 0) return false;
    const s64 deadline = detail::GetDeadline(timeoutNs);
    while (!TryAcquireImpl(s)) {
        if (detail::NowNs() >= deadline) return false;
        s->waiters.fetch_add(1u, std::memory_order_seq_cst);
        const u32 q = s->seq.load(std::memory_order_seq_cst);
        if (s->count.load(std::memory_order_seq_cst) <= 0) detail::FutexSleep(&s->seq, q, deadline);
        s->waiters.fetch_sub(1u, std::memory_order_relaxed);
    }
    return true;
}

s32 GetCount(const u8* pStorage) { return reinterpret_cast<const FutexSemaphore*>(pStorage)->count.load(std::memory_order_acquire); }

void ReleaseImpl(FutexSemaphore* s, s32 count) {
    s32 cur = s->count.load(std::memory_order_relaxed);
    for (;;) {
        s32 next = cur + count;
        if (s->maxCount > 0 && next > s->maxCount) next = s->maxCount;
        if (s->count.compare_exchange_weak(cur, next, std::memory_order_release, std::memory_order_relaxed)) break;
    }
    s->seq.fetch_add(1u, std::memory_order_seq_cst);
    if (s->waiters.load(std::memory_order_seq_cst) > 0) detail::FutexWakeAll(&s->seq);
    detail::NotifyHolders(reinterpret_cast<u64>(s), MultiWaitHolderType::Kind::Semaphore);
}

}  // namespace

bool detail::IsAvailable(const SemaphoreType& semaphore) {
    return GetCount(semaphore.storage) > 0;
}

void InitializeSemaphore(SemaphoreType* pSema, s32 initialCount, s32 maxCount) {
    InitImpl(AsFutex(pSema), initialCount, maxCount);
}
void FinalizeSemaphore(SemaphoreType* pSema) { std::memset(pSema->storage, 0, sizeof(pSema->storage)); }
void AcquireSemaphore(SemaphoreType* pSema) { AcquireImpl(AsFutex(pSema), -1); }
bool TimedAcquireSemaphore(SemaphoreType* pSema, s64 timeout) { return AcquireImpl(AsFutex(pSema), detail::AtLeastZero(timeout)); }
s32 GetCurrentSemaphoreCount(const SemaphoreType* pSema) { return GetCount(pSema->storage); }
bool TryAcquireSemaphore(SemaphoreType* pSema) { return TryAcquireImpl(AsFutex(pSema)); }
void ReleaseSemaphore(SemaphoreType* pSema) { ReleaseImpl(AsFutex(pSema), 1); }
void ReleaseSemaphore(SemaphoreType* pSema, s32 count) { ReleaseImpl(AsFutex(pSema), count); }

void InitializeLightSemaphore(LightSemaphoreType* pSema, s32 initialCount, s32 maxCount) {
    InitImpl(AsFutex(pSema), initialCount, maxCount);
}
void FinalizeLightSemaphore(LightSemaphoreType* pSema) { std::memset(pSema->storage, 0, sizeof(pSema->storage)); }
void AcquireLightSemaphore(LightSemaphoreType* pSema) { AcquireImpl(AsFutex(pSema), -1); }
bool TryAcquireLightSemaphore(LightSemaphoreType* pSema) { return TryAcquireImpl(AsFutex(pSema)); }
bool TimedAcquireLightSemaphore(LightSemaphoreType* pSema, s64 timeout) { return AcquireImpl(AsFutex(pSema), detail::AtLeastZero(timeout)); }
s32 GetCurrentLightSemaphoreCount(const LightSemaphoreType* pSema) { return GetCount(pSema->storage); }
void ReleaseLightSemaphore(LightSemaphoreType* pSema) { ReleaseImpl(AsFutex(pSema), 1); }
void ReleaseLightSemaphore(LightSemaphoreType* pSema, s32 count) { ReleaseImpl(AsFutex(pSema), count); }

}  // namespace nn::os
