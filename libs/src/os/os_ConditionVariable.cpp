#include "nn/os/os_ConditionVariable.h"
#include "nn/os/os_SyncApi.h"
#include "os_Futex.h"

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
    FutexCondVar* cv = AsFutex(pCond);
    cv->seq.fetch_add(1u, std::memory_order_seq_cst);
    if (cv->waiters.load(std::memory_order_seq_cst) > 0) detail::FutexWake(&cv->seq, 1);
}

void BroadcastConditionVariable(ConditionVariableType* pCond) {
    FutexCondVar* cv = AsFutex(pCond);
    cv->seq.fetch_add(1u, std::memory_order_seq_cst);
    if (cv->waiters.load(std::memory_order_seq_cst) > 0) detail::FutexWakeAll(&cv->seq);
}

void WaitConditionVariable(ConditionVariableType* pCond, MutexType* pMutex) {
    FutexCondVar* cv = AsFutex(pCond);
    cv->waiters.fetch_add(1u, std::memory_order_seq_cst);
    const u32 q = cv->seq.load(std::memory_order_seq_cst);
    const int count = nn_os_mutex_release_all(pMutex);
    while (cv->seq.load(std::memory_order_acquire) == q) detail::FutexWait(&cv->seq, q);
    cv->waiters.fetch_sub(1u, std::memory_order_relaxed);
    nn_os_mutex_relock(pMutex, count);
}

bool TimedWaitConditionVariableImpl(ConditionVariableType* pCond, MutexType* pMutex, s64 timeoutNs) {
    FutexCondVar* cv = AsFutex(pCond);
    const s64 deadline = detail::NowNs() + (timeoutNs > 0 ? timeoutNs : 0);
    cv->waiters.fetch_add(1u, std::memory_order_seq_cst);
    const u32 q = cv->seq.load(std::memory_order_seq_cst);
    const int count = nn_os_mutex_release_all(pMutex);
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
    nn_os_mutex_relock(pMutex, count);
    return signaled;
}

}  // namespace nn::os

extern "C" {

int os_cond_wait(void* c, void* m, int64_t timeout_ns) {
    auto* cv = static_cast<nn::os::ConditionVariableType*>(c);
    auto* mx = static_cast<nn::os::MutexType*>(m);
    if (timeout_ns < 0) {
        nn::os::WaitConditionVariable(cv, mx);
        return 0;
    }
    return nn::os::TimedWaitConditionVariableImpl(cv, mx, timeout_ns) ? 0 : -6;
}

void os_cond_signal(void* c) { nn::os::SignalConditionVariable(static_cast<nn::os::ConditionVariableType*>(c)); }

void os_cond_broadcast(void* c) { nn::os::BroadcastConditionVariable(static_cast<nn::os::ConditionVariableType*>(c)); }

void nn_os_cond_init(void* cond) { nn::os::InitializeConditionVariable(static_cast<nn::os::ConditionVariableType*>(cond)); }

void nn_os_cond_fini(void* cond) { nn::os::FinalizeConditionVariable(static_cast<nn::os::ConditionVariableType*>(cond)); }

void nn_os_cond_signal(void* cond) { nn::os::SignalConditionVariable(static_cast<nn::os::ConditionVariableType*>(cond)); }

void nn_os_cond_broadcast(void* cond) {
    nn::os::BroadcastConditionVariable(static_cast<nn::os::ConditionVariableType*>(cond));
}

void nn_os_cond_wait(void* cond, void* mutex) {
    nn::os::WaitConditionVariable(static_cast<nn::os::ConditionVariableType*>(cond),
                                  static_cast<nn::os::MutexType*>(mutex));
}

bool nn_os_cond_timed_wait(void* cond, void* mutex, int64_t timeout_ns) {
    return nn::os::TimedWaitConditionVariableImpl(static_cast<nn::os::ConditionVariableType*>(cond),
                                                  static_cast<nn::os::MutexType*>(mutex), timeout_ns);
}

}  // extern "C"
