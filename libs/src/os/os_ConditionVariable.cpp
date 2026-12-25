#include "nn/os/os_ConditionVariable.h"
#include "os_Futex.h"
#include "os_ObjectState.h"
#include "os_WaitLog.h"

#include <atomic>
#include <cstring>

namespace nn::os {

namespace {

struct FutexCondVar {
    std::atomic<u32> seq;
    std::atomic<u32> waiters;
};
static_assert(sizeof(FutexCondVar) <= sizeof(ConditionVariableType));
static_assert(alignof(FutexCondVar) <= alignof(ConditionVariableType));

FutexCondVar* AsFutex(ConditionVariableType* pCond) { return reinterpret_cast<FutexCondVar*>(pCond->storage); }

}  // namespace

void InitializeConditionVariable(ConditionVariableType* pCond) {
    std::memset(pCond->storage, 0, sizeof(pCond->storage));
}

void FinalizeConditionVariable(ConditionVariableType* pCond) {
    std::memset(pCond->storage, 0, sizeof(pCond->storage));
}

void SignalConditionVariable(ConditionVariableType* pCond) {
    if (detail::GetWaitSettings().pWatchedMutex) [[unlikely]] detail::LogWatchedCondition("signal", pCond);
    FutexCondVar* cv = AsFutex(pCond);
    cv->seq.fetch_add(1u, std::memory_order_seq_cst);
    if (cv->waiters.load(std::memory_order_seq_cst) > 0) detail::FutexWake(&cv->seq, 1);
}

void BroadcastConditionVariable(ConditionVariableType* pCond) {
    if (detail::GetWaitSettings().pWatchedMutex) [[unlikely]] detail::LogWatchedCondition("broadcast", pCond);
    FutexCondVar* cv = AsFutex(pCond);
    cv->seq.fetch_add(1u, std::memory_order_seq_cst);
    if (cv->waiters.load(std::memory_order_seq_cst) > 0) detail::FutexWakeAll(&cv->seq);
}

void WaitConditionVariable(ConditionVariableType* pCond, MutexType* pMutex) {
    if (detail::IsWatched(pMutex)) [[unlikely]] detail::WatchCondition(pCond);
    FutexCondVar* cv = AsFutex(pCond);
    cv->waiters.fetch_add(1u, std::memory_order_seq_cst);
    const u32 q = cv->seq.load(std::memory_order_seq_cst);
    const u32 count = detail::ReleaseAll(pMutex);
    while (cv->seq.load(std::memory_order_acquire) == q) detail::FutexWait(&cv->seq, q);
    cv->waiters.fetch_sub(1u, std::memory_order_relaxed);
    detail::Relock(pMutex, count);
}

ConditionVariableStatus TimedWaitConditionVariable(ConditionVariableType* pCond, MutexType* pMutex, s64 timeoutNs) {
    FutexCondVar* cv = AsFutex(pCond);
    const s64 deadline = detail::NowNs() + (timeoutNs > 0 ? timeoutNs : 0);
    cv->waiters.fetch_add(1u, std::memory_order_seq_cst);
    const u32 q = cv->seq.load(std::memory_order_seq_cst);
    const u32 count = detail::ReleaseAll(pMutex);
    bool signaled = true;
    while (cv->seq.load(std::memory_order_acquire) == q) {
        const s64 rem = deadline - detail::NowNs();
        if (rem <= 0) {
            signaled = false;
            break;
        }
        detail::FutexWaitTimeout(&cv->seq, q, rem);
    }
    cv->waiters.fetch_sub(1u, std::memory_order_relaxed);
    detail::Relock(pMutex, count);
    return signaled ? ConditionVariableStatus_NoTimeout : ConditionVariableStatus_Timeout;
}

}  // namespace nn::os
