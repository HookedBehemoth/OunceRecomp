#include "nn/os/os_Event.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_SyncApi.h"
#include "os_Futex.h"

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

bool WaitImpl(FutexEvent* e, s64 timeoutNs, bool tryOnly) {
    if (tryOnly) return TryWaitImpl(e);
    const s64 deadline = timeoutNs > 0 ? detail::NowNs() + timeoutNs : -1;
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

}  // namespace

void InitializeEvent(EventType* pEvent, bool initiallySignaled, EventClearMode clearMode) {
    InitImpl(AsFutex(pEvent), initiallySignaled, clearMode);
}
// Guest teardown (e.g. nn::movie's MovieOperateThread) can call FinalizeEvent after freeing the containing
// block; zeroing storage here clobbers reallocated memory (such as MediaExtractor's DataSource callbacks).
void FinalizeEvent(EventType* pEvent) { (void)pEvent; }
void SignalEvent(EventType* pEvent) { SignalImpl(AsFutex(pEvent)); }
void ClearEvent(EventType* pEvent) { ClearImpl(AsFutex(pEvent)); }
void WaitEvent(EventType* pEvent) { WaitImpl(AsFutex(pEvent), 0, false); }
bool TryWaitEvent(EventType* pEvent) { return TryWaitImpl(AsFutex(pEvent)); }

void InitializeSystemEvent(SystemEventType* pEvent, bool initiallySignaled, EventClearMode clearMode) {
    InitImpl(AsFutex(pEvent), initiallySignaled, clearMode);
}
void FinalizeSystemEvent(SystemEventType* pEvent) { (void)pEvent; }
void SignalSystemEvent(SystemEventType* pEvent) { SignalImpl(AsFutex(pEvent)); }
void ClearSystemEvent(SystemEventType* pEvent) { ClearImpl(AsFutex(pEvent)); }
void WaitSystemEvent(SystemEventType* pEvent) { WaitImpl(AsFutex(pEvent), 0, false); }
bool TryWaitSystemEvent(SystemEventType* pEvent) { return TryWaitImpl(AsFutex(pEvent)); }

void InitializeLightEvent(LightEventType* pEvent, bool initiallySignaled, EventClearMode clearMode) {
    InitImpl(AsFutex(pEvent), initiallySignaled, clearMode);
}
void FinalizeLightEvent(LightEventType* pEvent) { (void)pEvent; }
void SignalLightEvent(LightEventType* pEvent) { SignalImpl(AsFutex(pEvent)); }
void ClearLightEvent(LightEventType* pEvent) { ClearImpl(AsFutex(pEvent)); }
void WaitLightEvent(LightEventType* pEvent) { WaitImpl(AsFutex(pEvent), 0, false); }
bool TryWaitLightEvent(LightEventType* pEvent) { return TryWaitImpl(AsFutex(pEvent)); }
bool TimedWaitLightEvent(LightEventType* pEvent, s64 timeout) {
    return timeout > 0 ? WaitImpl(AsFutex(pEvent), timeout, false) : TryWaitImpl(AsFutex(pEvent));
}

}  // namespace nn::os

extern "C" {

void os_event_init(void* e, bool manual, bool set) {
    nn::os::InitializeEvent(static_cast<nn::os::EventType*>(e), set,
                            manual ? nn::os::EventClearMode_ManualClear : nn::os::EventClearMode_AutoClear);
}

void os_event_set(void* e) { nn::os::SignalEvent(static_cast<nn::os::EventType*>(e)); }

int os_event_wait(void* e, int64_t timeout_ns) {
    return nn::os::WaitImpl(nn::os::AsFutex(static_cast<nn::os::EventType*>(e)), timeout_ns, timeout_ns == 0) ? 0 : -6;
}

void nn_os_event_init(void* event, bool signaled, int clear_mode) {
    nn::os::InitializeEvent(static_cast<nn::os::EventType*>(event), signaled,
                            static_cast<nn::os::EventClearMode>(clear_mode));
}

void nn_os_event_fini(void* event) { nn::os::FinalizeEvent(static_cast<nn::os::EventType*>(event)); }

void nn_os_event_signal(void* event) { nn::os::SignalEvent(static_cast<nn::os::EventType*>(event)); }

void nn_os_event_clear(void* event) { nn::os::ClearEvent(static_cast<nn::os::EventType*>(event)); }

bool nn_os_event_wait(void* event, int64_t timeout_ns, bool try_only) {
    return nn::os::WaitImpl(nn::os::AsFutex(static_cast<nn::os::EventType*>(event)), timeout_ns, try_only);
}

}  // extern "C"
