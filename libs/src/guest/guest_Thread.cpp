#include "guest/guest_Thread.h"

#include <cstdio>
#include <cstring>
#include <utility>

#include "guest/guest_FloatingPoint.h"
#include "guest/guest_Memory.h"
#include "guest/guest_Trace.h"
#include "guest_CallStacks.h"
#include "guest_Image.h"
#include "guest_Lifted.h"
#include "guest_ThreadPins.h"
#include "guest_ThreadStart.h"
#include "host/host_Log.h"
#include "ounce/ounce_SettingKeys.h"

namespace guest {

constinit void (*detail::g_pOnHostThreadMade)() = nullptr;

namespace {

namespace setting = ounce::setting;
using host::GetSettings;
using host::Log;

using Hex = unsigned long long;

/// Horizon's thread-local region, as the kernel and the SDK's nn::os use it
struct LocalRegion {
    uint8_t messageBuffer[0x100];
    uint8_t reserved100[0x10];
    uint32_t handle;          ///< SDK 22's InternalCriticalSection reads the holder here; SDK 21's in the ThreadType
    uint8_t reserved114[0xDC];
    uint64_t threadPointer;   ///< what the SDK's thread start hook sets up for thread-locals
    nn::os::ThreadType* pType;
};
static_assert(sizeof(LocalRegion) == 0x200);

/// nn::os::ThreadType, as far as the host knows it
struct ThreadTypeFields {
    uint8_t reserved0[0x1B0];
    uint32_t handle;   ///< the tag of the SDK's own locks (InternalCriticalSection)
};
constexpr uint64_t kThreadTypeSize = 0x400;

/// TPIDR_EL0 points into the middle of a block: main reads its one thread-local at TP+0x10 (local-exec, after AArch64's
/// 16-byte TCB), and what lies below it is room for what the SDK's musl keeps there
constexpr uint64_t kTlsBlockSize = 0x1000, kThreadPointerOffset = 0x800;

/// Lifted code nests a call of the PC's per guest call
constexpr size_t kHostStackSize = size_t{64} << 20;
constexpr int kMainPriority = 44;

class ThreadList {
public:
    void Add(Thread* pThread) {
        if (!TryAdd(pThread)) host::Fatal("threads: more than %d at once", kCapacity);   // (its report looks at the list)
    }
    void Remove(const Thread* pThread) {
        const host::ScopedWriteLock lock(m_Lock);
        for (int i = 0; i < m_Count; ++i) {
            if (m_pThreads[i] != pThread) continue;
            m_pThreads[i] = m_pThreads[--m_Count];
            return;
        }
    }
    int GetCount() {
        const host::ScopedReadLock lock(m_Lock);
        return m_Count;
    }
    template <typename F>
    void ForEach(F&& visit) {
        const host::ScopedReadLock lock(m_Lock);
        for (int i = 0; i < m_Count; ++i) visit(*m_pThreads[i]);
    }
    template <typename F>
    Thread* Find(F&& isWanted) {
        const host::ScopedReadLock lock(m_Lock);
        for (int i = 0; i < m_Count; ++i) {
            if (isWanted(*m_pThreads[i])) return m_pThreads[i];
        }
        return nullptr;
    }

private:
    static constexpr int kCapacity = 1024;

    bool TryAdd(Thread* pThread) {
        const host::ScopedWriteLock lock(m_Lock);
        if (m_Count == kCapacity) return false;
        m_pThreads[m_Count++] = pThread;
        return true;
    }

    host::ReaderWriterLock m_Lock;
    Thread* m_pThreads[kCapacity] = {};
    int m_Count = 0;
};
constinit ThreadList s_Threads;

/// The TLS blocks and local regions of the threads. Those of ended threads are given out again only once the system region's
/// fresh part is nearly used up: until then an address does not depend on which threads have ended
class ThreadBlocks {
public:
    struct Blocks {
        uint64_t tlsBlock, localRegion;
    };

