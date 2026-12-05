#include "nn/os/os_TimerEvent.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_SyncApi.h"
#include "os_Futex.h"

#include <atomic>
#include <cstring>

namespace nn::os {

namespace {

struct FutexTimerEvent {
    MutexType mutex;
    std::atomic<s64> dueNs;
    s64 periodNs;
    std::atomic<u32> seq;
    u8 autoclear;
    u8 reserved[3];
};
static_assert(sizeof(FutexTimerEvent) <= sizeof(TimerEventType));
static_assert(alignof(FutexTimerEvent) <= alignof(TimerEventType));

FutexTimerEvent* AsFutex(TimerEventType* pEvent) { return reinterpret_cast<FutexTimerEvent*>(pEvent->storage); }
const FutexTimerEvent* AsFutex(const TimerEventType* pEvent) {
    return reinterpret_cast<const FutexTimerEvent*>(pEvent->storage);
}

}  // namespace

void InitializeTimerEvent(TimerEventType* pEvent, EventClearMode clearMode) {
    std::memset(pEvent->storage, 0, sizeof(pEvent->storage));
    FutexTimerEvent* t = AsFutex(pEvent);
    InitializeMutex(&t->mutex, false, 0);
    t->autoclear = clearMode == EventClearMode_AutoClear ? 1u : 0u;
}

void FinalizeTimerEvent(TimerEventType* pEvent) {
    FinalizeMutex(&AsFutex(pEvent)->mutex);
    std::memset(pEvent->storage, 0, sizeof(pEvent->storage));
}

void StartPeriodicTimerEvent(TimerEventType* pEvent, s64 firstNs, s64 intervalNs) {
    FutexTimerEvent* t = AsFutex(pEvent);
    LockMutex(&t->mutex);
    t->dueNs.store(detail::NowNs() + firstNs, std::memory_order_release);
    t->periodNs = intervalNs;
    t->seq.fetch_add(1u, std::memory_order_release);
    UnlockMutex(&t->mutex);
    detail::FutexWakeAll(&t->seq);
}

void WaitTimerEvent(TimerEventType* pEvent) {
    FutexTimerEvent* t = AsFutex(pEvent);
    for (;;) {
        const u32 q = t->seq.load(std::memory_order_acquire);
        const s64 due = t->dueNs.load(std::memory_order_acquire);
        if (due != 0) {
            detail::SleepNs(due - detail::NowNs());
            LockMutex(&t->mutex);
            if (t->periodNs > 0) {
                const s64 now = detail::NowNs();
                s64 next = t->dueNs.load(std::memory_order_relaxed);
                while (next <= now) next += t->periodNs;
                t->dueNs.store(next, std::memory_order_release);
            } else if (t->autoclear != 0) {
                t->dueNs.store(0, std::memory_order_release);
            }
            UnlockMutex(&t->mutex);
            return;
        }
        detail::FutexWait(&t->seq, q);
    }
}

}  // namespace nn::os

extern "C" {

void nn_os_timer_init(void* timer, int clear_mode) {
    nn::os::InitializeTimerEvent(static_cast<nn::os::TimerEventType*>(timer),
                                 static_cast<nn::os::EventClearMode>(clear_mode));
}

void nn_os_timer_fini(void* timer) { nn::os::FinalizeTimerEvent(static_cast<nn::os::TimerEventType*>(timer)); }

void nn_os_timer_start_periodic(void* timer, int64_t first_ns, int64_t interval_ns) {
    nn::os::StartPeriodicTimerEvent(static_cast<nn::os::TimerEventType*>(timer), first_ns, interval_ns);
}

void nn_os_timer_signal(void* timer) {
    nn::os::FutexTimerEvent* t = nn::os::AsFutex(static_cast<nn::os::TimerEventType*>(timer));
    nn::os::LockMutex(&t->mutex);
    t->dueNs.store(1, std::memory_order_release);
    t->periodNs = 0;
    t->seq.fetch_add(1u, std::memory_order_release);
    nn::os::UnlockMutex(&t->mutex);
    nn::os::detail::FutexWakeAll(&t->seq);
}

void nn_os_timer_clear(void* timer) {
    nn::os::FutexTimerEvent* t = nn::os::AsFutex(static_cast<nn::os::TimerEventType*>(timer));
    nn::os::LockMutex(&t->mutex);
    t->dueNs.store(0, std::memory_order_release);
    nn::os::UnlockMutex(&t->mutex);
}

void nn_os_timer_wait(void* timer) { nn::os::WaitTimerEvent(static_cast<nn::os::TimerEventType*>(timer)); }

bool nn_os_timer_try_wait(void* timer) {
    nn::os::FutexTimerEvent* t = nn::os::AsFutex(static_cast<nn::os::TimerEventType*>(timer));
    const s64 now = nn::os::detail::NowNs();
    nn::os::LockMutex(&t->mutex);
    const s64 due = t->dueNs.load(std::memory_order_relaxed);
    const bool ready = due != 0 && now >= due;
    if (ready && t->periodNs > 0) {
        s64 next = due;
        while (next <= now) next += t->periodNs;
        t->dueNs.store(next, std::memory_order_release);
    } else if (ready && t->autoclear != 0) {
        t->dueNs.store(0, std::memory_order_release);
    }
    nn::os::UnlockMutex(&t->mutex);
    return ready;
}

bool nn_os_timer_is_ready(const void* timer) {
    const nn::os::FutexTimerEvent* t = nn::os::AsFutex(static_cast<const nn::os::TimerEventType*>(timer));
    const s64 due = t->dueNs.load(std::memory_order_acquire);
    return due != 0 && nn::os::detail::NowNs() >= due;
}

int64_t nn_os_timer_due_ns(const void* timer) {
    const nn::os::FutexTimerEvent* t = nn::os::AsFutex(static_cast<const nn::os::TimerEventType*>(timer));
    return t->dueNs.load(std::memory_order_acquire);
}

}  // extern "C"
