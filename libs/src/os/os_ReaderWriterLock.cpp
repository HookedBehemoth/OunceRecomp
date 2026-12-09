#include "nn/os/os_ReaderWriterLock.h"
#include "nn/os/os_SyncApi.h"
#include "os_Futex.h"

#include <atomic>
#include <cstring>

namespace nn::os {

namespace {

constexpr u32 kReaderMask = 0x0000ffffu;
constexpr u32 kWriterWaitUnit = 0x00010000u;
constexpr u32 kWriterWaitMask = 0x1fff0000u;
constexpr u32 kWriteHeld = 0x40000000u;

struct FutexRwLock {
    std::atomic<u32> state;
    std::atomic<u32> owner;
    u32 writeCount;
    std::atomic<u32> seq;
};
static_assert(sizeof(FutexRwLock) <= sizeof(ReaderWriterLockType));
static_assert(alignof(FutexRwLock) <= alignof(ReaderWriterLockType));

FutexRwLock* AsFutex(ReaderWriterLockType* pLock) { return reinterpret_cast<FutexRwLock*>(pLock->storage); }
const FutexRwLock* AsFutex(const ReaderWriterLockType* pLock) { return reinterpret_cast<const FutexRwLock*>(pLock->storage); }

bool TryAcquireReadImpl(FutexRwLock* rw) {
    if (rw->owner.load(std::memory_order_relaxed) == detail::SelfTid()) {
        rw->state.fetch_add(1, std::memory_order_acquire);
        return true;
    }
    for (;;) {
        u32 s = rw->state.load(std::memory_order_relaxed);
        if ((s & (kWriteHeld | kWriterWaitMask)) != 0) return false;
        if (rw->state.compare_exchange_weak(s, s + 1, std::memory_order_acquire, std::memory_order_relaxed)) return true;
    }
}

bool WriteLockImpl(FutexRwLock* rw, bool tryOnly) {
    const u32 tid = detail::SelfTid();
    if (rw->owner.load(std::memory_order_relaxed) == tid) {
        ++rw->writeCount;
        return true;
    }

    u32 expected = 0;
    if (rw->state.compare_exchange_strong(expected, kWriteHeld, std::memory_order_acquire, std::memory_order_relaxed)) {
        rw->owner.store(tid, std::memory_order_relaxed);
        rw->writeCount = 1;
        return true;
    }
    if (tryOnly) return false;

    rw->state.fetch_add(kWriterWaitUnit, std::memory_order_seq_cst);
    for (;;) {
        u32 s = rw->state.load(std::memory_order_relaxed);
        if ((s & (kWriteHeld | kReaderMask)) == 0) {
            if (rw->state.compare_exchange_weak(s, (s - kWriterWaitUnit) | kWriteHeld, std::memory_order_acquire,
                                                std::memory_order_relaxed)) {
                rw->owner.store(tid, std::memory_order_relaxed);
                rw->writeCount = 1;
                return true;
            }
            continue;
        }
        const u32 q = rw->seq.load(std::memory_order_seq_cst);
        if ((rw->state.load(std::memory_order_seq_cst) & (kWriteHeld | kReaderMask)) != 0) {
            detail::FutexWait(&rw->seq, q);
        }
    }
}

}  // namespace

void InitializeReaderWriterLock(ReaderWriterLockType* pLock) { std::memset(pLock->storage, 0, sizeof(pLock->storage)); }

void FinalizeReaderWriterLock(ReaderWriterLockType* pLock) { std::memset(pLock->storage, 0, sizeof(pLock->storage)); }

bool IsWriteLockHeldByCurrentThread(const ReaderWriterLockType* pLock) {
    return AsFutex(pLock)->owner.load(std::memory_order_relaxed) == detail::SelfTid();
}

void AcquireReadLock(ReaderWriterLockType* pLock) {
    FutexRwLock* rw = AsFutex(pLock);
    const u32 tid = detail::SelfTid();
    if (rw->owner.load(std::memory_order_relaxed) == tid) {
        rw->state.fetch_add(1, std::memory_order_acquire);
        return;
    }

    for (;;) {
        u32 s = rw->state.load(std::memory_order_relaxed);
        if ((s & (kWriteHeld | kWriterWaitMask)) == 0) {
            if (rw->state.compare_exchange_weak(s, s + 1, std::memory_order_acquire, std::memory_order_relaxed)) return;
            continue;
        }
        const u32 q = rw->seq.load(std::memory_order_seq_cst);
        if ((rw->state.load(std::memory_order_seq_cst) & (kWriteHeld | kWriterWaitMask)) != 0) {
            detail::FutexWait(&rw->seq, q);
        }
    }
}

void ReleaseReadLock(ReaderWriterLockType* pLock) {
    FutexRwLock* rw = AsFutex(pLock);
    const u32 prev = rw->state.fetch_sub(1, std::memory_order_seq_cst);
    if ((prev & kReaderMask) == 1 && (prev & kWriterWaitMask) != 0) {
        rw->seq.fetch_add(1, std::memory_order_seq_cst);
        detail::FutexWakeAll(&rw->seq);
    }
}

void AcquireWriteLock(ReaderWriterLockType* pLock) { WriteLockImpl(AsFutex(pLock), false); }

bool TryAcquireWriteLock(ReaderWriterLockType* pLock) { return WriteLockImpl(AsFutex(pLock), true); }

void ReleaseWriteLock(ReaderWriterLockType* pLock) {
    FutexRwLock* rw = AsFutex(pLock);
    if (rw->owner.load(std::memory_order_relaxed) != detail::SelfTid()) return;
    if (--rw->writeCount > 0) return;

    rw->owner.store(0, std::memory_order_relaxed);
    rw->state.fetch_and(~kWriteHeld, std::memory_order_seq_cst);
    rw->seq.fetch_add(1, std::memory_order_seq_cst);
    detail::FutexWakeAll(&rw->seq);
}

}  // namespace nn::os