    Blocks Take() {
        Memory& memory = GetMemory();
        Blocks blocks{};
        {
            const host::ScopedLock lock(m_Mutex);
            if (m_FirstFree != 0 && memory.GetSystemLeft() < kKeptForOthers) {
                blocks = {m_FirstFree, At<FreeBlock>(m_FirstFree).localRegion};
                m_FirstFree = At<FreeBlock>(m_FirstFree).next;
            }
        }
        if (blocks.tlsBlock == 0) return {memory.AllocateSystem(kTlsBlockSize, kTlsBlockSize), memory.AllocateSystem(sizeof(LocalRegion), sizeof(LocalRegion))};
        std::memset(reinterpret_cast<void*>(blocks.tlsBlock), 0, kTlsBlockSize);
        std::memset(reinterpret_cast<void*>(blocks.localRegion), 0, sizeof(LocalRegion));
        return blocks;
    }
    void GiveBack(const Blocks& blocks) {
        const host::ScopedLock lock(m_Mutex);
        At<FreeBlock>(blocks.tlsBlock) = {m_FirstFree, blocks.localRegion};
        m_FirstFree = blocks.tlsBlock;
    }

private:
    static constexpr uint64_t kKeptForOthers = 1 << 20;   ///< (what else is allocated there is small, and stays)

    /// What a free TLS block holds
    struct FreeBlock {
        uint64_t next, localRegion;
    };

