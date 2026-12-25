#pragma once

#include <atomic>
#include <cstdint>

#include "guest/guest_Context.h"
#include "guest/guest_CorePlacement.h"
#include "host/host_Mutex.h"
#include "host/host_Thread.h"

namespace nn::os {
struct ThreadType;
}

namespace host {
class Fiber;
}

namespace guest {

/// Horizon's name for a thread: unique, and what the SDK's locks are tagged with
enum class ThreadHandle : uint32_t {
    None = 0,
    Current = 0xFFFF8000,   ///< the calling thread, whichever it is
};

struct ThreadCounts {
    uint64_t made;   ///< since the start
    int alive;       ///< not yet destroyed
};

/// A thread of the guest: a thread of the PC's, with a context and the thread-local memory the SDK expects. A thread lives
/// from Create to Destroy
class Thread {
public:
    struct Start {
        nn::os::ThreadType* pType;   ///< the SDK's object for it, in the guest's memory
        uint64_t entry;              ///< a code pointer: void (*)(void* argument)
        uint64_t argument;
        uint64_t stackBase, stackSize;
        int priority;
        int idealCore;
        void (*pOnEnd)(Thread& thread) = nullptr;   ///< on the thread, when its function has returned
    };

    /// The calling thread's; null on a thread of the PC's
    static Thread* Current();
    /// The context running on the calling thread: a fiber's, or the thread's own; null on a thread of the PC's
    static Context* CurrentContext();
    /// The return addresses of the calling thread's frames, innermost first (CallFrames::Copy); none on a thread of the PC's
    static int CopyCallFrames(uint64_t* pOut, int capacity);
    static Thread* Find(const nn::os::ThreadType* pType);
    static Thread* Find(ThreadHandle handle);
    /// By the PC's number of it (host::CurrentThreadId), while its function runs
    static Thread* FindHostThread(uint32_t id);
    /// To the log: every thread's placement, its registers as of its last call out of lifted code, and the texts they lead to
    static void LogAll();
    /// To the log: every thread's handle, the tag of the locks it holds
    static void LogHandles();

    static Thread* Create(const Start& start);
    /// The calling thread becomes the guest's main thread, its stack `stackSize` bytes
    static Thread* BecomeMain(uint64_t stackSize);
    /// Starts it; nothing when it has been
    void Run();
    void Join();
    /// Whether a Join would return at once
    bool TryJoin() { return !m_HostThread || m_HostThread->Join(0); }
    /// It has ended, or was never run
    static void Destroy(Thread* pThread);
    static ThreadCounts GetCounts();

    /// Its function has returned (nn::os says so, in pOnEnd)
    bool HasEnded() const { return m_HasEnded.load(std::memory_order_acquire); }
    void SetEnded() { m_HasEnded.store(true); }

    uint64_t GetId() const { return m_Id; }
    ThreadHandle GetHandle() const { return m_Handle; }
    nn::os::ThreadType* GetType() const { return m_pType; }
    /// nn::os::Initialize gave the main thread an object of the SDK's own: that one is it from now on, for the host too
    void AdoptType();
    const char* GetName() const { return m_Name; }
    void SetName(const char* pName);
    /// The one it was made with
    void ResetName();
    uint64_t GetStackBase() const { return m_StackBase; }
    uint64_t GetStackSize() const { return m_StackSize; }
    /// Horizon's thread-local region (TPIDRRO_EL0): the message buffer first
    uint8_t* GetLocalRegion() const;

    /// The guest's (lower is better); the PC's threads run at one priority. The old one
    int SetPriority(int priority);
    int GetPriority() const { return m_Priority; }
    /// CorePlacement::Set
    KernelResult SetPlacement(int idealCore, uint64_t mask);
    CorePlacement GetPlacement() const { return m_Placement.load(std::memory_order_relaxed); }
    /// The core the calling thread is told it runs on. OoT's sead thread entry (sead_thread_entry) keeps a one-core thread's
    /// number + 1 in a TLS slot at its start, and 324 call sites read that slot, falling back to asking: so such a thread
    /// asks once. The asks are counted by caller (LogAll)
    static int AskCurrentCore(ReturnAddress caller);

    // The kernel's part (guest_Kernel.cpp)
    /// Blocks the calling thread, this one, until a Wake; one Wake lets one wait through. False: the time was up
    bool WaitForWake(int64_t timeoutNs) { return m_Wake.Wait(timeoutNs); }
    void Wake() { m_Wake.Set(); }

private:
    friend class Fiber;

    Thread() = default;
    ~Thread() = default;

    void SetUp();
    void Track();
    static void Main(void* pThread);
    void CallHook(uint64_t hookAddress);
    uint64_t GetStackTop() const { return (m_StackBase + m_StackSize) & ~uint64_t{15}; }
    void LogPlacement() const;
    void LogState() const;

    Context* m_pOwnContext = nullptr;
    std::atomic<Context*> m_pContext{nullptr};   ///< the one running on it: a fiber's, or its own
    host::Fiber* m_pHostFiber = nullptr;   ///< the thread's own frames, once it has switched to a fiber

    nn::os::ThreadType* m_pType = nullptr;
    uint64_t m_Entry = 0, m_Argument = 0;
    uint64_t m_StackBase = 0, m_StackSize = 0;
    uint64_t m_TlsBlock = 0, m_LocalRegion = 0;
    uint64_t m_Id = 0;
    ThreadHandle m_Handle = ThreadHandle::None;
    int m_Priority = 0;
    std::atomic<CorePlacement> m_Placement{};   ///< (other threads place it while it runs)
    char m_Name[48] = {};
    std::atomic<uint32_t> m_HostThreadId{0};
    host::ThreadRef m_HostThread;
    host::Event m_IsPlaced{host::EventReset::Auto};   ///< m_HostThread is set and pinned: the thread may run
    bool m_IsStarted = false;
    std::atomic<bool> m_HasEnded{false};
    void (*m_pOnEnd)(Thread& thread) = nullptr;
    host::Event m_Wake{host::EventReset::Auto};

    struct {
        int64_t count = 0;
        ReturnAddress first{}, last{};
    } m_CoreAsks;
};

}  // namespace guest
