#include "nn/os/os_ConditionVariable.h"

#include <atomic>
#include <cstring>

#include "host/host_Mutex.h"
#include "os_Futex.h"
#include "os_ObjectState.h"

// A signalled thread has the mutex next: at once when it is free, else from its holder's unlock, before any thread that asks
// for it later. So does the SDK's kernel, and its code relies on it: movie::detail::VideoDecoderEventManager::Resume signals
// and unlocks, and Stop then takes the mutex for good, while the signalled thread is joined

namespace nn::os {

namespace {

struct ConditionState {
    std::atomic<u32> waiters;
    u32 reserved;
};
static_assert(sizeof(ConditionState) <= sizeof(ConditionVariableType));
static_assert(alignof(ConditionState) <= alignof(ConditionVariableType));

ConditionState* AsState(ConditionVariableType* pCond) { return reinterpret_cast<ConditionState*>(pCond->storage); }

/// A thread in a wait, on its stack
struct Waiter {
    ConditionVariableType* pCond;   ///< null: signalled, and waits for the mutex
    MutexType* pMutex;
    u32 thread;
    u32 lockCount;
    std::atomic<u32> hasMutex{0};   ///< its futex
    Waiter* pNext = nullptr;
};

constinit host::Mutex s_Mutex;   ///< the waiters of every condition variable, the oldest first
constinit Waiter* s_pWaiters = nullptr;

void Append(Waiter* pWaiter) {
    Waiter** ppEnd = &s_pWaiters;
    while (*ppEnd) ppEnd = &(*ppEnd)->pNext;
    *ppEnd = pWaiter;
}

void Remove(Waiter* pWaiter) {
    Waiter** ppAt = &s_pWaiters;
    while (*ppAt != pWaiter) ppAt = &(*ppAt)->pNext;
    *ppAt = pWaiter->pNext;
}

/// The waiter, which is in no list any more, returns from its wait
void Wake(Waiter* pWaiter) {
    pWaiter->hasMutex.store(1, std::memory_order_release);
    detail::FutexWake(&pWaiter->hasMutex, 1);
}

void Signal(ConditionVariableType* pCond, bool isAll) {
    ConditionState* pState = AsState(pCond);
    if (pState->waiters.load() == 0) return;
    const host::ScopedLock lock(s_Mutex);
    for (Waiter *pWaiter = s_pWaiters, *pNext; pWaiter; pWaiter = pNext) {
        pNext = pWaiter->pNext;
        if (pWaiter->pCond != pCond) continue;
        pWaiter->pCond = nullptr;
        pState->waiters.fetch_sub(1);
        if (detail::TakeOrPromise(pWaiter->pMutex, pWaiter->thread, pWaiter->lockCount)) {
            Remove(pWaiter);
            Wake(pWaiter);
        }
        if (!isAll) return;
    }
}

/// False: the time was up
bool Wait(ConditionVariableType* pCond, MutexType* pMutex, s64 deadline) {
    Waiter self{pCond, pMutex, detail::SelfTid(), detail::GetState(*pMutex).count};
    {
        const host::ScopedLock lock(s_Mutex);
        Append(&self);
        AsState(pCond)->waiters.fetch_add(1);
    }
    detail::ReleaseAll(pMutex);
    while (self.hasMutex.load(std::memory_order_acquire) == 0) {
        if (deadline == detail::kNever || detail::NowNs() < deadline) {
            detail::FutexSleep(&self.hasMutex, 0, deadline);
            continue;
        }
        const host::ScopedLock lock(s_Mutex);
        if (self.pCond) {
            Remove(&self);
            AsState(pCond)->waiters.fetch_sub(1);
            break;
        }
        deadline = detail::kNever;   // (signalled in time: the mutex comes)
    }
    if (!self.pCond) return true;
    detail::Relock(pMutex, self.lockCount);
    return false;
}

}  // namespace

void detail::GiveToSignaled(MutexType* pMutex) {
    const host::ScopedLock lock(s_Mutex);
    Waiter* pFirst = nullptr;
    bool isPromised = false;
    for (Waiter* pWaiter = s_pWaiters; pWaiter; pWaiter = pWaiter->pNext) {
        if (pWaiter->pCond || pWaiter->pMutex != pMutex) continue;
        if (pFirst) isPromised = true;
        else pFirst = pWaiter;
    }
    Remove(pFirst);
    Give(pMutex, pFirst->thread, pFirst->lockCount, isPromised);
    Wake(pFirst);
}

void InitializeConditionVariable(ConditionVariableType* pCond) {
    std::memset(pCond->storage, 0, sizeof(pCond->storage));
}

void FinalizeConditionVariable(ConditionVariableType* pCond) {
    std::memset(pCond->storage, 0, sizeof(pCond->storage));
}

void SignalConditionVariable(ConditionVariableType* pCond) { Signal(pCond, false); }
void BroadcastConditionVariable(ConditionVariableType* pCond) { Signal(pCond, true); }
void WaitConditionVariable(ConditionVariableType* pCond, MutexType* pMutex) { Wait(pCond, pMutex, detail::kNever); }

ConditionVariableStatus TimedWaitConditionVariable(ConditionVariableType* pCond, MutexType* pMutex, s64 timeoutNs) {
    const bool isSignaled = Wait(pCond, pMutex, detail::GetDeadline(detail::AtLeastZero(timeoutNs)));
    return isSignaled ? ConditionVariableStatus_NoTimeout : ConditionVariableStatus_Timeout;
}

}  // namespace nn::os
