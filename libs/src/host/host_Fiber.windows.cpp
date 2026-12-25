#include "host/host_Fiber.h"

#include <new>

#include "host/host_Thread.h"
#include "host_Windows.h"

namespace host {

struct Fiber::Context {
    void* pFiber;
    bool isThread;   ///< the thread's own, made by ConvertThreadToFiber
};

namespace {

constinit thread_local Fiber* t_pRunning = nullptr;

}  // namespace

Fiber* Fiber::FromThread() {
    if (!t_pRunning) {
        t_pRunning = new Fiber;
        t_pRunning->m_pContext = new Context{IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiber(nullptr), true};
    }
    return t_pRunning;
}

void Fiber::Run(Fiber* pFiber) {
    pFiber->m_Entry(pFiber->m_pArgument);
    Thread::Exit();
}

Fiber* Fiber::Create(size_t stackSize, Entry entry, void* pArgument) {
    constexpr size_t kLeast = size_t{1} << 20;
    const size_t size = ((stackSize < kLeast ? kLeast : stackSize) + 0xffff) & ~size_t{0xffff};
    Fiber* pFiber = new Fiber;
    pFiber->m_Entry = entry;
    pFiber->m_pArgument = pArgument;
    void (WINAPI *start)(void*) = [](void* pSelf) { Run(static_cast<Fiber*>(pSelf)); };
    void* pSystemFiber = CreateFiberEx(64 << 10, size, FIBER_FLAG_FLOAT_SWITCH, start, pFiber);
    if (!pSystemFiber) {
        delete pFiber;
        return nullptr;
    }
    pFiber->m_pContext = new Context{pSystemFiber, false};
    return pFiber;
}

void Fiber::Switch() {
    if (!t_pRunning || t_pRunning == this) return;
    t_pRunning = this;
    SwitchToFiber(m_pContext->pFiber);
}

void Fiber::Destroy(Fiber* pFiber) {
    if (!pFiber) return;
    if (pFiber == t_pRunning) Thread::Exit();
    if (!pFiber->m_pContext->isThread) DeleteFiber(pFiber->m_pContext->pFiber);
    delete pFiber->m_pContext;
    delete pFiber;
}

}  // namespace host
