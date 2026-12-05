#include "nn/os/os_Mutex.h"
#include "nn/os/os_SyncApi.h"
#include "os_Futex.h"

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

void LockStateSlow(std::atomic<u32>* state) {
    u32 expected = 0;
    for (int i = 0; i < 100; ++i) {
        if (state->load(std::memory_order_relaxed) == 0) {
            expected = 0;
            if (state->compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
                return;
            }
        }
        detail::CpuPause();
    }

    expected = state->exchange(2, std::memory_order_acquire);
    while (expected != 0) {
        detail::FutexWait(state, 2);
        expected = state->exchange(2, std::memory_order_acquire);
    }
}

void LockState(std::atomic<u32>* state) {
    u32 expected = 0;
    if (!state->compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
        LockStateSlow(state);
    }
}

void UnlockState(std::atomic<u32>* state) {
    if (state->fetch_sub(1, std::memory_order_release) != 1) {
        state->store(0, std::memory_order_release);
        detail::FutexWake(state, 1);
    }
}

}  // namespace

void InitializeMutex(MutexType* pMutex, bool, s32) { std::memset(pMutex->storage, 0, sizeof(pMutex->storage)); }

void FinalizeMutex(MutexType* pMutex) { std::memset(pMutex->storage, 0, sizeof(pMutex->storage)); }

void LockMutex(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 tid = detail::SelfTid();
    if (m->owner.load(std::memory_order_relaxed) == tid) {
        ++m->count;
        return;
    }

    LockState(&m->state);
    m->owner.store(tid, std::memory_order_relaxed);
    m->count = 1;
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
        return true;
    }
    return false;
}

void UnlockMutex(MutexType* pMutex) {
    FutexMutex* m = AsFutex(pMutex);
    const u32 tid = detail::SelfTid();
    if (m->owner.load(std::memory_order_relaxed) != tid) return;
    if (--m->count > 0) return;

    m->owner.store(0, std::memory_order_relaxed);
    UnlockState(&m->state);
}

bool IsMutexLockedByCurrentThread(const MutexType* pMutex) {
    return AsFutex(pMutex)->owner.load(std::memory_order_relaxed) == detail::SelfTid();
}

}  // namespace nn::os

extern "C" {

struct os_mutex {
    volatile uint32_t state;
};
static_assert(sizeof(std::atomic<u32>) == sizeof(uint32_t) && alignof(std::atomic<u32>) == alignof(uint32_t));

void os_mutex_lock(struct os_mutex* m) {
    nn::os::LockState(reinterpret_cast<std::atomic<u32>*>(const_cast<uint32_t*>(&m->state)));
}

void os_mutex_unlock(struct os_mutex* m) {
    nn::os::UnlockState(reinterpret_cast<std::atomic<u32>*>(const_cast<uint32_t*>(&m->state)));
}

void nn_os_mutex_init(void* mutex, bool recursive, int32_t lock_level) {
    nn::os::InitializeMutex(static_cast<nn::os::MutexType*>(mutex), recursive, lock_level);
}

void nn_os_mutex_fini(void* mutex) { nn::os::FinalizeMutex(static_cast<nn::os::MutexType*>(mutex)); }

void nn_os_mutex_lock(void* mutex) { nn::os::LockMutex(static_cast<nn::os::MutexType*>(mutex)); }

bool nn_os_mutex_try_lock(void* mutex) { return nn::os::TryLockMutex(static_cast<nn::os::MutexType*>(mutex)); }

void nn_os_mutex_unlock(void* mutex) { nn::os::UnlockMutex(static_cast<nn::os::MutexType*>(mutex)); }

bool nn_os_mutex_is_locked_by_current_thread(const void* mutex) {
    return nn::os::IsMutexLockedByCurrentThread(static_cast<const nn::os::MutexType*>(mutex));
}

int nn_os_mutex_release_all(void* mutex) {
    auto* m = reinterpret_cast<nn::os::FutexMutex*>(static_cast<nn::os::MutexType*>(mutex)->storage);
    const int count = static_cast<int>(m->count);
    m->count = 1;
    nn::os::UnlockMutex(static_cast<nn::os::MutexType*>(mutex));
    return count;
}

void nn_os_mutex_relock(void* mutex, int count) {
    nn::os::LockMutex(static_cast<nn::os::MutexType*>(mutex));
    auto* m = reinterpret_cast<nn::os::FutexMutex*>(static_cast<nn::os::MutexType*>(mutex)->storage);
    m->count = static_cast<u32>(count > 0 ? count : 1);
}

void nn_os_mutex_debug_info(const void* mutex, uint32_t* owner, uint32_t* count, uint32_t* state) {
    const auto* m = reinterpret_cast<const nn::os::FutexMutex*>(static_cast<const nn::os::MutexType*>(mutex)->storage);
    *owner = m->owner.load(std::memory_order_relaxed);
    *count = m->count;
    *state = m->state.load(std::memory_order_relaxed);
}

}  // extern "C"
