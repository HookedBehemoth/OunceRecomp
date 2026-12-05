#include "nn/os/os_Event.h"

#include <atomic>
#include <climits>
#include <cstring>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>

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

void FutexWait(std::atomic<u32>* pWord, u32 expected) {
    syscall(SYS_futex, pWord, FUTEX_WAIT_PRIVATE, expected, nullptr, nullptr, 0);
}

void FutexWakeAll(std::atomic<u32>* pWord) {
    syscall(SYS_futex, pWord, FUTEX_WAKE_PRIVATE, INT_MAX, nullptr, nullptr, 0);
}

void InitImpl(FutexEvent* e, bool initiallySignaled, EventClearMode clearMode) {
    e->signaled.store(initiallySignaled ? 1u : 0u, std::memory_order_relaxed);
    e->autoclear = clearMode == EventClearMode_AutoClear ? 1u : 0u;
    std::memset(e->reserved, 0, sizeof(e->reserved));
    e->seq.store(0, std::memory_order_relaxed);
}

void SignalImpl(FutexEvent* e) {
    e->signaled.store(1u, std::memory_order_release);
    e->seq.fetch_add(1u, std::memory_order_release);
    FutexWakeAll(&e->seq);
}

void ClearImpl(FutexEvent* e) { e->signaled.store(0u, std::memory_order_release); }

bool TryWaitImpl(FutexEvent* e) {
    if (e->autoclear != 0) {
        u32 expected = 1u;
        return e->signaled.compare_exchange_strong(expected, 0u, std::memory_order_acquire, std::memory_order_relaxed);
    }
    return e->signaled.load(std::memory_order_acquire) != 0;
}

void WaitImpl(FutexEvent* e) {
    for (;;) {
        if (TryWaitImpl(e)) return;
        const u32 q = e->seq.load(std::memory_order_acquire);
        if (e->signaled.load(std::memory_order_relaxed) == 0) FutexWait(&e->seq, q);
    }
}

}  // namespace

void InitializeEvent(EventType* pEvent, bool initiallySignaled, EventClearMode clearMode) {
    InitImpl(AsFutex(pEvent), initiallySignaled, clearMode);
}
void FinalizeEvent(EventType* pEvent) { std::memset(pEvent->storage, 0, sizeof(pEvent->storage)); }
void SignalEvent(EventType* pEvent) { SignalImpl(AsFutex(pEvent)); }
void ClearEvent(EventType* pEvent) { ClearImpl(AsFutex(pEvent)); }
void WaitEvent(EventType* pEvent) { WaitImpl(AsFutex(pEvent)); }
bool TryWaitEvent(EventType* pEvent) { return TryWaitImpl(AsFutex(pEvent)); }

void InitializeSystemEvent(SystemEventType* pEvent, bool initiallySignaled, EventClearMode clearMode) {
    InitImpl(AsFutex(pEvent), initiallySignaled, clearMode);
}
void FinalizeSystemEvent(SystemEventType* pEvent) { std::memset(pEvent->storage, 0, sizeof(pEvent->storage)); }
void SignalSystemEvent(SystemEventType* pEvent) { SignalImpl(AsFutex(pEvent)); }
void ClearSystemEvent(SystemEventType* pEvent) { ClearImpl(AsFutex(pEvent)); }
void WaitSystemEvent(SystemEventType* pEvent) { WaitImpl(AsFutex(pEvent)); }
bool TryWaitSystemEvent(SystemEventType* pEvent) { return TryWaitImpl(AsFutex(pEvent)); }

}  // namespace nn::os
