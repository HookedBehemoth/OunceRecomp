#pragma once

#include <atomic>
#include <cstdint>

#include "host/host_Clock.h"

/// The PC's locks. Each is a few words, valid when zeroed, and never allocates.
namespace host {

/// Recursive. An Unlock by a thread that does not hold it does nothing
class Mutex {
public:
    constexpr Mutex() = default;
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;

    void Lock();
    void Unlock();

private:
    friend class ConditionVariable;

    /// Gives it up however often the thread locked it: how often that was, for Relock
    uint32_t ReleaseAll();
    void Relock(uint32_t count);

    std::atomic<uint32_t> m_Owner{0};   ///< the holder's thread id
    uint32_t m_Count = 0;
    std::atomic<uint32_t> m_State{0};
};

/// Any number of readers or one writer. A new reader waits while a writer holds it or waits for it. The writer may lock it
/// again, for reading and for writing
class ReaderWriterLock {
public:
    constexpr ReaderWriterLock() = default;
    ReaderWriterLock(const ReaderWriterLock&) = delete;
    ReaderWriterLock& operator=(const ReaderWriterLock&) = delete;

    void LockRead();
    void UnlockRead();
    void LockWrite();
    void UnlockWrite();

private:
    std::atomic<uint32_t> m_State{0};
    std::atomic<uint32_t> m_Owner{0};
    uint32_t m_WriteCount = 0;
    std::atomic<uint32_t> m_Sequence{0};
};

class ConditionVariable {
public:
    constexpr ConditionVariable() = default;
    ConditionVariable(const ConditionVariable&) = delete;
    ConditionVariable& operator=(const ConditionVariable&) = delete;

    /// With `mutex` held, and held again on return. False: the time was up. It may return early: wait in a loop
    bool Wait(Mutex& mutex, int64_t timeoutNs = kForever);
    void Signal();
    void Broadcast();

private:
    std::atomic<uint32_t> m_Sequence{0};
    std::atomic<uint32_t> m_Waiters{0};
};

enum class EventReset : uint8_t {
    Manual,   ///< it stays set, and lets every waiter through
    Auto,     ///< a wait takes it: one waiter a Set
};

class Event {
public:
    constexpr Event() = default;
    constexpr explicit Event(EventReset reset) : m_Reset(reset) {}
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;

    void Reinitialize(EventReset reset, bool isSet);
    void Set();
    bool TryWait();
    /// False: the time was up. A timeout of 0 only looks
    bool Wait(int64_t timeoutNs = kForever);

private:
    std::atomic<uint32_t> m_State{0};   ///< 0 not set, 1 not set and slept on, 2 set
    EventReset m_Reset = EventReset::Manual;
};

/// A one-time start: the first caller runs it, the others sleep until it has returned
class Once {
public:
    constexpr Once() = default;
    Once(const Once&) = delete;
    Once& operator=(const Once&) = delete;

    template <typename F>
    void Run(F&& run) {
        if (m_State.load(std::memory_order_seq_cst) == kDone) return;
        if (Begin()) {
            run();
            End();
        }
    }

private:
    static constexpr uint32_t kDone = 3;   ///< (os_once_done reads it)

    /// True: the caller runs it. False: it has been run
    bool Begin();
    void End();

    std::atomic<uint32_t> m_State{0};
};

class ScopedLock {
public:
    explicit ScopedLock(Mutex& mutex) : m_Mutex(mutex) { m_Mutex.Lock(); }
    ~ScopedLock() { m_Mutex.Unlock(); }
    ScopedLock(const ScopedLock&) = delete;
    ScopedLock& operator=(const ScopedLock&) = delete;

private:
    Mutex& m_Mutex;
};

class ScopedReadLock {
public:
    explicit ScopedReadLock(ReaderWriterLock& lock) : m_Lock(lock) { m_Lock.LockRead(); }
    ~ScopedReadLock() { m_Lock.UnlockRead(); }
    ScopedReadLock(const ScopedReadLock&) = delete;
    ScopedReadLock& operator=(const ScopedReadLock&) = delete;

private:
    ReaderWriterLock& m_Lock;
};

class ScopedWriteLock {
public:
    explicit ScopedWriteLock(ReaderWriterLock& lock) : m_Lock(lock) { m_Lock.LockWrite(); }
    ~ScopedWriteLock() { m_Lock.UnlockWrite(); }
    ScopedWriteLock(const ScopedWriteLock&) = delete;
    ScopedWriteLock& operator=(const ScopedWriteLock&) = delete;

private:
    ReaderWriterLock& m_Lock;
};

}  // namespace host
