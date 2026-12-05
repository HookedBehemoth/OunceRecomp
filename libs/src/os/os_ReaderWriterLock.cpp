#include "nn/os/os_ReaderWriterLock.h"
#include "nn/os/os_SyncApi.h"
#include "os_Futex.h"

#include <atomic>
#include <cstring>

namespace nn::os {

namespace {

constexpr u32 kWriteHeld = 1u << 30;
constexpr u32 kReaderMask = kWriteHeld - 1;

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
        if ((s & kWriteHeld) != 0) return false;
        if (rw->state.compare_exchange_weak(s, s + 1, std::memory_order_acquire, std::memory_order_relaxed)) return true;
    }
}

bool WriteLockImpl(FutexRwLock* rw, bool tryOnly) {
    const u32 tid = detail::SelfTid();
    if (rw->owner.load(std::memory_order_relaxed) == tid) {
        ++rw->writeCount;
        return true;
    }

    for (;;) {
        u32 expected = 0;
        if (rw->state.compare_exchange_weak(expected, kWriteHeld, std::memory_order_acquire, std::memory_order_relaxed)) {
            rw->owner.store(tid, std::memory_order_relaxed);
            rw->writeCount = 1;
            return true;
        }
        if (tryOnly) return false;
        const u32 q = rw->seq.load(std::memory_order_acquire);
        if (rw->state.load(std::memory_order_relaxed) != 0) detail::FutexWait(&rw->seq, q);
    }
}

}  // namespace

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
        if ((s & kWriteHeld) == 0) {
            if (rw->state.compare_exchange_weak(s, s + 1, std::memory_order_acquire, std::memory_order_relaxed)) return;
            continue;
        }
        const u32 q = rw->seq.load(std::memory_order_acquire);
        if ((rw->state.load(std::memory_order_relaxed) & kWriteHeld) != 0) detail::FutexWait(&rw->seq, q);
    }
}

void ReleaseReadLock(ReaderWriterLockType* pLock) {
    FutexRwLock* rw = AsFutex(pLock);
    const u32 prev = rw->state.fetch_sub(1, std::memory_order_release);
    if ((prev & kReaderMask) == 1) {
        rw->seq.fetch_add(1, std::memory_order_release);
        detail::FutexWakeAll(&rw->seq);
    }
}

void AcquireWriteLock(ReaderWriterLockType* pLock) { WriteLockImpl(AsFutex(pLock), false); }

void ReleaseWriteLock(ReaderWriterLockType* pLock) {
    FutexRwLock* rw = AsFutex(pLock);
    if (rw->owner.load(std::memory_order_relaxed) != detail::SelfTid()) return;
    if (--rw->writeCount > 0) return;

    rw->owner.store(0, std::memory_order_relaxed);
    rw->state.fetch_and(~kWriteHeld, std::memory_order_release);
    rw->seq.fetch_add(1, std::memory_order_release);
    detail::FutexWakeAll(&rw->seq);
}

}  // namespace nn::os

extern "C" {

struct os_rwlock {
    volatile uint32_t state;
};

namespace {

constexpr u32 kRwReaders = 0x0000ffffu;
constexpr u32 kRwWw1 = 0x00010000u;
constexpr u32 kRwWwait = 0x1fff0000u;
constexpr u32 kRwWriter = 0x40000000u;
constexpr u32 kRwRsleep = 0x80000000u;
constexpr u32 kRwBitR = 1u;
constexpr u32 kRwBitW = 2u;
constexpr int kRwSpins = 100;
constexpr int kRwWakeAll = 0x7fffffff;

std::atomic<u32>* RwState(struct os_rwlock* l) {
    return reinterpret_cast<std::atomic<u32>*>(const_cast<uint32_t*>(&l->state));
}

}  // namespace

void os_rwlock_lock_shared(struct os_rwlock* l) {
    auto* st = RwState(l);
    int spins = kRwSpins;
    for (;;) {
        u32 s = st->load(std::memory_order_seq_cst);
        if ((s & (kRwWriter | kRwWwait)) == 0) {
            if (st->compare_exchange_strong(s, s + 1, std::memory_order_seq_cst)) return;
            continue;
        }
        if (spins-- > 0) {
            nn::os::detail::CpuPause();
            continue;
        }
        if ((s & kRwRsleep) == 0) {
            if (!st->compare_exchange_strong(s, s | kRwRsleep, std::memory_order_seq_cst)) continue;
            s |= kRwRsleep;
        }
        nn::os::detail::FutexWaitBitset(st, s, kRwBitR);
    }
}

void os_rwlock_unlock_shared(struct os_rwlock* l) {
    auto* st = RwState(l);
    const u32 s = st->fetch_sub(1u, std::memory_order_seq_cst);
    if ((s & kRwReaders) == 1 && (s & kRwWwait) != 0) {
        nn::os::detail::FutexWakeBitset(st, 1, kRwBitW);
    }
}

void os_rwlock_lock(struct os_rwlock* l) {
    auto* st = RwState(l);
    u32 s = st->load(std::memory_order_seq_cst);
    if ((s & (kRwWriter | kRwReaders)) == 0 && st->compare_exchange_strong(s, s | kRwWriter, std::memory_order_seq_cst)) {
        return;
    }
    st->fetch_add(kRwWw1, std::memory_order_seq_cst);
    int spins = kRwSpins;
    for (;;) {
        s = st->load(std::memory_order_seq_cst);
        if ((s & (kRwWriter | kRwReaders)) == 0) {
            if (st->compare_exchange_strong(s, (s - kRwWw1) | kRwWriter, std::memory_order_seq_cst)) return;
            continue;
        }
        if (spins-- > 0) {
            nn::os::detail::CpuPause();
            continue;
        }
        nn::os::detail::FutexWaitBitset(st, s, kRwBitW);
    }
}

void os_rwlock_unlock(struct os_rwlock* l) {
    auto* st = RwState(l);
    u32 s = st->load(std::memory_order_seq_cst);
    for (;;) {
        const u32 to = (s & kRwWwait) != 0 ? (s & ~kRwWriter) : (s & ~(kRwWriter | kRwRsleep));
        if (st->compare_exchange_strong(s, to, std::memory_order_seq_cst)) break;
    }
    if ((s & kRwWwait) != 0) {
        nn::os::detail::FutexWakeBitset(st, 1, kRwBitW);
    } else if ((s & kRwRsleep) != 0) {
        nn::os::detail::FutexWakeBitset(st, kRwWakeAll, kRwBitR);
    }
}

void nn_os_rwlock_init(void* lock) {
    auto* rw = static_cast<nn::os::ReaderWriterLockType*>(lock);
    std::memset(rw->storage, 0, sizeof(rw->storage));
}

void nn_os_rwlock_fini(void* lock) {
    auto* rw = static_cast<nn::os::ReaderWriterLockType*>(lock);
    std::memset(rw->storage, 0, sizeof(rw->storage));
}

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
