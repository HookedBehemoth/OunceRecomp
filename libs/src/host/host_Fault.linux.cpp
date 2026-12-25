#include "host/host_Fault.h"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <iterator>
#include <new>
#include <ucontext.h>

#include "host/host_Mutex.h"
#include "host_FaultHandlers.h"
#include "host_SignalStack.h"
#include "host_WatchCallbacks.h"

namespace host {

namespace {

constinit FaultHandlers s_Handlers;
constinit std::atomic<WatchFaultCallback> s_WatchFault{nullptr};
constinit std::atomic<KernelWriteCallback> s_BeforeKernelWrite{nullptr};
struct sigaction s_Previous[32];

// (StepAfterFault: the thread's request from a handler, then the step in flight. SIGTRAP is taken once a step is asked)
struct Step {
    void (*done)(void* pArgument);
    void* pArgument;
    bool isAsked;
    bool isRunning;
};
constinit thread_local Step t_Step{};
#if defined(__x86_64__)
constexpr greg_t kTrapFlag = 0x100;
#endif

void OnSignal(int signal, siginfo_t* pInfo, void* pContext);

void Install(int signal) {
    struct sigaction action {};
    action.sa_sigaction = OnSignal;
    action.sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    sigaction(signal, &action, &s_Previous[signal]);
}

FaultKind ToKind(int signal) {
    switch (signal) {
        case SIGSEGV:
        case SIGBUS: return FaultKind::Access;
        case SIGILL: return FaultKind::IllegalInstruction;
        case SIGFPE: return FaultKind::DivideByZero;
        case SIGABRT: return FaultKind::Abort;
        default: return FaultKind::Trap;
    }
}

Fault ReadFault(int signal, const siginfo_t& info, const ucontext_t& context) {
    Fault fault{ToKind(signal), false, 0, 0};
#if defined(__x86_64__)
    fault.pc = static_cast<uintptr_t>(context.uc_mcontext.gregs[REG_RIP]);
    if (fault.kind == FaultKind::Access) fault.isWrite = (context.uc_mcontext.gregs[REG_ERR] & 2) != 0;
#elif defined(__aarch64__)
    fault.pc = static_cast<uintptr_t>(context.uc_mcontext.pc);
#endif
    if (fault.kind == FaultKind::Access) fault.address = reinterpret_cast<uintptr_t>(info.si_addr);
    return fault;
}

/// Not ours: whoever had the signal before, else the default (the fault comes again and ends the process)
void PassOn(int signal, siginfo_t* pInfo, void* pContext) {
    const struct sigaction& previous = s_Previous[signal];
    if ((previous.sa_flags & SA_SIGINFO) != 0 && previous.sa_sigaction) {
        previous.sa_sigaction(signal, pInfo, pContext);
        return;
    }
    if (previous.sa_handler != SIG_IGN && previous.sa_handler != SIG_DFL && previous.sa_handler) {
        previous.sa_handler(signal);
        return;
    }
    std::signal(signal, SIG_DFL);
    // (abort() raises again by itself; a SIGABRT sent from outside would otherwise be returned from)
    if (signal == SIGABRT) raise(SIGABRT);
}

void Handle(int signal, siginfo_t* pInfo, void* pContext) {
    ucontext_t& context = *static_cast<ucontext_t*>(pContext);
#if defined(__x86_64__)
    if (signal == SIGTRAP && t_Step.isRunning) {   // (the step done: the trap flag off, the handler told)
        t_Step.isRunning = false;
        context.uc_mcontext.gregs[REG_EFL] &= ~kTrapFlag;
        t_Step.done(t_Step.pArgument);
        return;
    }
    t_Step.isAsked = false;   // (a request no resume followed)
#endif
    const Fault fault = ReadFault(signal, *pInfo, context);
    if (fault.kind != FaultKind::Abort) {
        const WatchFaultCallback watch = s_WatchFault.load(std::memory_order_acquire);
        if (watch && watch(fault) == FaultAnswer::Resume) return;
        if (s_Handlers.Ask(fault) == FaultAnswer::Resume) {
#if defined(__x86_64__)
            if (t_Step.isAsked) {
                t_Step.isAsked = false;
                t_Step.isRunning = true;
                context.uc_mcontext.gregs[REG_EFL] |= kTrapFlag;
            }
#endif
            return;
        }
    }
    if (s_Handlers.AskLast(fault) == FaultAnswer::Resume) return;
    PassOn(signal, pInfo, pContext);
}

void OnSignal(int signal, siginfo_t* pInfo, void* pContext) {   // (errno kept for the code the fault interrupted)
    const int savedErrno = errno;
    Handle(signal, pInfo, pContext);
    errno = savedErrno;
}

}  // namespace

void InstallFaultHandling() {
    static constinit Once s_Once;
    s_Once.Run([] {
        InstallSignalStack();   // (the installing thread's, usually the main thread's)
        for (const int signal : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) Install(signal);
    });
}

void AddFaultHandler(FaultHandler handler, uintptr_t data, FaultOrder order) {
    InstallFaultHandling();
    s_Handlers.Add(handler, data, order);
}

void SetLastFaultHandler(FaultHandler handler, uintptr_t data) {
    InstallFaultHandling();
    s_Handlers.SetLast(handler, data);
}

void SetWatchCallbacks(WatchFaultCallback onFault, KernelWriteCallback beforeKernelWrite) {
    InstallFaultHandling();
    s_BeforeKernelWrite.store(beforeKernelWrite, std::memory_order_release);
    s_WatchFault.store(onFault, std::memory_order_release);
}

KernelWriteCallback GetKernelWriteCallback() { return s_BeforeKernelWrite.load(std::memory_order_acquire); }

bool StepAfterFault(void (*done)(void* pArgument), void* pArgument) {
#if defined(__x86_64__)
    static constinit std::atomic<bool> s_IsInstalled{false};
    if (!s_IsInstalled.exchange(true, std::memory_order_acq_rel)) Install(SIGTRAP);   // (sigaction: async-signal-safe)
    t_Step = {done, pArgument, true, t_Step.isRunning};
    return true;
#else
    (void)done, (void)pArgument;
    return false;
#endif
}

namespace {

constexpr size_t kSignalStackSize = size_t{64} << 10;

}  // namespace

void* InstallSignalStack() {
    stack_t old;
    if (sigaltstack(nullptr, &old) == 0 && (old.ss_flags & SS_DISABLE) == 0) return nullptr;
    stack_t stack{};
    stack.ss_sp = std::malloc(kSignalStackSize);
    stack.ss_size = kSignalStackSize;
    if (!stack.ss_sp || sigaltstack(&stack, nullptr) != 0) {
        std::free(stack.ss_sp);
        return nullptr;
    }
    return stack.ss_sp;
}

void RemoveSignalStack(void* pStack) {
    if (!pStack) return;
    stack_t stack{};
    stack.ss_flags = SS_DISABLE;
    sigaltstack(&stack, nullptr);
    std::free(pStack);
}

}  // namespace host
