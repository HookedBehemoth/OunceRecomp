#include "host/host_Fiber.h"

#include <cstdint>
#include <new>
#include <sys/mman.h>
#include <ucontext.h>

#include "host/host_Thread.h"

namespace host {

struct Fiber::Context {
    ucontext_t registers;
    void* pStack;
    size_t stackSize;
};

namespace {

constinit thread_local Fiber* t_pRunning = nullptr;
constexpr size_t kGuardSize = 4096;

}  // namespace

Fiber* Fiber::FromThread() {
    if (!t_pRunning) {
        t_pRunning = new Fiber;
        t_pRunning->m_pContext = new Context{};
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
    void* pStack = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_STACK, -1, 0);
    if (pStack == MAP_FAILED) return nullptr;
    mprotect(pStack, kGuardSize, PROT_NONE);

    Fiber* pFiber = new Fiber;
    pFiber->m_Entry = entry;
    pFiber->m_pArgument = pArgument;
    pFiber->m_pContext = new Context{};
    Context& context = *pFiber->m_pContext;
    context.pStack = pStack;
    context.stackSize = size;
    getcontext(&context.registers);
    context.registers.uc_stack.ss_sp = pStack;
    context.registers.uc_stack.ss_size = size;
    context.registers.uc_link = nullptr;
    // (makecontext passes ints: the pointer in two halves)
    void (*start)(unsigned, unsigned) = [](unsigned low, unsigned high) {
        Run(reinterpret_cast<Fiber*>(static_cast<uintptr_t>(high) << 32 | low));
    };
    const uint64_t address = reinterpret_cast<uintptr_t>(pFiber);
    makecontext(&context.registers, reinterpret_cast<void (*)()>(start), 2, static_cast<unsigned>(address),
                static_cast<unsigned>(address >> 32));
    return pFiber;
}

void Fiber::Switch() {
    Fiber* pFrom = t_pRunning;
    if (!pFrom || pFrom == this) return;
    t_pRunning = this;
    swapcontext(&pFrom->m_pContext->registers, &m_pContext->registers);
}

void Fiber::Destroy(Fiber* pFiber) {
    if (!pFiber) return;
    if (pFiber == t_pRunning) Thread::Exit();
    if (pFiber->m_pContext->pStack) munmap(pFiber->m_pContext->pStack, pFiber->m_pContext->stackSize);
    delete pFiber->m_pContext;
    delete pFiber;
}

}  // namespace host
