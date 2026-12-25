#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <utility>

#include "host/host_Mutex.h"

namespace host {

namespace detail {
/// The calling thread's id once it has asked for it; 0 before
extern constinit thread_local uint32_t t_ThreadId;
uint32_t ReadThreadId();
}  // namespace detail

/// The calling thread's id, the system's. Every lock asks for it: a load after a thread's first call
inline uint32_t CurrentThreadId() {
    const uint32_t id = detail::t_ThreadId;
    return id != 0 ? id : detail::ReadThreadId();
}
/// The CPU time the calling thread has used
int64_t CurrentThreadCpuNs();
/// Called on each thread host starts from now on, before its entry, with its name (one listener; nullptr: none)
using ThreadStartListener = void (*)(const char* pName);
void SetThreadStartListener(ThreadStartListener listener);

enum class ThreadPriority : int { Idle = -3, Lowest = -2, Below = -1, Normal = 0, Above = 1, Highest = 2 };

/// A thread of the process, one started here or any other (Current). It lives as long as something refers to it, also
/// after the thread has ended
class Thread {
public:
    using Entry = void (*)(void* pArgument);

    /// The calling thread's, its own reference: Retain to keep it
    static Thread& Current();
    /// Ends the calling thread
    [[noreturn]] static void Exit();

    void Retain();
    void Release();

    /// False: it has not ended yet
    bool Join(int64_t timeoutNs = kForever) { return m_Ended.Wait(timeoutNs); }
    /// Its id; waits until it has started
    uint32_t GetId();
    void SetName(const char* pName);
    void CopyName(char* pOut, size_t capacity) const;
    /// Whether it took. Linux: nice values, and raising one back needs the system's leave
    bool SetPriority(ThreadPriority priority);
    /// The one last set that took
    ThreadPriority GetPriority() const { return m_Priority; }
    /// The mask it had; 0 when refused
    uint64_t SetAffinity(uint64_t mask);

private:
    friend class ThreadRef;
    friend struct ThreadStart;   // (the system's entry function, host_Thread.<system>.cpp)

    Thread() = default;
    ~Thread() = default;

    /// Tells the listener and runs the entry
    void Run();
    /// Tells the joiners and gives the thread's own reference back
    static void Finish();
    /// Keeps what the calling thread has used, for VisitEndedThreads
    static void NoteEnd(const char* pName, int64_t cpuNs, int64_t readyNs);
    void Destroy();

    uintptr_t m_Handle = 0;   ///< pthread_t; Windows: a HANDLE of its own
    std::atomic<uint32_t> m_Id{0};
    Event m_Ended;
    std::atomic<int> m_References{0};
    ThreadPriority m_Priority = ThreadPriority::Normal;
    Entry m_Entry = nullptr;   ///< (null: not started here)
    void* m_pArgument = nullptr;
    char m_Name[64] = {};
};

/// A reference to a thread
class ThreadRef {
public:
    /// A new thread that runs entry(pArgument), its stack of `stackSize` bytes (0: 8 MB); empty when it could not be made
    static ThreadRef Start(Thread::Entry entry, void* pArgument, size_t stackSize, const char* pName);
    /// The same for a method of an object, which outlives the thread: StartMethod<&T::Run>(this, ...)
    template <auto kMethod, typename T>
    static ThreadRef StartMethod(T* pObject, size_t stackSize, const char* pName) {
        return Start([](void* pSelf) { (static_cast<T*>(pSelf)->*kMethod)(); }, pObject, stackSize, pName);
    }

    /// The calling thread, also one not started here
    static ThreadRef Current() {
        Thread& self = Thread::Current();
        self.Retain();
        return ThreadRef(&self);
    }

    ThreadRef() = default;
    ThreadRef(ThreadRef&& other) noexcept : m_pThread(std::exchange(other.m_pThread, nullptr)) {}
    ThreadRef& operator=(ThreadRef&& other) noexcept {
        std::swap(m_pThread, other.m_pThread);
        return *this;
    }
    /// The thread goes on
    ~ThreadRef() {
        if (m_pThread) m_pThread->Release();
    }

    explicit operator bool() const { return m_pThread != nullptr; }
    Thread* operator->() const { return m_pThread; }
    Thread& operator*() const { return *m_pThread; }
    /// The reference is the caller's to Release
    Thread* Detach() { return std::exchange(m_pThread, nullptr); }

private:
    explicit ThreadRef(Thread* pThread) : m_pThread(pThread) {}

    Thread* m_pThread = nullptr;
};

/// What a thread of the process has used
struct ThreadUse {
    uint32_t id;
    const char* pName;
    int64_t cpuNs;
    int64_t readyNs;   ///< it was ready to run and had no core; below 0: the system does not say (Windows)
};
/// Calls visit(pContext, use) for every thread of the process, also those not started here: how many
int VisitThreads(void (*visit)(void* pContext, const ThreadUse& use), void* pContext);
/// The same for the threads started here that have ended, those of a name (without its trailing digits) together, their id 0
int VisitEndedThreads(void (*visit)(void* pContext, const ThreadUse& use), void* pContext);
/// A name's length without its trailing digits, spaces, '_' and '-'
size_t GetGroupNameLength(const char* pName);

/// Logical processors online
int GetProcessorCount();
/// The processors the process may use, as it started, a bit each
uint64_t GetProcessAffinity();
/// A mask a physical core (its SMT siblings), at most `capacity` of them written: how many cores there are
int GetCoreMasks(uint64_t* pMasks, int capacity);

}  // namespace host
