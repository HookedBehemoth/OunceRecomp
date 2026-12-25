#include "nn/os/os_Event.h"
#include "nn/os/os_LightEvent.h"
#include "os_Futex.h"
#include "os_ObjectState.h"
#include "os_WaitLog.h"

#include <atomic>
#include <cstring>

namespace nn::os {

namespace {

struct FutexEvent {
    std::atomic<u32> signalCount;   // the futex: a wait on an event that keeps its signal ends too when it has changed
    std::atomic<u32> waiters;
    std::atomic<bool> isSignaled;
    bool isAutoClear;
};
static_assert(sizeof(FutexEvent) == 0xc);
static_assert(sizeof(FutexEvent) <= sizeof(EventType));
static_assert(alignof(FutexEvent) <= alignof(EventType));
static_assert(sizeof(FutexEvent) <= sizeof(SystemEventType));
static_assert(alignof(FutexEvent) <= alignof(SystemEventType));
static_assert(sizeof(FutexEvent) <= sizeof(LightEventType));
static_assert(alignof(FutexEvent) <= alignof(LightEventType));

FutexEvent* AsFutex(EventType* pEvent) { return reinterpret_cast<FutexEvent*>(pEvent->storage); }
FutexEvent* AsFutex(SystemEventType* pEvent) { return reinterpret_cast<FutexEvent*>(pEvent->storage); }
FutexEvent* AsFutex(LightEventType* pEvent) { return reinterpret_cast<FutexEvent*>(pEvent->storage); }

void InitImpl(FutexEvent* e, bool initiallySignaled, EventClearMode clearMode) {
    e->signalCount.store(0, std::memory_order_relaxed);
    e->waiters.store(0, std::memory_order_relaxed);
    e->isAutoClear = clearMode == EventClearMode_AutoClear;
    e->isSignaled.store(initiallySignaled, std::memory_order_release);
}

void SignalImpl(FutexEvent* e) {
    if (!e->isSignaled.exchange(true)) {
        e->signalCount.fetch_add(1u);
        if (e->waiters.load() != 0) detail::FutexWakeAll(&e->signalCount);
    }
    detail::NotifyHolders(reinterpret_cast<u64>(e), MultiWaitHolderType::Kind::Event);
}

void ClearImpl(FutexEvent* e) { e->isSignaled.store(false); }

bool TryWaitImpl(FutexEvent* e) {
    if (!e->isAutoClear) return e->isSignaled.load(std::memory_order_acquire);
    return e->isSignaled.load(std::memory_order_relaxed) && e->isSignaled.exchange(false, std::memory_order_acquire);
}

/// A negative timeout: for ever; 0: only looks. A signal ends every wait on an event that keeps it, also when it is cleared
/// before the waiting thread runs
bool WaitImpl(FutexEvent* e, s64 timeoutNs) {
    if (TryWaitImpl(e)) return true;
    if (timeoutNs == 0) return false;
    const u32 before = e->signalCount.load();
    const s64 deadline = detail::GetDeadline(timeoutNs);
    for (;;) {
        const u32 now = e->signalCount.load();
        if (TryWaitImpl(e) || (!e->isAutoClear && now != before)) return true;
        if (detail::NowNs() >= deadline) return false;
        e->waiters.fetch_add(1u);
        detail::FutexSleep(&e->signalCount, now, deadline);
        e->waiters.fetch_sub(1u);
    }
}

/// The same, for log.waits and log.long_waits
bool WaitLogged(FutexEvent* e, s64 timeoutNs, const char* pKind) {
    const detail::WaitSettings& settings = detail::GetWaitSettings();
    if (timeoutNs == 0 || (!settings.isWaitLogged && !settings.isLongWaitLogged)) [[likely]] return WaitImpl(e, timeoutNs);
    if (settings.isLongWaitLogged && timeoutNs < 0) {
        constexpr s64 kLongNs = 5000000000;
        if (WaitImpl(e, kLongNs)) return true;
        detail::LogLongWait("blocked 5 s on", pKind, reinterpret_cast<u64>(e));
        WaitImpl(e, timeoutNs);
        detail::LogLongWait("was let go by", pKind, reinterpret_cast<u64>(e));
        return true;
    }
    const s64 start = detail::NowNs();
    const bool isSignaled = WaitImpl(e, timeoutNs);
    detail::LogWait(pKind, detail::NowNs() - start);
    return isSignaled;
}

}  // namespace

constinit WakeHook detail::g_pWakeHook = nullptr;

void SetWakeHook(WakeHook hook) { __atomic_store_n(&detail::g_pWakeHook, hook, __ATOMIC_SEQ_CST); }

bool detail::IsSignaled(const EventType& event) {
    return reinterpret_cast<const FutexEvent*>(event.storage)->isSignaled.load(std::memory_order_acquire);
}

u32 detail::GetSleeperCount(const EventType& event) { return reinterpret_cast<const FutexEvent*>(event.storage)->waiters.load(); }

void InitializeEvent(EventType* pEvent, bool initiallySignaled, EventClearMode clearMode) {
    InitImpl(AsFutex(pEvent), initiallySignaled, clearMode);
}
// Guest teardown (e.g. nn::movie's MovieOperateThread) can call FinalizeEvent after freeing the containing
// block; zeroing storage here clobbers reallocated memory (such as MediaExtractor's DataSource callbacks).
void FinalizeEvent(EventType* pEvent) { (void)pEvent; }
void SignalEvent(EventType* pEvent) { SignalImpl(AsFutex(pEvent)); }
void ClearEvent(EventType* pEvent) { ClearImpl(AsFutex(pEvent)); }
void WaitEvent(EventType* pEvent) { WaitLogged(AsFutex(pEvent), -1, "normal"); }
bool TryWaitEvent(EventType* pEvent) { return TryWaitImpl(AsFutex(pEvent)); }
bool TimedWaitEvent(EventType* pEvent, s64 timeout) { return WaitLogged(AsFutex(pEvent), detail::AtLeastZero(timeout), "timed"); }

void InitializeSystemEvent(SystemEventType* pEvent, bool initiallySignaled, EventClearMode clearMode) {
    InitImpl(AsFutex(pEvent), initiallySignaled, clearMode);
}
u32 CreateSystemEvent(SystemEventType* pEvent, EventClearMode clearMode, bool) {
    InitializeSystemEvent(pEvent, false, clearMode);
    return 0;
}
void DestroySystemEvent(SystemEventType* pEvent) { (void)pEvent; }
void SignalSystemEvent(SystemEventType* pEvent) { SignalImpl(AsFutex(pEvent)); }
void ClearSystemEvent(SystemEventType* pEvent) { ClearImpl(AsFutex(pEvent)); }
void WaitSystemEvent(SystemEventType* pEvent) { WaitLogged(AsFutex(pEvent), -1, "system"); }
bool TryWaitSystemEvent(SystemEventType* pEvent) { return TryWaitImpl(AsFutex(pEvent)); }
bool TimedWaitSystemEvent(SystemEventType* pEvent, s64 timeout) { return WaitLogged(AsFutex(pEvent), detail::AtLeastZero(timeout), "system timed"); }

void AttachReadableHandleToSystemEvent(SystemEventType* pEvent, u32, bool, EventClearMode clearMode) { InitializeSystemEvent(pEvent, false, clearMode); }
void AttachWritableHandleToSystemEvent(SystemEventType* pEvent, u32, bool, EventClearMode clearMode) { InitializeSystemEvent(pEvent, false, clearMode); }
void AttachSystemEvent(SystemEventType* pEvent, u32, bool, u32, bool, EventClearMode clearMode) { InitializeSystemEvent(pEvent, false, clearMode); }

void InitializeLightEvent(LightEventType* pEvent, bool initiallySignaled, EventClearMode clearMode) {
    InitImpl(AsFutex(pEvent), initiallySignaled, clearMode);
}
void FinalizeLightEvent(LightEventType* pEvent) { (void)pEvent; }
void SignalLightEvent(LightEventType* pEvent) {
    if (detail::GetWaitSettings().pWhoThread) [[unlikely]] detail::NoteWhoSignals(reinterpret_cast<u64>(pEvent));
    SignalImpl(AsFutex(pEvent));
}
void ClearLightEvent(LightEventType* pEvent) { ClearImpl(AsFutex(pEvent)); }
void WaitLightEvent(LightEventType* pEvent) {
    if (detail::GetWaitSettings().pWhoThread) [[unlikely]] detail::NoteWhoWaits(reinterpret_cast<u64>(pEvent));
    WaitLogged(AsFutex(pEvent), -1, "light");
}
bool TryWaitLightEvent(LightEventType* pEvent) { return TryWaitImpl(AsFutex(pEvent)); }
bool TimedWaitLightEvent(LightEventType* pEvent, s64 timeout) {
    return WaitLogged(AsFutex(pEvent), detail::AtLeastZero(timeout), "light timed");
}

}  // namespace nn::os
