#include "host/host_Mutex.h"

#include "host/host_Futex.h"
#include "host/host_Thread.h"

namespace host {

void Mutex::Lock() {
    const uint32_t self = CurrentThreadId();
    if (m_Owner.load(std::memory_order_relaxed) == self) {
        ++m_Count;
        return;
    }
    LockWord(&m_State);
    m_Owner.store(self, std::memory_order_relaxed);
    m_Count = 1;
}

void Mutex::Unlock() {
    if (m_Owner.load(std::memory_order_relaxed) != CurrentThreadId()) return;
    if (--m_Count > 0) return;
    m_Owner.store(0, std::memory_order_relaxed);
    UnlockWord(&m_State);
}

uint32_t Mutex::ReleaseAll() {
    const uint32_t count = m_Count;
    m_Count = 1;
    Unlock();
    return count;
}

void Mutex::Relock(uint32_t count) {
    Lock();
    m_Count = count > 0 ? count : 1;
}

namespace {

// (the reader/writer lock's state: the readers, the writers that wait, and whether a writer holds it)
constexpr uint32_t kReaders = 0x0000ffffu;
constexpr uint32_t kWaitingWriter = 0x00010000u;
constexpr uint32_t kWaitingWriters = 0x1fff0000u;
constexpr uint32_t kWriter = 0x40000000u;

/// Sleeps while the lock's state has one of the bits
void WaitWhile(std::atomic<uint32_t>& state, std::atomic<uint32_t>& sequence, uint32_t bits) {
    const uint32_t seen = sequence.load(std::memory_order_seq_cst);
    if ((state.load(std::memory_order_seq_cst) & bits) != 0) FutexWait(&sequence, seen);
}

}  // namespace

void ReaderWriterLock::LockRead() {
    if (m_Owner.load(std::memory_order_relaxed) == CurrentThreadId()) {
        m_State.fetch_add(1, std::memory_order_acquire);
        return;
    }
    for (;;) {
        uint32_t state = m_State.load(std::memory_order_relaxed);
        if ((state & (kWriter | kWaitingWriters)) == 0) {
            if (m_State.compare_exchange_weak(state, state + 1, std::memory_order_acquire, std::memory_order_relaxed)) return;
            continue;
        }
        WaitWhile(m_State, m_Sequence, kWriter | kWaitingWriters);
    }
}

void ReaderWriterLock::UnlockRead() {
    const uint32_t before = m_State.fetch_sub(1, std::memory_order_seq_cst);
    if ((before & kReaders) == 1 && (before & kWaitingWriters) != 0) {
        m_Sequence.fetch_add(1, std::memory_order_seq_cst);
        FutexWakeAll(&m_Sequence);
    }
}

void ReaderWriterLock::LockWrite() {
    const uint32_t self = CurrentThreadId();
    if (m_Owner.load(std::memory_order_relaxed) == self) {
        ++m_WriteCount;
        return;
    }
    uint32_t expected = 0;
    if (!m_State.compare_exchange_strong(expected, kWriter, std::memory_order_acquire, std::memory_order_relaxed)) {
        m_State.fetch_add(kWaitingWriter, std::memory_order_seq_cst);
        for (;;) {
            uint32_t state = m_State.load(std::memory_order_relaxed);
            if ((state & (kWriter | kReaders)) == 0) {
                if (m_State.compare_exchange_weak(state, (state - kWaitingWriter) | kWriter, std::memory_order_acquire,
                                                  std::memory_order_relaxed)) {
                    break;
                }
                continue;
            }
            WaitWhile(m_State, m_Sequence, kWriter | kReaders);
        }
    }
    m_Owner.store(self, std::memory_order_relaxed);
    m_WriteCount = 1;
}

void ReaderWriterLock::UnlockWrite() {
    if (m_Owner.load(std::memory_order_relaxed) != CurrentThreadId()) return;
    if (--m_WriteCount > 0) return;
    m_Owner.store(0, std::memory_order_relaxed);
    m_State.fetch_and(~kWriter, std::memory_order_seq_cst);
    m_Sequence.fetch_add(1, std::memory_order_seq_cst);
    FutexWakeAll(&m_Sequence);
}

bool ConditionVariable::Wait(Mutex& mutex, int64_t timeoutNs) {
    const int64_t deadline = timeoutNs < 0 ? kForever : NowNs() + timeoutNs;
    m_Waiters.fetch_add(1, std::memory_order_seq_cst);
    const uint32_t seen = m_Sequence.load(std::memory_order_seq_cst);
    const uint32_t count = mutex.ReleaseAll();
    bool isSignaled = true;
    while (m_Sequence.load(std::memory_order_acquire) == seen) {
        if (timeoutNs < 0) {
            FutexWait(&m_Sequence, seen);
            continue;
        }
        const int64_t left = deadline - NowNs();
        if (left <= 0) {
            isSignaled = false;
            break;
        }
        FutexWaitTimeout(&m_Sequence, seen, left);
    }
    m_Waiters.fetch_sub(1, std::memory_order_relaxed);
    mutex.Relock(count);
    return isSignaled;
}

void ConditionVariable::Signal() {
    m_Sequence.fetch_add(1, std::memory_order_seq_cst);
    if (m_Waiters.load(std::memory_order_seq_cst) > 0) FutexWake(&m_Sequence, 1);
}

void ConditionVariable::Broadcast() {
    m_Sequence.fetch_add(1, std::memory_order_seq_cst);
    if (m_Waiters.load(std::memory_order_seq_cst) > 0) FutexWakeAll(&m_Sequence);
}

void Event::Reinitialize(EventReset reset, bool isSet) {
    m_Reset = reset;
    m_State.store(isSet ? 2 : 0, std::memory_order_release);
}

void Event::Set() {
    if (m_State.exchange(2, std::memory_order_seq_cst) == 1) FutexWakeAll(&m_State);
}

bool Event::TryWait() {
    if (m_Reset == EventReset::Manual) return m_State.load(std::memory_order_acquire) == 2;
    uint32_t expected = 2;
    return m_State.compare_exchange_strong(expected, 0, std::memory_order_acquire, std::memory_order_relaxed);
}

bool Event::Wait(int64_t timeoutNs) {
    if (timeoutNs == 0) return TryWait();
    const int64_t deadline = timeoutNs > 0 ? NowNs() + timeoutNs : kForever;
    for (;;) {
        if (TryWait()) return true;
        uint32_t state = m_State.load(std::memory_order_seq_cst);
        if (state == 2) continue;
        if (state == 0 && !m_State.compare_exchange_strong(state, 1, std::memory_order_seq_cst)) continue;
        if (timeoutNs > 0 && NowNs() >= deadline) return TryWait();
        FutexWaitUntil(&m_State, 1, deadline);
    }
}

// (0 not run, 1 running, 2 running and slept on, kDone)
bool Once::Begin() {
    uint32_t state = 0;
    if (m_State.compare_exchange_strong(state, 1, std::memory_order_seq_cst)) return true;
    while ((state = m_State.load(std::memory_order_seq_cst)) != kDone) {
        if (state == 1 && !m_State.compare_exchange_strong(state, 2, std::memory_order_seq_cst)) continue;
        FutexWait(&m_State, 2);
    }
    return false;
}

void Once::End() {
    if (m_State.exchange(kDone, std::memory_order_seq_cst) == 2) FutexWakeAll(&m_State);
}

}  // namespace host
