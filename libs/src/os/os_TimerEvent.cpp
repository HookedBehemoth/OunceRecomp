#include "nn/os/os_TimerEvent.h"
#include "nn/os/os_Mutex.h"
#include "os_Futex.h"
#include "os_ObjectState.h"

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

void Start(TimerEventType* pEvent, s64 dueNs, s64 periodNs) {
    FutexTimerEvent* t = AsFutex(pEvent);
    LockMutex(&t->mutex);
    t->dueNs.store(dueNs, std::memory_order_release);
    t->periodNs = periodNs;
    t->seq.fetch_add(1u, std::memory_order_release);
    UnlockMutex(&t->mutex);
    detail::FutexWakeAll(&t->seq);
    detail::WakeWaitAny(reinterpret_cast<u64>(pEvent));
}

/// A wait is over, with the mutex held: a periodic timer's next time, and one that clears itself is no longer due
void Take(FutexTimerEvent* t) {
    if (t->periodNs > 0) {
        const s64 now = detail::NowNs();
        s64 next = t->dueNs.load(std::memory_order_relaxed);
        while (next <= now) next += t->periodNs;
        t->dueNs.store(next, std::memory_order_release);
    } else if (t->autoclear != 0) {
        t->dueNs.store(0, std::memory_order_release);
    }
}

}  // namespace

s64 detail::GetDueNs(const TimerEventType& timer) { return AsFutex(&timer)->dueNs.load(std::memory_order_acquire); }
bool detail::IsReady(const TimerEventType& timer) {
    const s64 due = GetDueNs(timer);
    return due != 0 && NowNs() >= due;
}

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

void StartPeriodicTimerEvent(TimerEventType* pEvent, s64 firstNs, s64 intervalNs) { Start(pEvent, detail::NowNs() + firstNs, intervalNs); }

void StartOneShotTimerEvent(TimerEventType* pEvent, s64 firstNs) { StartPeriodicTimerEvent(pEvent, firstNs, 0); }

void SignalTimerEvent(TimerEventType* pEvent) { Start(pEvent, 1, 0); }   // (due since long ago)

void ClearTimerEvent(TimerEventType* pEvent) {
    FutexTimerEvent* t = AsFutex(pEvent);
    LockMutex(&t->mutex);
    t->dueNs.store(0, std::memory_order_release);
    UnlockMutex(&t->mutex);
}

void WaitTimerEvent(TimerEventType* pEvent) {
    FutexTimerEvent* t = AsFutex(pEvent);
    for (;;) {
        const u32 q = t->seq.load(std::memory_order_acquire);
        const s64 due = t->dueNs.load(std::memory_order_acquire);
        if (due == 0) {
            detail::FutexWait(&t->seq, q);
            continue;
        }
        detail::SleepNs(due - detail::NowNs());
        LockMutex(&t->mutex);
        Take(t);
        UnlockMutex(&t->mutex);
        return;
    }
}

bool TryWaitTimerEvent(TimerEventType* pEvent) {
    FutexTimerEvent* t = AsFutex(pEvent);
    LockMutex(&t->mutex);
    const bool isReady = detail::IsReady(*pEvent);
    if (isReady) Take(t);
    UnlockMutex(&t->mutex);
    return isReady;
}

}  // namespace nn::os
