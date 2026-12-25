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
    std::atomic<u32> state;   // 0: unsignaled, 1: unsignaled with waiters, 2: signaled
    u8 autoclear;             // 1: AutoClear, 0: ManualClear
    u8 reserved[3];
};
static_assert(sizeof(FutexEvent) == 8);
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
    e->autoclear = clearMode == EventClearMode_AutoClear ? 1u : 0u;
    std::memset(e->reserved, 0, sizeof(e->reserved));
    e->state.store(initiallySignaled ? 2u : 0u, std::memory_order_release);
}

void SignalImpl(FutexEvent* e) {
    if (e->state.exchange(2u, std::memory_order_seq_cst) == 1u) {
        detail::FutexWakeAll(&e->state);
    }
    detail::NotifyHolders(reinterpret_cast<u64>(e), MultiWaitHolderType::Kind::Event);
}

void ClearImpl(FutexEvent* e) {
    u32 expected = 2u;
    e->state.compare_exchange_strong(expected, 0u, std::memory_order_seq_cst);
}

bool TryWaitImpl(FutexEvent* e) {
    if (e->autoclear != 0) {
        u32 expected = 2u;
        return e->state.compare_exchange_strong(expected, 0u, std::memory_order_acquire, std::memory_order_relaxed);
    }
    return e->state.load(std::memory_order_acquire) == 2u;
}

/// A negative timeout: for ever; 0: only looks
bool WaitImpl(FutexEvent* e, s64 timeoutNs) {
    if (timeoutNs == 0) return TryWaitImpl(e);
    const s64 deadline = timeoutNs > 0 ? detail::NowNs() + timeoutNs : 0;
    for (;;) {
        if (TryWaitImpl(e)) return true;
        u32 s = e->state.load(std::memory_order_seq_cst);
        if (s == 2u) continue;
        if (s == 0u && !e->state.compare_exchange_strong(s, 1u, std::memory_order_seq_cst)) continue;
        if (timeoutNs > 0) {
            if (detail::NowNs() >= deadline) return TryWaitImpl(e);
            detail::FutexWaitUntil(&e->state, 1u, deadline);
        } else {
            detail::FutexWait(&e->state, 1u);
        }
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

s64 AtMost(s64 timeout) { return timeout > 0 ? timeout : 0; }

}  // namespace

bool detail::IsSignaled(const EventType& event) {
    return reinterpret_cast<const FutexEvent*>(event.storage)->state.load(std::memory_order_acquire) == 2u;
}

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
bool TimedWaitEvent(EventType* pEvent, s64 timeout) { return WaitLogged(AsFutex(pEvent), AtMost(timeout), "timed"); }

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
bool TimedWaitSystemEvent(SystemEventType* pEvent, s64 timeout) { return WaitLogged(AsFutex(pEvent), AtMost(timeout), "system timed"); }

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
    return WaitLogged(AsFutex(pEvent), AtMost(timeout), "light timed");
}

}  // namespace nn::os