    host::Mutex m_Mutex;
    uint64_t m_FirstFree = 0;   ///< a TLS block's address
};
constinit ThreadBlocks s_Blocks;

constinit thread_local Thread* t_pCurrent = nullptr;
constinit std::atomic<uint32_t> s_NextHandle{0x10001};
constexpr uint64_t kFirstId = 0x51;
constinit std::atomic<uint64_t> s_NextId{kFirstId};

uint32_t& HandleOf(nn::os::ThreadType* pType) { return reinterpret_cast<ThreadTypeFields*>(pType)->handle; }

/// What log.fp tells: a change of a thread's floating-point mode
void LogFpChange(uint64_t fpcr, uint32_t from, uint32_t to) {
    static constinit std::atomic<int> s_Logged{0};
    if (s_Logged.fetch_add(1, std::memory_order_relaxed) < 64) Log("fp: fpcr %#llx: mxcsr %#x -> %#x", static_cast<Hex>(fpcr), from, to);
}

}  // namespace

Thread* Thread::Current() { return t_pCurrent; }

Context* Thread::CurrentContext() {
    const Thread* pSelf = t_pCurrent;
    return pSelf ? pSelf->m_pContext.load(std::memory_order_relaxed) : nullptr;
}

int Thread::CopyCallFrames(uint64_t* pOut, int capacity) {
    const Context* pContext = CurrentContext();
    return pContext ? GetCallFrames(*pContext).Copy(pOut, capacity) : 0;
}

Thread* Thread::Find(const nn::os::ThreadType* pType) {
    return s_Threads.Find([&](const Thread& thread) { return thread.m_pType == pType; });
}
Thread* Thread::Find(ThreadHandle handle) {
    if (handle == ThreadHandle::Current) return t_pCurrent;
    return s_Threads.Find([&](const Thread& thread) { return thread.m_Handle == handle; });
}

Thread* Thread::FindHostThread(uint32_t id) {
    return s_Threads.Find([&](const Thread& thread) { return thread.m_HostThreadId.load(std::memory_order_relaxed) == id; });
}

void Thread::SetUp() {
    m_pOwnContext = new Context{};
    m_pContext.store(m_pOwnContext, std::memory_order_relaxed);
    m_Id = s_NextId.fetch_add(1, std::memory_order_relaxed);
    m_Handle = static_cast<ThreadHandle>(s_NextHandle.fetch_add(1, std::memory_order_relaxed));
    const ThreadBlocks::Blocks blocks = s_Blocks.Take();
    m_TlsBlock = blocks.tlsBlock;
    m_LocalRegion = blocks.localRegion;
    LocalRegion& region = At<LocalRegion>(m_LocalRegion);
    region.pType = m_pType;
    region.handle = static_cast<uint32_t>(m_Handle);
    HandleOf(m_pType) = static_cast<uint32_t>(m_Handle);
    m_pOwnContext->tpidr_el0 = m_TlsBlock + kThreadPointerOffset;
    m_pOwnContext->tpidrro_el0 = m_LocalRegion;
    m_pOwnContext->thread = this;
}

void Thread::Track() { s_Threads.Add(this); }

Thread* Thread::Create(const Start& start) {
    Thread* pThread = new Thread;
    pThread->m_pType = start.pType;
    pThread->m_Entry = start.entry;
    pThread->m_Argument = start.argument;
    pThread->m_StackBase = start.stackBase;
    pThread->m_StackSize = start.stackSize;
    pThread->m_Priority = start.priority;
    if (start.idealCore != kDefaultIdealCore && (start.idealCore < 0 || start.idealCore >= kCoreCount)) host::Fatal("a thread on core %d", start.idealCore);
    pThread->m_Placement = CorePlacement(start.idealCore);
    pThread->m_pOnEnd = start.pOnEnd;
    pThread->ResetName();
    pThread->SetUp();   // (FPCR 0, as the kernel starts a thread; the game sets FZ itself)
    pThread->Track();
    return pThread;
}

Thread* Thread::BecomeMain(uint64_t stackSize) {
    if (GetSettings().Get(setting::LOG_FP)) SetFpChangeLog(LogFpChange);
    Memory& memory = GetMemory();
    Thread* pThread = new Thread;
    pThread->m_pType = reinterpret_cast<nn::os::ThreadType*>(memory.AllocateSystem(kThreadTypeSize, 0x10));   // (the SDK has none yet)
    pThread->m_StackSize = stackSize;
    pThread->m_StackBase = memory.AllocateSystem(stackSize, 0x1000);
    pThread->m_Priority = kMainPriority;
    pThread->m_IsStarted = true;
    std::snprintf(pThread->m_Name, sizeof(pThread->m_Name), "MainThread");
    pThread->m_HostThread = host::ThreadRef::Current();
    pThread->m_HostThread->SetName(pThread->m_Name);
    PinThread(*pThread->m_HostThread, pThread->m_Name);
    pThread->SetUp();
    pThread->m_pOwnContext->x[31] = pThread->GetStackTop();
    t_pCurrent = pThread;
    pThread->m_HostThreadId = host::CurrentThreadId();
    t_pCorePlacement = &pThread->m_Placement;
    pThread->Track();
    return pThread;
}

/// The SDK's own thread entry calls a hook before the thread's function and one after it. The first is nnmusl's: it gives the
/// thread its TLS (a thread pointer with the DTV at TP+8, every module's TLS block). Without it every thread would share one
/// DTV, and so every thread_local
void Thread::CallHook(uint64_t hookAddress) {
    const uint64_t hook = hookAddress != 0 ? ImageWord(hookAddress) : 0;
    if (hook == 0) return;
    m_pOwnContext->x[0] = reinterpret_cast<uint64_t>(m_pType);
    a64_call_received(m_pOwnContext, hook);
}

void Thread::Main(void* pThread) {
    Thread& self = *static_cast<Thread*>(pThread);
    self.m_IsPlaced.Wait();   // (what it runs may name the thread, or have another join it)
    t_pCurrent = &self;
    self.m_HostThreadId = host::CurrentThreadId();
    t_pCorePlacement = &self.m_Placement;
    Context* pContext = self.m_pOwnContext;
    pContext->x[31] = self.GetStackTop();
    const Code entry = a64_fn_of(self.m_Entry);
    if (!entry) host::Fatal("thread %s: entry %#llx is not a function", self.m_Name, static_cast<Hex>(a64_guest_of(self.m_Entry)));
    a64_fpcr_sync(pContext);   // (a new thread of the PC's may inherit its creator's MXCSR)
    if (IsTracing()) Log("thread start: entry %#llx arg %#llx", static_cast<Hex>(a64_guest_of(self.m_Entry)), static_cast<Hex>(self.m_Argument));
    self.CallHook(hos_thread_start_hook);
    const LocalRegion& region = At<LocalRegion>(self.m_LocalRegion);
    if (hos_thread_start_hook != 0 && region.threadPointer != 0) pContext->tpidr_el0 = region.threadPointer;
    if (IsTracing() || GetSettings().Get(setting::LOG_TLS)) {
        Log("thread %s: TLS hook gave TP %#llx, DTV %#llx; ideal core %d mask %#llx priority %d", self.m_Name,
            static_cast<Hex>(pContext->tpidr_el0), static_cast<Hex>(At<uint64_t>(pContext->tpidr_el0 + 8)), self.GetPlacement().GetIdealCore(),
            static_cast<Hex>(self.GetPlacement().GetMask()), self.m_Priority);
    }
    pContext->x[31] = self.GetStackTop();
    pContext->x[0] = self.m_Argument;
    pContext->x[30] = 0;
    entry(pContext);
    if (self.m_pOnEnd) self.m_pOnEnd(self);
    self.CallHook(hos_thread_exit_hook);
    detail::FreeCallStacks();
    self.m_HostThreadId = 0;   // (the PC gives the number to another)
    if (IsTracing()) Log("thread exit");
}

void Thread::Run() {
    if (m_IsStarted) return;
    m_IsStarted = true;
    host::ThreadRef hostThread = host::ThreadRef::Start(Main, this, kHostStackSize, m_Name);
    if (detail::g_pOnHostThreadMade) detail::g_pOnHostThreadMade();
    m_HostThread = std::move(hostThread);
    if (!m_HostThread) host::Fatal("thread start failed for %s", m_Name);
    PinThread(*m_HostThread, m_Name);
    m_IsPlaced.Set();
}

void Thread::Join() {
    if (!m_HostThread) return;
    // (a freeze after a load was one thread joining another for good: a join of over 10 s says who joins whom, once)
    if (m_HostThread->Join(10000000000)) return;
    Log("thread %s: joining %s for 10 s", t_pCurrent ? t_pCurrent->m_Name : "?", m_Name);
    m_HostThread->Join();
}

void Thread::Destroy(Thread* pThread) {
    s_Threads.Remove(pThread);
    GetMemory().ForgetThread(pThread->m_Id);
    s_Blocks.GiveBack({pThread->m_TlsBlock, pThread->m_LocalRegion});
    delete pThread->m_pOwnContext;
    delete pThread;
}

ThreadCounts Thread::GetCounts() { return {s_NextId.load(std::memory_order_relaxed) - kFirstId, s_Threads.GetCount()}; }

void Thread::AdoptType() {
    nn::os::ThreadType* pType = At<LocalRegion>(m_LocalRegion).pType;
    if (!pType || pType == m_pType) return;
    m_pType = pType;
    HandleOf(pType) = static_cast<uint32_t>(m_Handle);
}

uint8_t* Thread::GetLocalRegion() const { return reinterpret_cast<uint8_t*>(m_LocalRegion); }

void Thread::ResetName() {
    char name[sizeof(m_Name)] = "MainThread";
    if (m_Entry != 0) std::snprintf(name, sizeof(name), "Thread_%llx", static_cast<Hex>(m_Entry));
    SetName(name);
}

void Thread::SetName(const char* pName) {
    std::snprintf(m_Name, sizeof(m_Name), "%s", pName);
    if (!m_HostThread) return;
    m_HostThread->SetName(m_Name);
    PinThread(*m_HostThread, m_Name);
}

int Thread::SetPriority(int priority) {
    if (IsTracing()) Log("ChangeThreadPriority %s: %d (was %d)", m_Name, priority, m_Priority);
    return std::exchange(m_Priority, priority);
}

KernelResult Thread::SetPlacement(int idealCore, uint64_t mask) {
    if (IsTracing()) {
        Log("SetThreadCoreMask %s: ideal %d mask %#llx (was %d, %#llx)", m_Name, idealCore, static_cast<Hex>(mask), GetPlacement().GetIdealCore(),
            static_cast<Hex>(GetPlacement().GetMask()));
    }
    CorePlacement old = m_Placement.load(std::memory_order_relaxed), placement;
    do {
        placement = old;
        const KernelResult result = placement.Set(idealCore, mask);
        if (result != KernelResult::Success) return result;
    } while (!m_Placement.compare_exchange_weak(old, placement, std::memory_order_relaxed));
    return KernelResult::Success;
}

int Thread::AskCurrentCore(ReturnAddress caller) {
    Thread* pSelf = t_pCurrent;
    if (!pSelf) return 0;
    if (pSelf->m_CoreAsks.count++ == 0) pSelf->m_CoreAsks.first = caller;
    pSelf->m_CoreAsks.last = caller;
    return pSelf->GetPlacement().GetCore();
}

// ---- the reports ----

void Thread::LogPlacement() const {
    Log("thread %s: priority %d, ideal %d, mask %#llx, core %d; asked its core %lld times (first lr %#llx, last %#llx)", m_Name, m_Priority,
        GetPlacement().GetIdealCore(), static_cast<Hex>(GetPlacement().GetMask()), GetPlacement().GetCore(), static_cast<long long>(m_CoreAsks.count),
        static_cast<Hex>(m_CoreAsks.first), static_cast<Hex>(m_CoreAsks.last));
}

namespace {

/// The text at the address, 6 characters or more of ASCII, the first 48 of them; null: none
const char* FindText(uint64_t address) {
    const char* pText = reinterpret_cast<const char*>(address);
    int length = 0;
    while (length < 48 && pText[length] >= 0x20 && pText[length] < 0x7f) ++length;
    return length >= 6 && (length == 48 || pText[length] == 0) ? pText : nullptr;
}

}  // namespace

void Thread::LogState() const {
    const Context& context = *m_pOwnContext;
    char frames[400] = "";
    int length = 0;
    uint64_t chain[13];
    const int count = GetCallFrames(context).Copy(chain, 13);
    for (int i = 1; i < count && length < static_cast<int>(sizeof(frames)) - 24; ++i) {
        length += std::snprintf(frames + length, sizeof(frames) - static_cast<size_t>(length), " %#llx", static_cast<Hex>(chain[i]));
    }
    Log("thread %-24s lr %#llx sp %#llx x0 %#llx; frames%s", m_Name, static_cast<Hex>(context.x[30]), static_cast<Hex>(context.x[31]),
        static_cast<Hex>(a64_guest_of(context.x[0])), frames);
    // The text that a register, or the word it points to, leads to
    for (int i = 0; i < 29; ++i) {
        uint64_t value = context.x[i];
        for (int hop = 0; hop < 2 && value > 0x100000 && GetMemory().Contains(value, 64); ++hop, value = At<uint64_t>(value)) {
            const char* pText = FindText(value);
            if (!pText) continue;
            Log("thread %s:   x%d %#llx -> \"%.48s\"", m_Name, i, static_cast<Hex>(context.x[i]), pText);
            break;
        }
    }
}

void Thread::LogAll() {
    s_Threads.ForEach([](const Thread& thread) { thread.LogPlacement(); });
    s_Threads.ForEach([](const Thread& thread) { thread.LogState(); });
}

void Thread::LogHandles() {
    // (lr and x0: the thread's last call out of lifted code; in a wait, which game code waits on what)
    s_Threads.ForEach([](const Thread& thread) {
        const uint64_t* x = thread.m_pOwnContext->x;
        Log("kernel:   handle %#x = %s: lr %#llx x0 %#llx x19 %#llx x20 %#llx x21 %#llx x22 %#llx", static_cast<uint32_t>(thread.m_Handle),
            thread.m_Name, static_cast<Hex>(x[30]), static_cast<Hex>(x[0]), static_cast<Hex>(x[19]), static_cast<Hex>(x[20]),
            static_cast<Hex>(x[21]), static_cast<Hex>(x[22]));
    });
}

}  // namespace guest
