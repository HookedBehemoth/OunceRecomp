#include "nn/os/os_Mutex.h"
#include "os_Futex.h"
#include "os_ObjectState.h"
#include "os_WaitLog.h"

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
    std::atomic<u32> state;   // +0x18: 0: free, 1: held, 2: held with sleepers
    u32 statePad;             // +0x1c
};
static_assert(sizeof(FutexMutex) == sizeof(MutexType));
static_assert(alignof(FutexMutex) <= alignof(MutexType));

FutexMutex* AsFutex(MutexType* pMutex) { return reinterpret_cast<FutexMutex*>(pMutex->storage); }
const FutexMutex* AsFutex(const MutexType* pMutex) { return reinterpret_cast<const FutexMutex*>(pMutex->storage); }

}  // namespace

namespace detail {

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
    if (detail::IsWatched(pMutex)) [[unlikely]] detail::LogMutex("init", pMutex);
}

void FinalizeMutex(MutexType* pMutex) {
    if (detail::IsWatched(pMutex)) [[unlikely]] detail::LogMutex("finalize", pMutex);
    std::memset(pMutex->storage, 0, sizeof(pMutex->storage));
}

void LockMutex(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 tid = detail::SelfTid();
    if (m->owner.load(std::memory_order_relaxed) == tid) {
        ++m->count;
        return;
    }

    const bool isWatched = detail::IsWatched(pMutex);
    if (isWatched) [[unlikely]] detail::LogMutex("lock", pMutex);
    detail::LockWord(&m->state);
    m->owner.store(tid, std::memory_order_relaxed);
    m->count = 1;
    if (isWatched) [[unlikely]] detail::LogMutex("locked", pMutex);
}

bool TryLockMutex(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 tid = detail::SelfTid();
    if (m->owner.load(std::memory_order_relaxed) == tid) {
        ++m->count;
        return true;
    }

    u32 expected = 0;
    if (m->state.compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
        m->owner.store(tid, std::memory_order_relaxed);
        m->count = 1;
        if (detail::IsWatched(pMutex)) [[unlikely]] detail::LogMutex("trylock ok", pMutex);
        return true;
    }
    if (detail::IsWatched(pMutex)) [[unlikely]] detail::LogMutex("trylock failed", pMutex);
    return false;
}

void UnlockMutex(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 tid = detail::SelfTid();
    if (m->owner.load(std::memory_order_relaxed) != tid) return;
    if (--m->count > 0) return;
    if (detail::IsWatched(pMutex)) [[unlikely]] detail::LogMutex("unlock", pMutex);

    m->owner.store(0, std::memory_order_relaxed);
    detail::UnlockWord(&m->state);
}

bool IsMutexLockedByCurrentThread(const MutexType* pMutex) {
    return AsFutex(pMutex)->owner.load(std::memory_order_relaxed) == detail::SelfTid();
}

u32 GetMutexOwnerThread(ThreadType** ppOutThread, const MutexType* pMutex) {
    return detail::FindOwner(ppOutThread, AsFutex(pMutex)->owner.load(std::memory_order_acquire));
}

}  // namespace nn::os
