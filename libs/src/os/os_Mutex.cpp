#include "nn/os/os_Mutex.h"

#include <atomic>
#include <cerrno>
#include <cstring>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace nn::os {

namespace {

struct FutexMutex {
    std::atomic<u32> state;   // 0: free, 1: held, 2: held with sleepers
    std::atomic<u32> owner;   // Linux TID (SYS_gettid) of owner, or 0
    u32 count;                // recursion count
    u32 reserved;             // CV handoff reservations (used by runtime/nn_os_sync.c)
};
static_assert(sizeof(FutexMutex) <= sizeof(MutexType));
static_assert(alignof(FutexMutex) <= alignof(MutexType));

u32 SelfTid() {
    thread_local u32 s_tid = 0;
    if (s_tid == 0) s_tid = static_cast<u32>(syscall(SYS_gettid));
    return s_tid;
}

FutexMutex* AsFutex(MutexType* pMutex) { return reinterpret_cast<FutexMutex*>(pMutex->storage); }
const FutexMutex* AsFutex(const MutexType* pMutex) { return reinterpret_cast<const FutexMutex*>(pMutex->storage); }

void FutexWait(std::atomic<u32>* pWord, u32 expected) {
    syscall(SYS_futex, pWord, FUTEX_WAIT_PRIVATE, expected, nullptr, nullptr, 0);
}

void FutexWake(std::atomic<u32>* pWord, int count) {
    syscall(SYS_futex, pWord, FUTEX_WAKE_PRIVATE, count, nullptr, nullptr, 0);
}

}  // namespace

void InitializeMutex(MutexType* pMutex, bool, s32) { std::memset(pMutex->storage, 0, sizeof(pMutex->storage)); }

void FinalizeMutex(MutexType* pMutex) { std::memset(pMutex->storage, 0, sizeof(pMutex->storage)); }

void LockMutex(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 tid = SelfTid();
    if (m->owner.load(std::memory_order_relaxed) == tid) {
        ++m->count;
        return;
    }

    u32 expected = 0;
    if (m->state.compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
        m->owner.store(tid, std::memory_order_relaxed);
        m->count = 1;
        return;
    }

    for (int i = 0; i < 100; ++i) {
        if (m->state.load(std::memory_order_relaxed) == 0) {
            expected = 0;
            if (m->state.compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
                m->owner.store(tid, std::memory_order_relaxed);
                m->count = 1;
                return;
            }
        }
#if defined(__x86_64__)
        __builtin_ia32_pause();
#endif
    }

    if (expected != 2) expected = m->state.exchange(2, std::memory_order_acquire);
    while (expected != 0) {
        FutexWait(&m->state, 2);
        expected = m->state.exchange(2, std::memory_order_acquire);
    }
    m->owner.store(tid, std::memory_order_relaxed);
    m->count = 1;
}

bool TryLockMutex(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 tid = SelfTid();
    if (m->owner.load(std::memory_order_relaxed) == tid) {
        ++m->count;
        return true;
    }

    u32 expected = 0;
    if (m->state.compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
        m->owner.store(tid, std::memory_order_relaxed);
        m->count = 1;
        return true;
    }
    return false;
}

void UnlockMutex(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 tid = SelfTid();
    if (m->owner.load(std::memory_order_relaxed) != tid) return;
    if (--m->count > 0) return;

    m->owner.store(0, std::memory_order_relaxed);
    if (m->state.fetch_sub(1, std::memory_order_release) != 1) {
        m->state.store(0, std::memory_order_release);
        FutexWake(&m->state, 1);
    }
}

bool IsMutexLockedByCurrentThread(const MutexType* pMutex) {
    return AsFutex(pMutex)->owner.load(std::memory_order_relaxed) == SelfTid();
}

}  // namespace nn::os
