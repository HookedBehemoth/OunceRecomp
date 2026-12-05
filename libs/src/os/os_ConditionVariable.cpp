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

struct os_mutex;
void os_mutex_lock(struct os_mutex* m);
void os_mutex_unlock(struct os_mutex* m);

struct os_cond {
    volatile uint32_t seq;
    volatile uint32_t waiters;
};
static_assert(sizeof(struct os_cond) == sizeof(nn::os::FutexCondVar));

int os_cond_wait(struct os_cond* c, struct os_mutex* m, int64_t timeout_ns) {
    auto* cv = reinterpret_cast<nn::os::FutexCondVar*>(c);
    cv->waiters.fetch_add(1u, std::memory_order_seq_cst);
    const u32 seq = cv->seq.load(std::memory_order_seq_cst);
    os_mutex_unlock(m);
    const s64 deadline = timeout_ns < 0 ? -1 : nn::os::detail::NowNs() + timeout_ns;
    const bool ok = nn::os::detail::FutexWaitUntil(&cv->seq, seq, deadline);
    os_mutex_lock(m);
    cv->waiters.fetch_sub(1u, std::memory_order_seq_cst);
    return ok ? 0 : -6;
}

void os_cond_signal(struct os_cond* c) {
    auto* cv = reinterpret_cast<nn::os::FutexCondVar*>(c);
    if (cv->waiters.load(std::memory_order_seq_cst) == 0) return;
    cv->seq.fetch_add(1u, std::memory_order_seq_cst);
    nn::os::detail::FutexWake(&cv->seq, 1);
}

void os_cond_broadcast(struct os_cond* c) {
    auto* cv = reinterpret_cast<nn::os::FutexCondVar*>(c);
    if (cv->waiters.load(std::memory_order_seq_cst) == 0) return;
    cv->seq.fetch_add(1u, std::memory_order_seq_cst);
    nn::os::detail::FutexWakeAll(&cv->seq);
}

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
