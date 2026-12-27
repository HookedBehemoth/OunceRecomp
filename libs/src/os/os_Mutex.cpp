#include "nn/os/os_Mutex.h"
#include "os_Futex.h"
#include "os_ObjectState.h"

#include <atomic>
#include <cstring>

namespace nn::os {

namespace {

struct FutexMutex {
    u8 sdkHeader[0x08];       // +0x00: SDK state/is_recursive/lock_level (non-zero in static initializers)
    u32 count;                // +0x08: recursion count
    u32 reserved;             // +0x0c
    std::atomic<u32> owner;   // +0x10: OS thread ID of owner, or 0
    u32 ownerPad;             // +0x14
    std::atomic<u32> state;   // +0x18: 0: free, else kHeld or kHeldWithSleepers, and kPromised
    u32 statePad;             // +0x1c
};
static_assert(sizeof(FutexMutex) == sizeof(MutexType));
static_assert(alignof(FutexMutex) <= alignof(MutexType));

constexpr u32 kHeld = 1, kHeldWithSleepers = 2;
constexpr u32 kPromised = 4;   ///< a signalled thread has it next (os_ConditionVariable.cpp): its holder gives it to that one
constexpr int kSpins = 100;    ///< looks at a held mutex before the thread sleeps

FutexMutex* AsFutex(MutexType* pMutex) { return reinterpret_cast<FutexMutex*>(pMutex->storage); }
const FutexMutex* AsFutex(const MutexType* pMutex) { return reinterpret_cast<const FutexMutex*>(pMutex->storage); }

bool TryTake(FutexMutex* m, u32 state) {
    u32 expected = 0;
    return m->state.compare_exchange_strong(expected, state, std::memory_order_acquire, std::memory_order_relaxed);
}

void TakeContended(FutexMutex* m) {
    for (int i = 0; i < kSpins; ++i) {
        if (m->state.load(std::memory_order_relaxed) == 0 && TryTake(m, kHeld)) return;
        detail::CpuPause();
    }
    for (;;) {
        u32 state = m->state.load(std::memory_order_relaxed);
        if (state == 0) {
            if (TryTake(m, kHeldWithSleepers)) return;   // (others may sleep still)
            continue;
        }
        const u32 slept = kHeldWithSleepers | (state & kPromised);
        if (state == slept || m->state.compare_exchange_strong(state, slept, std::memory_order_relaxed)) detail::FutexWait(&m->state, slept);
    }
}

void SetOwner(FutexMutex* m, u32 thread, u32 count) {
    m->owner.store(thread, std::memory_order_relaxed);
    m->count = count;
}

}  // namespace

namespace detail {

bool TakeOrPromise(MutexType* pMutex, u32 thread, u32 count) {
    FutexMutex* m = AsFutex(pMutex);
    for (;;) {
        u32 state = m->state.load(std::memory_order_relaxed);
        if (state == 0) {
            if (!TryTake(m, kHeld)) continue;
            SetOwner(m, thread, count);
            return true;
        }
        if (m->state.compare_exchange_strong(state, state | kPromised, std::memory_order_relaxed)) return false;
    }
}

void Give(MutexType* pMutex, u32 thread, u32 count, bool isPromised) {
    FutexMutex* m = AsFutex(pMutex);
    SetOwner(m, thread, count);
    if (!isPromised) m->state.fetch_and(~kPromised, std::memory_order_relaxed);
}

MutexState GetState(const MutexType& mutex) {
    const FutexMutex* m = AsFutex(&mutex);
    return {m->owner.load(std::memory_order_relaxed), m->count, m->state.load(std::memory_order_relaxed)};
}

u32 ReleaseAll(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 count = m->count;
    m->count = 1;
    UnlockMutex(pMutex);
    return count;
}

void Relock(MutexType* pMutex, u32 count) {
    LockMutex(pMutex);
    AsFutex(pMutex)->count = count > 0 ? count : 1;
}

}  // namespace detail

void InitializeMutex(MutexType* pMutex, bool recursive, s32 lockLevel) {
    std::memset(pMutex->storage, 0, sizeof(pMutex->storage));
    FutexMutex* m = AsFutex(pMutex);
    m->sdkHeader[0] = 1;  // State_Initialized
    m->sdkHeader[1] = recursive ? 1 : 0;
    std::memcpy(&m->sdkHeader[4], &lockLevel, sizeof(lockLevel));
}

void FinalizeMutex(MutexType* pMutex) {
    std::memset(pMutex->storage, 0, sizeof(pMutex->storage));
}

void LockMutex(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 tid = detail::SelfTid();
    if (m->owner.load(std::memory_order_relaxed) == tid) {
        ++m->count;
        return;
    }

    if (!TryTake(m, kHeld)) TakeContended(m);
    SetOwner(m, tid, 1);
}

bool TryLockMutex(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 tid = detail::SelfTid();
    if (m->owner.load(std::memory_order_relaxed) == tid) {
        ++m->count;
        return true;
    }

    if (!TryTake(m, kHeld)) return false;
    SetOwner(m, tid, 1);
    return true;
}

void UnlockMutex(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 tid = detail::SelfTid();
    if (m->owner.load(std::memory_order_relaxed) != tid) return;
    if (--m->count > 0) return;

    m->owner.store(0, std::memory_order_relaxed);
    u32 state = kHeld;
    while (!m->state.compare_exchange_strong(state, 0, std::memory_order_release, std::memory_order_relaxed)) {
        if (state & kPromised) return detail::GiveToSignaled(pMutex);
    }
    if (state == kHeldWithSleepers) detail::FutexWake(&m->state, 1);
}

bool IsMutexLockedByCurrentThread(const MutexType* pMutex) {
    return AsFutex(pMutex)->owner.load(std::memory_order_relaxed) == detail::SelfTid();
}

u32 GetMutexOwnerThread(ThreadType** ppOutThread, const MutexType* pMutex) {
    return detail::FindOwner(ppOutThread, AsFutex(pMutex)->owner.load(std::memory_order_acquire));
}

}  // namespace nn::os
