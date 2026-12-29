#include "guest/guest_Fiber.h"

#include <cstring>

#include "guest/guest_Call.h"
#include "guest/guest_Thread.h"
#include "guest/guest_Trace.h"
#include "guest_Lifted.h"
#include "host/host_Log.h"

namespace guest {

namespace {

using Hex = unsigned long long;

constexpr size_t kHostStackSize = size_t{64} << 20;

constinit host::ReaderWriterLock s_Lock;
constinit Fiber* s_pFirst = nullptr;   // (under s_Lock)

// (the thread looked up anew: a fiber may be back on another)
[[gnu::noinline]] void SetCallSite(const HosCallSite& site) { hos_call_site = site; }

}  // namespace

Fiber::Fiber(nn::os::FiberType* pType) : m_pContext(new Context{}) { m_Start.pType = pType; }

Fiber* Fiber::Find(const nn::os::FiberType* pType) {
    const host::ScopedReadLock lock(s_Lock);
    Fiber* pFiber = s_pFirst;
    while (pFiber && pFiber->m_Start.pType != pType) pFiber = pFiber->m_pNext;
    return pFiber;
}

Fiber* Fiber::Current() {
    const Context* pContext = Thread::CurrentContext();
    const host::ScopedReadLock lock(s_Lock);
    Fiber* pFiber = s_pFirst;
    while (pFiber && pFiber->m_pContext != pContext) pFiber = pFiber->m_pNext;
    return pFiber;
}

void Fiber::Initialize(const Start& start) {
    Fiber* pFiber = Find(start.pType);
    if (!pFiber) {
        pFiber = new Fiber(start.pType);
        const host::ScopedWriteLock lock(s_Lock);
        pFiber->m_pNext = s_pFirst;
        s_pFirst = pFiber;
    } else if (pFiber->m_pHostFiber) {
        host::Fiber::Destroy(pFiber->m_pHostFiber);
    }
    *pFiber->m_pContext = {};
    pFiber->m_Start = start;
    pFiber->m_IsStarted = pFiber->m_IsDone = false;
    pFiber->m_pHostFiber = host::Fiber::Create(kHostStackSize, Main, pFiber);
    if (!pFiber->m_pHostFiber) host::Fatal("the host fiber could not be made");
    static constinit std::atomic<int> s_Logged{0};
    if (s_Logged.fetch_add(1, std::memory_order_relaxed) < 8 || IsTracing()) {
        host::Log("fiber %p: function %#llx arg %#llx stack %#llx+%#llx", static_cast<void*>(start.pType), static_cast<Hex>(a64_guest_of(start.function)),
                  static_cast<Hex>(start.argument), static_cast<Hex>(start.stackBase), static_cast<Hex>(start.stackSize));
    }
}

void Fiber::Finalize() {
    if (!m_pHostFiber || Thread::CurrentContext() == m_pContext) return;
    host::Fiber::Destroy(m_pHostFiber);
    m_pHostFiber = nullptr;
    m_IsDone = true;
}

void Fiber::Main(void* pFiber) {
    Fiber& self = *static_cast<Fiber*>(pFiber);
    Context* pContext = self.m_pContext;
    a64_fpcr_sync(pContext);   // (the FPCR it took over at its first switch: a new fiber of the PC's starts from another MXCSR)
    const uint64_t top = (self.m_Start.stackBase + self.m_Start.stackSize) & ~uint64_t{15};
    const auto* pNextType = reinterpret_cast<const nn::os::FiberType*>(RunFromTop(self.m_Start.function, self.m_Start.argument, top));
    self.m_IsDone = true;
    Fiber* pNext = pNextType ? Find(pNextType) : nullptr;   // (null: back to the thread's own context, as nn::os does)
    if (pNextType && !pNext) {
        host::Fatal("fiber %p returned %p: not an initialized fiber", static_cast<const void*>(self.m_Start.pType), static_cast<const void*>(pNextType));
    }
    Switch(pNext);
    host::Fatal("fiber %p: switched to after it returned", static_cast<const void*>(self.m_Start.pType));
}

void Fiber::Switch(Fiber* pTo) {
    Thread& thread = *Thread::Current();
    if (!thread.m_pHostFiber) {
        thread.m_pHostFiber = host::Fiber::FromThread();
        if (!thread.m_pHostFiber) host::Fatal("the thread's host fiber could not be made");
    }
    Context* pFrom = thread.m_pContext.load(std::memory_order_relaxed);
    Context* pContext = pTo ? pTo->m_pContext : thread.m_pOwnContext;
    if (pContext == pFrom) return;
    if (pTo) {
        if (pTo->m_IsDone) host::Fatal("SwitchToFiber(%p): that fiber has returned", static_cast<const void*>(pTo->m_Start.pType));
        if (!pTo->m_IsStarted) {   // (the floating-point state it takes over from the thread)
            pTo->m_IsStarted = true;
            pContext->fpcr = pFrom->fpcr;
            pContext->fpsr = pFrom->fpsr;
        }
    }
    // The running thread's identity, whoever ran this context last
    pContext->tpidr_el0 = thread.m_pOwnContext->tpidr_el0;
    pContext->tpidrro_el0 = thread.m_pOwnContext->tpidrro_el0;
    pContext->thread = thread.m_pOwnContext->thread;
    thread.m_pContext.store(pContext, std::memory_order_relaxed);
    const HosCallSite site = hos_call_site;
    (pTo ? pTo->m_pHostFiber : thread.m_pHostFiber)->Switch();
    SetCallSite(site);
    // Back in pFrom, maybe on another thread, whose identity it has: the switch that led here gave it. Not every system's
    // fiber switch keeps MXCSR, and the other context may have changed it
    a64_fpcr_sync(pFrom);
}

}  // namespace guest
