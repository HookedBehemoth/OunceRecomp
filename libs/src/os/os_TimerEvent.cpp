#include "nn/os/os_TimerEvent.h"
#include "os_Futex.h"
#include "os_ObjectState.h"

#include <atomic>
#include <cstring>
#include <limits>

namespace nn::os {

namespace {

constexpr s64 kNever = std::numeric_limits<s64>::max();

constexpr s64 SaturatedAdd(s64 a, s64 b) {
    s64 sum;
    return __builtin_add_overflow(a, b, &sum) ? kNever : sum;
}

enum class TimerState : u8 { Stopped, OneShot, Periodic };

struct FutexTimerEvent {
    std::atomic<u32> mutexState;
    std::atomic<u32> seq;    // a sleeping wait's futex: every change of the timer or its signal
    u32 broadcastCount;      // the signals of a timer that keeps them: a wait sees one that was cleared again
    bool isAutoClear;
    TimerState state;
    bool isSignaled;
    s64 next;                // the time it is due at; 0: stopped
    s64 first, interval;     // as it was started
};
static_assert(sizeof(FutexTimerEvent) <= sizeof(TimerEventType));
static_assert(alignof(FutexTimerEvent) <= alignof(TimerEventType));

FutexTimerEvent* AsFutex(TimerEventType* pEvent) { return reinterpret_cast<FutexTimerEvent*>(pEvent->storage); }

class ScopedTimerLock {
public:
    explicit ScopedTimerLock(FutexTimerEvent* t) : m_pTimer(t) { detail::LockWord(&t->mutexState); }
    ~ScopedTimerLock() { detail::UnlockWord(&m_pTimer->mutexState); }

private:
    FutexTimerEvent* m_pTimer;
};

void WakeSleepers(FutexTimerEvent* t) {
    t->seq.fetch_add(1u, std::memory_order_release);
    detail::FutexWakeAll(&t->seq);
}

// ---- with the timer's lock ----

/// Signals a timer that is due, and sets a periodic one's next time. True: this call signalled it
bool Update(FutexTimerEvent* t, s64 now) {
    if (t->state == TimerState::Stopped || t->next >= now) return false;
    t->isSignaled = true;
    if (t->state == TimerState::OneShot) {
        t->state = TimerState::Stopped;
        t->next = 0;
        return true;
    }
    t->next = SaturatedAdd(t->next, t->interval);
    if (t->next < now && t->interval > 0) t->next = SaturatedAdd(((now - t->first) / t->interval + 1) * t->interval, t->first);   // (the periods missed)
    return true;
}

void Signal(FutexTimerEvent* t) {
    t->isSignaled = true;
    if (!t->isAutoClear) ++t->broadcastCount;
    WakeSleepers(t);
}

bool UpdateAndSignal(FutexTimerEvent* t) {
    if (!Update(t, detail::NowNs())) return false;
    Signal(t);
    return true;
}

// ---- without it: WaitAny takes it while it holds its own ----

void NotifyHolders(FutexTimerEvent* t) { detail::NotifyHolders(reinterpret_cast<u64>(t), MultiWaitHolderType::Kind::TimerEvent); }

void Set(FutexTimerEvent* t, TimerState state, s64 next, s64 first, s64 interval) {
    {
        const ScopedTimerLock lock(t);
        t->state = state;
        t->next = next;
        t->first = first;
        t->interval = interval;
        WakeSleepers(t);
    }
    detail::WakeHolders(reinterpret_cast<u64>(t));
}

}  // namespace

bool detail::IsReady(TimerEventType& timer) {
    FutexTimerEvent* t = AsFutex(&timer);
    const ScopedTimerLock lock(t);
    Update(t, NowNs());
    return t->isSignaled;
}
s64 detail::GetDueNs(TimerEventType& timer) {
    FutexTimerEvent* t = AsFutex(&timer);
    const ScopedTimerLock lock(t);
    return t->state == TimerState::Stopped ? 0 : t->next;
}

void InitializeTimerEvent(TimerEventType* pEvent, EventClearMode clearMode) {
    std::memset(pEvent->storage, 0, sizeof(pEvent->storage));
    AsFutex(pEvent)->isAutoClear = clearMode == EventClearMode_AutoClear;
}
void FinalizeTimerEvent(TimerEventType* pEvent) { std::memset(pEvent->storage, 0, sizeof(pEvent->storage)); }

void StartOneShotTimerEvent(TimerEventType* pEvent, s64 firstNs) {
    Set(AsFutex(pEvent), TimerState::OneShot, SaturatedAdd(detail::NowNs(), firstNs), firstNs, 0);
}
void StartPeriodicTimerEvent(TimerEventType* pEvent, s64 firstNs, s64 intervalNs) {
    Set(AsFutex(pEvent), TimerState::Periodic, SaturatedAdd(detail::NowNs(), firstNs), firstNs, intervalNs);
}
void StopTimerEvent(TimerEventType* pEvent) {
    FutexTimerEvent* t = AsFutex(pEvent);
    Set(t, TimerState::Stopped, 0, t->first, t->interval);
}

void SignalTimerEvent(TimerEventType* pEvent) {
    FutexTimerEvent* t = AsFutex(pEvent);
    {
        const ScopedTimerLock lock(t);
        if (t->isSignaled) return;
        Update(t, detail::NowNs());
        Signal(t);
    }
    NotifyHolders(t);
}
void ClearTimerEvent(TimerEventType* pEvent) {
    FutexTimerEvent* t = AsFutex(pEvent);
    bool isNew;
    {
        const ScopedTimerLock lock(t);
        isNew = UpdateAndSignal(t);
        t->isSignaled = false;
    }
    if (isNew) NotifyHolders(t);
}

void WaitTimerEvent(TimerEventType* pEvent) {
    FutexTimerEvent* t = AsFutex(pEvent);
    detail::LockWord(&t->mutexState);
    const u32 broadcastCount = t->broadcastCount;
    bool isNew = false;
    while (!t->isSignaled && t->broadcastCount == broadcastCount) {
        isNew = UpdateAndSignal(t);
        if (isNew) break;
        const u32 seq = t->seq.load(std::memory_order_acquire);
        const s64 next = t->state == TimerState::Stopped ? kNever : t->next;
        detail::UnlockWord(&t->mutexState);
        if (next == kNever) detail::FutexWait(&t->seq, seq);
        else detail::FutexWaitUntil(&t->seq, seq, SaturatedAdd(next, 1));   // (due is after `next`, not at it)
        detail::LockWord(&t->mutexState);
    }
    if (t->isAutoClear) t->isSignaled = false;
    detail::UnlockWord(&t->mutexState);
    if (isNew) NotifyHolders(t);
}

bool TryWaitTimerEvent(TimerEventType* pEvent) {
    FutexTimerEvent* t = AsFutex(pEvent);
    bool isNew, isSignaled;
    {
        const ScopedTimerLock lock(t);
        isNew = UpdateAndSignal(t);
        isSignaled = t->isSignaled;
        if (t->isAutoClear) t->isSignaled = false;
    }
    if (isNew) NotifyHolders(t);
    return isSignaled;
}

}  // namespace nn::os
