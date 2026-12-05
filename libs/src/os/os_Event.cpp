#include "nn/os/os_Event.h"
#include "nn/os/os_SyncApi.h"
#include "os_Futex.h"

#include <atomic>
#include <cstring>

namespace nn::os {

namespace {

struct FutexEvent {
    std::atomic<u32> signaled;   // 0 or 1
    u8 autoclear;                // 1: AutoClear, 0: ManualClear
    u8 reserved[3];
    std::atomic<u32> seq;        // incremented on every Signal
};
static_assert(sizeof(FutexEvent) <= sizeof(EventType));
static_assert(alignof(FutexEvent) <= alignof(EventType));
static_assert(sizeof(FutexEvent) <= sizeof(SystemEventType));
static_assert(alignof(FutexEvent) <= alignof(SystemEventType));

FutexEvent* AsFutex(EventType* pEvent) { return reinterpret_cast<FutexEvent*>(pEvent->storage); }
FutexEvent* AsFutex(SystemEventType* pEvent) { return reinterpret_cast<FutexEvent*>(pEvent->storage); }

void InitImpl(FutexEvent* e, bool initiallySignaled, EventClearMode clearMode) {
    e->signaled.store(initiallySignaled ? 1u : 0u, std::memory_order_relaxed);
    e->autoclear = clearMode == EventClearMode_AutoClear ? 1u : 0u;
    std::memset(e->reserved, 0, sizeof(e->reserved));
    e->seq.store(0, std::memory_order_release);
}

void SignalImpl(FutexEvent* e) {
    e->signaled.store(1u, std::memory_order_release);
    e->seq.fetch_add(1u, std::memory_order_release);
    detail::FutexWakeAll(&e->seq);
}

void ClearImpl(FutexEvent* e) { e->signaled.store(0u, std::memory_order_release); }

bool TryWaitImpl(FutexEvent* e) {
    if (e->autoclear != 0) {
        u32 expected = 1u;
        return e->signaled.compare_exchange_strong(expected, 0u, std::memory_order_acquire, std::memory_order_relaxed);
    }
    return e->signaled.load(std::memory_order_acquire) != 0;
}

bool WaitImpl(FutexEvent* e, s64 timeoutNs, bool tryOnly) {
    if (tryOnly) return TryWaitImpl(e);
    const s64 deadline = timeoutNs > 0 ? detail::NowNs() + timeoutNs : 0;
    for (;;) {
        if (TryWaitImpl(e)) return true;
        const u32 q = e->seq.load(std::memory_order_acquire);
        if (e->signaled.load(std::memory_order_relaxed) != 0) continue;
        if (timeoutNs > 0) {
            const s64 rem = deadline - detail::NowNs();
            if (rem <= 0) return TryWaitImpl(e);
            detail::FutexWaitTimeout(&e->seq, q, rem);
        } else {
            detail::FutexWait(&e->seq, q);
        }
    }
}

}  // namespace

void InitializeEvent(EventType* pEvent, bool initiallySignaled, EventClearMode clearMode) {
    InitImpl(AsFutex(pEvent), initiallySignaled, clearMode);
}
void FinalizeEvent(EventType* pEvent) { std::memset(pEvent->storage, 0, sizeof(pEvent->storage)); }
void SignalEvent(EventType* pEvent) { SignalImpl(AsFutex(pEvent)); }
void ClearEvent(EventType* pEvent) { ClearImpl(AsFutex(pEvent)); }
void WaitEvent(EventType* pEvent) { WaitImpl(AsFutex(pEvent), 0, false); }
bool TryWaitEvent(EventType* pEvent) { return TryWaitImpl(AsFutex(pEvent)); }

void InitializeSystemEvent(SystemEventType* pEvent, bool initiallySignaled, EventClearMode clearMode) {
    InitImpl(AsFutex(pEvent), initiallySignaled, clearMode);
}
void FinalizeSystemEvent(SystemEventType* pEvent) { std::memset(pEvent->storage, 0, sizeof(pEvent->storage)); }
void SignalSystemEvent(SystemEventType* pEvent) { SignalImpl(AsFutex(pEvent)); }
void ClearSystemEvent(SystemEventType* pEvent) { ClearImpl(AsFutex(pEvent)); }
void WaitSystemEvent(SystemEventType* pEvent) { WaitImpl(AsFutex(pEvent), 0, false); }
bool TryWaitSystemEvent(SystemEventType* pEvent) { return TryWaitImpl(AsFutex(pEvent)); }

}  // namespace nn::os

extern "C" {

struct os_event {
    volatile uint32_t state;
    volatile uint32_t waiters;
    uint32_t manual;
};

namespace {

std::atomic<u32>* EvState(struct os_event* e) {
    return reinterpret_cast<std::atomic<u32>*>(const_cast<uint32_t*>(&e->state));
}

std::atomic<u32>* EvWaiters(struct os_event* e) {
    return reinterpret_cast<std::atomic<u32>*>(const_cast<uint32_t*>(&e->waiters));
}

bool OsEventTry(struct os_event* e) {
    auto* st = EvState(e);
    if (e->manual) return st->load(std::memory_order_seq_cst) != 0;
    u32 expected = 1u;
    return st->load(std::memory_order_seq_cst) != 0 && st->compare_exchange_strong(expected, 0u, std::memory_order_seq_cst);
}

}  // namespace

void os_event_init(struct os_event* e, bool manual, bool set) {
    e->manual = manual ? 1u : 0u;
    EvWaiters(e)->store(0u, std::memory_order_relaxed);
    EvState(e)->store(set ? 1u : 0u, std::memory_order_seq_cst);
}

void os_event_set(struct os_event* e) {
    auto* st = EvState(e);
    st->store(1u, std::memory_order_seq_cst);
    if (EvWaiters(e)->load(std::memory_order_seq_cst) != 0) {
        if (e->manual) nn::os::detail::FutexWakeAll(st);
        else nn::os::detail::FutexWake(st, 1);
    }
}

int os_event_wait(struct os_event* e, int64_t timeout_ns) {
    if (OsEventTry(e)) return 0;
    if (timeout_ns == 0) return -6;
    const s64 deadline = timeout_ns < 0 ? -1 : nn::os::detail::NowNs() + timeout_ns;
    auto* st = EvState(e);
    auto* wt = EvWaiters(e);
    wt->fetch_add(1u, std::memory_order_seq_cst);
    int r = 0;
    while (!OsEventTry(e)) {
        if (!nn::os::detail::FutexWaitUntil(st, 0u, deadline) || (deadline >= 0 && nn::os::detail::NowNs() >= deadline)) {
            r = OsEventTry(e) ? 0 : -6;
            break;
        }
    }
    wt->fetch_sub(1u, std::memory_order_seq_cst);
    return r;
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
