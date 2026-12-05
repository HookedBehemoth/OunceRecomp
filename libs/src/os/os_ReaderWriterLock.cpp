#include "nn/os/os_ReaderWriterLock.h"

#include <atomic>
#include <climits>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>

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

u32 SelfTid() {
    thread_local u32 s_tid = 0;
    if (s_tid == 0) s_tid = static_cast<u32>(syscall(SYS_gettid));
    return s_tid;
}

FutexRwLock* AsFutex(ReaderWriterLockType* pLock) { return reinterpret_cast<FutexRwLock*>(pLock->storage); }
const FutexRwLock* AsFutex(const ReaderWriterLockType* pLock) { return reinterpret_cast<const FutexRwLock*>(pLock->storage); }

void FutexWait(std::atomic<u32>* pWord, u32 expected) {
    syscall(SYS_futex, pWord, FUTEX_WAIT_PRIVATE, expected, nullptr, nullptr, 0);
}

void FutexWakeAll(std::atomic<u32>* pWord) {
    syscall(SYS_futex, pWord, FUTEX_WAKE_PRIVATE, INT_MAX, nullptr, nullptr, 0);
}

}  // namespace

bool IsWriteLockHeldByCurrentThread(const ReaderWriterLockType* pLock) {
    return AsFutex(pLock)->owner.load(std::memory_order_relaxed) == SelfTid();
}

void AcquireReadLock(ReaderWriterLockType* pLock) {
    FutexRwLock* rw = AsFutex(pLock);
    const u32 tid = SelfTid();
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
        if ((rw->state.load(std::memory_order_relaxed) & kWriteHeld) != 0) FutexWait(&rw->seq, q);
    }
}

void ReleaseReadLock(ReaderWriterLockType* pLock) {
    FutexRwLock* rw = AsFutex(pLock);
    const u32 prev = rw->state.fetch_sub(1, std::memory_order_release);
    if ((prev & kReaderMask) == 1) {
        rw->seq.fetch_add(1, std::memory_order_release);
        FutexWakeAll(&rw->seq);
    }
}

void AcquireWriteLock(ReaderWriterLockType* pLock) {
    FutexRwLock* rw = AsFutex(pLock);
    const u32 tid = SelfTid();
    if (rw->owner.load(std::memory_order_relaxed) == tid) {
        ++rw->writeCount;
        return;
    }

    for (;;) {
        u32 expected = 0;
        if (rw->state.compare_exchange_weak(expected, kWriteHeld, std::memory_order_acquire, std::memory_order_relaxed)) {
            rw->owner.store(tid, std::memory_order_relaxed);
            rw->writeCount = 1;
            return;
        }
        const u32 q = rw->seq.load(std::memory_order_acquire);
        if (rw->state.load(std::memory_order_relaxed) != 0) FutexWait(&rw->seq, q);
    }
}

void ReleaseWriteLock(ReaderWriterLockType* pLock) {
    FutexRwLock* rw = AsFutex(pLock);
    if (rw->owner.load(std::memory_order_relaxed) != SelfTid()) return;
    if (--rw->writeCount > 0) return;

    rw->owner.store(0, std::memory_order_relaxed);
    rw->state.fetch_and(~kWriteHeld, std::memory_order_release);
    rw->seq.fetch_add(1, std::memory_order_release);
    FutexWakeAll(&rw->seq);
}

}  // namespace nn::os