extern "C" {

void os_rwlock_lock_shared(void* l) { nn::os::AcquireReadLock(static_cast<nn::os::ReaderWriterLockType*>(l)); }

void os_rwlock_unlock_shared(void* l) { nn::os::ReleaseReadLock(static_cast<nn::os::ReaderWriterLockType*>(l)); }

void os_rwlock_lock(void* l) { nn::os::AcquireWriteLock(static_cast<nn::os::ReaderWriterLockType*>(l)); }

void os_rwlock_unlock(void* l) { nn::os::ReleaseWriteLock(static_cast<nn::os::ReaderWriterLockType*>(l)); }

void nn_os_rwlock_init(void* lock) { nn::os::InitializeReaderWriterLock(static_cast<nn::os::ReaderWriterLockType*>(lock)); }

void nn_os_rwlock_fini(void* lock) { nn::os::FinalizeReaderWriterLock(static_cast<nn::os::ReaderWriterLockType*>(lock)); }

void nn_os_rwlock_acquire_read(void* lock) { nn::os::AcquireReadLock(static_cast<nn::os::ReaderWriterLockType*>(lock)); }

bool nn_os_rwlock_try_acquire_read(void* lock) {
    return nn::os::TryAcquireReadImpl(nn::os::AsFutex(static_cast<nn::os::ReaderWriterLockType*>(lock)));
}

void nn_os_rwlock_release_read(void* lock) { nn::os::ReleaseReadLock(static_cast<nn::os::ReaderWriterLockType*>(lock)); }

void nn_os_rwlock_acquire_write(void* lock) { nn::os::AcquireWriteLock(static_cast<nn::os::ReaderWriterLockType*>(lock)); }

bool nn_os_rwlock_try_acquire_write(void* lock) {
    return nn::os::WriteLockImpl(nn::os::AsFutex(static_cast<nn::os::ReaderWriterLockType*>(lock)), true);
}

void nn_os_rwlock_release_write(void* lock) { nn::os::ReleaseWriteLock(static_cast<nn::os::ReaderWriterLockType*>(lock)); }

bool nn_os_rwlock_is_write_lock_held_by_current_thread(const void* lock) {
    return nn::os::IsWriteLockHeldByCurrentThread(static_cast<const nn::os::ReaderWriterLockType*>(lock));
}

}  // extern "C"
