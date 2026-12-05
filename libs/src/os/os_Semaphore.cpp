#include "nn/os/os_Semaphore.h"
#include "nn/os/os_SyncApi.h"
#include "os_Futex.h"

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

void AcquireImpl(FutexSemaphore* s) {
    for (;;) {
        s32 c = s->count.load(std::memory_order_relaxed);
        while (c > 0) {
            if (s->count.compare_exchange_weak(c, c - 1, std::memory_order_acquire, std::memory_order_relaxed)) return;
        }
        s->waiters.fetch_add(1u, std::memory_order_seq_cst);
        const u32 q = s->seq.load(std::memory_order_seq_cst);
        if (s->count.load(std::memory_order_seq_cst) <= 0) detail::FutexWait(&s->seq, q);
        s->waiters.fetch_sub(1u, std::memory_order_relaxed);
    }
}

void ReleaseImpl(FutexSemaphore* s, s32 count) {
    s32 cur = s->count.load(std::memory_order_relaxed);
    for (;;) {
        s32 next = cur + count;
        if (s->maxCount > 0 && next > s->maxCount) next = s->maxCount;
        if (s->count.compare_exchange_weak(cur, next, std::memory_order_release, std::memory_order_relaxed)) break;
    }
    s->seq.fetch_add(1u, std::memory_order_seq_cst);
    if (s->waiters.load(std::memory_order_seq_cst) > 0) detail::FutexWakeAll(&s->seq);
}

}  // namespace

void InitializeSemaphore(SemaphoreType* pSema, s32 initialCount, s32 maxCount) {
    InitImpl(AsFutex(pSema), initialCount, maxCount);
}
void FinalizeSemaphore(SemaphoreType* pSema) { std::memset(pSema->storage, 0, sizeof(pSema->storage)); }
void AcquireSemaphore(SemaphoreType* pSema) { AcquireImpl(AsFutex(pSema)); }
void ReleaseSemaphore(SemaphoreType* pSema, s32 count) { ReleaseImpl(AsFutex(pSema), count); }

void InitializeLightSemaphore(LightSemaphoreType* pSema, s32 initialCount, s32 maxCount) {
    InitImpl(AsFutex(pSema), initialCount, maxCount);
}
void FinalizeLightSemaphore(LightSemaphoreType* pSema) { std::memset(pSema->storage, 0, sizeof(pSema->storage)); }
void AcquireLightSemaphore(LightSemaphoreType* pSema) { AcquireImpl(AsFutex(pSema)); }
void ReleaseLightSemaphore(LightSemaphoreType* pSema) { ReleaseImpl(AsFutex(pSema), 1); }
void ReleaseLightSemaphore(LightSemaphoreType* pSema, s32 count) { ReleaseImpl(AsFutex(pSema), count); }

}  // namespace nn::os

extern "C" {

void nn_os_sema_init(void* sema, int initial, int max_count) {
    nn::os::InitializeSemaphore(static_cast<nn::os::SemaphoreType*>(sema), initial, max_count);
}

void nn_os_sema_fini(void* sema) { nn::os::FinalizeSemaphore(static_cast<nn::os::SemaphoreType*>(sema)); }

void nn_os_sema_acquire(void* sema) { nn::os::AcquireSemaphore(static_cast<nn::os::SemaphoreType*>(sema)); }

bool nn_os_sema_try_acquire(void* sema) {
    auto* s = nn::os::AsFutex(static_cast<nn::os::SemaphoreType*>(sema));
    s32 c = s->count.load(std::memory_order_relaxed);
    while (c > 0) {
        if (s->count.compare_exchange_weak(c, c - 1, std::memory_order_acquire, std::memory_order_relaxed)) return true;
    }
    return false;
}

void nn_os_sema_release(void* sema, int count) {
    nn::os::ReleaseSemaphore(static_cast<nn::os::SemaphoreType*>(sema), count);
}

bool nn_os_sema_is_available(const void* sema) {
    const auto* s = reinterpret_cast<const nn::os::FutexSemaphore*>(static_cast<const nn::os::SemaphoreType*>(sema)->storage);
    return s->count.load(std::memory_order_acquire) > 0;
}

}  // extern "C"
