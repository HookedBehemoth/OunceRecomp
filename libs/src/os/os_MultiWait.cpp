#include "nn/os/os_MultiWait.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>

#include "guest/guest_Thread.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "os_Futex.h"
#include "os_ObjectState.h"

namespace nn::os {

namespace {

using Holder = MultiWaitHolderType;
using Kind = Holder::Kind;

/// A thread in WaitAny, on its stack
struct Waiter {
    explicit Waiter(MultiWaitType* pMultiWait) : pMultiWait(pMultiWait) {}

    MultiWaitType* pMultiWait;
    Holder* pNotified = nullptr;   ///< the first that was signalled while it waits
    host::ConditionVariable changed;
    Waiter* pNext = nullptr;
};

constinit host::Mutex s_Mutex;   ///< every multi-wait's holders, and the waiters
constinit Waiter* s_pWaiters = nullptr;
constinit std::atomic<s32> s_WaiterCount{0};

bool IsReady(const Holder& holder) {
    switch (holder.kind) {
    case Kind::Event: return detail::IsSignaled(*reinterpret_cast<const EventType*>(holder.object));   // (a system event as well)
    case Kind::TimerEvent: return detail::IsReady(*reinterpret_cast<TimerEventType*>(holder.object));
    case Kind::Thread: {
        const guest::Thread* pThread = guest::Thread::Find(reinterpret_cast<const ThreadType*>(holder.object));
        return pThread && pThread->HasEnded();
    }
    case Kind::Semaphore: return detail::IsAvailable(*reinterpret_cast<const SemaphoreType*>(holder.object));
    case Kind::QueueNotEmpty: return !detail::IsEmpty(*reinterpret_cast<const MessageQueueType*>(holder.object));
    case Kind::QueueNotFull: return !detail::IsFull(*reinterpret_cast<const MessageQueueType*>(holder.object));
    case Kind::NativeHandle: break;
    }
    return false;
}

template <typename T>
void Initialize(Holder* pHolder, Kind kind, T* pObject) {
    *pHolder = {};
    pHolder->kind = kind;
    pHolder->object = reinterpret_cast<u64>(pObject);
}

void Append(MultiWaitType* pMultiWait, Holder* pHolder) {
    if (pMultiWait->count == pMultiWait->capacity) {
        pMultiWait->capacity = pMultiWait->capacity != 0 ? pMultiWait->capacity * 2 : 8;
        pMultiWait->ppHolders = static_cast<Holder**>(std::realloc(pMultiWait->ppHolders, static_cast<usize>(pMultiWait->capacity) * sizeof(Holder*)));
    }
    pMultiWait->ppHolders[pMultiWait->count++] = pHolder;
    pHolder->pMultiWait = pMultiWait;
}

/// The first that is ready, and the time at which the next timer is due
Holder* FindReady(const MultiWaitType& multiWait, s64* pDue) {
    for (s32 i = 0; i < multiWait.count; ++i) {
        Holder* pHolder = multiWait.ppHolders[i];
        if (IsReady(*pHolder)) return pHolder;
        if (pHolder->kind != Kind::TimerEvent) continue;
        const s64 due = detail::GetDueNs(*reinterpret_cast<TimerEventType*>(pHolder->object));
        if (due != 0) *pDue = std::min(*pDue, due);
    }
    return nullptr;
}

/// A negative timeout: for ever; 0: only looks. Woken with nothing signalled and nothing ready, it sleeps on
Holder* Wait(MultiWaitType* pMultiWait, s64 timeoutNs) {
    constexpr s64 kLeastSleepNs = 1000;
    const s64 deadline = detail::GetDeadline(timeoutNs);
    Waiter self{pMultiWait};
    const host::ScopedLock lock(s_Mutex);
    self.pNext = s_pWaiters;
    s_pWaiters = &self;
    s_WaiterCount.fetch_add(1);
    Holder* pReady = nullptr;
    for (;;) {
        s64 wake = deadline;
        pReady = self.pNotified ? self.pNotified : FindReady(*pMultiWait, &wake);
        const s64 now = host::NowNs();
        if (pReady || now >= deadline) break;
        self.changed.Wait(s_Mutex, wake == detail::kNever ? host::kForever : std::max(wake - now, kLeastSleepNs));
    }
    s_WaiterCount.fetch_sub(1);
    Waiter** ppAt = &s_pWaiters;
    while (*ppAt != &self) ppAt = &(*ppAt)->pNext;
    *ppAt = self.pNext;
    return pReady;
}

/// Calls visit(waiter, holder) for each thread in WaitAny that waits on the object
template <typename F>
void ForEachWaiterOn(u64 object, F&& visit) {
    if (s_WaiterCount.load() == 0) return;
    const host::ScopedLock lock(s_Mutex);
    for (Waiter* pWaiter = s_pWaiters; pWaiter; pWaiter = pWaiter->pNext) {
        const MultiWaitType& multiWait = *pWaiter->pMultiWait;
        for (s32 i = 0; i < multiWait.count; ++i) {
            if (multiWait.ppHolders[i]->object == object) visit(*pWaiter, multiWait.ppHolders[i]);
        }
    }
}

}  // namespace

void detail::NotifyHolders(u64 object, Kind kind) {
    ForEachWaiterOn(object, [&](Waiter& waiter, Holder* pHolder) {
        if (waiter.pNotified || pHolder->kind != kind) return;
        waiter.pNotified = pHolder;
        waiter.changed.Signal();
    });
}

s32 detail::GetWaiterCount() { return s_WaiterCount.load(); }

void detail::WakeHolders(u64 object) {
    ForEachWaiterOn(object, [](Waiter& waiter, Holder*) { waiter.changed.Signal(); });
}

void InitializeMultiWait(MultiWaitType* pMultiWait) { *pMultiWait = {}; }
void FinalizeMultiWait(MultiWaitType* pMultiWait) {
    std::free(pMultiWait->ppHolders);
    *pMultiWait = {};
}

void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, EventType* pEvent) { Initialize(pHolder, Kind::Event, pEvent); }
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, SystemEventType* pEvent) { Initialize(pHolder, Kind::Event, pEvent); }
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, TimerEventType* pEvent) { Initialize(pHolder, Kind::TimerEvent, pEvent); }
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, ThreadType* pThread) { Initialize(pHolder, Kind::Thread, pThread); }
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, SemaphoreType* pSemaphore) { Initialize(pHolder, Kind::Semaphore, pSemaphore); }
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, MessageQueueType* pQueue, MessageQueueWaitType waitType) {
    switch (waitType) {
    case MessageQueueWaitType_ForNotFull: return Initialize(pHolder, Kind::QueueNotFull, pQueue);
    case MessageQueueWaitType_ForNotEmpty: return Initialize(pHolder, Kind::QueueNotEmpty, pQueue);
    }
    host::Fatal("nn::os::InitializeMultiWaitHolder: no wait type %d of a message queue", static_cast<int>(waitType));
}
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, u32) { Initialize(pHolder, Kind::NativeHandle, static_cast<EventType*>(nullptr)); }
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, InterruptEventType*) { InitializeMultiWaitHolder(pHolder, 0u); }
void FinalizeMultiWaitHolder(MultiWaitHolderType* pHolder) { *pHolder = {}; }
void SetMultiWaitHolderUserData(MultiWaitHolderType* pHolder, u64 userData) { pHolder->userData = userData; }
u64 GetMultiWaitHolderUserData(const MultiWaitHolderType* pHolder) { return pHolder->userData; }

void LinkMultiWaitHolder(MultiWaitType* pMultiWait, MultiWaitHolderType* pHolder) {
    const host::ScopedLock lock(s_Mutex);
    Append(pMultiWait, pHolder);
    for (Waiter* pWaiter = s_pWaiters; pWaiter; pWaiter = pWaiter->pNext) {   // (a thread that waits on it looks at the new holder)
        if (pWaiter->pMultiWait == pMultiWait) pWaiter->changed.Signal();
    }
}

void UnlinkMultiWaitHolder(MultiWaitHolderType* pHolder) {
    const host::ScopedLock lock(s_Mutex);
    MultiWaitType* pMultiWait = pHolder->pMultiWait;
    if (!pMultiWait) return;
    Holder** ppEnd = pMultiWait->ppHolders + pMultiWait->count;
    Holder** ppAt = std::find(pMultiWait->ppHolders, ppEnd, pHolder);
    if (ppAt != ppEnd) {   // (the others keep their order, in which WaitAny looks at them)
        std::copy(ppAt + 1, ppEnd, ppAt);
        --pMultiWait->count;
    }
    pHolder->pMultiWait = nullptr;
}

void UnlinkAllMultiWaitHolder(MultiWaitType* pMultiWait) {
    const host::ScopedLock lock(s_Mutex);
    for (s32 i = 0; i < pMultiWait->count; ++i) pMultiWait->ppHolders[i]->pMultiWait = nullptr;
    pMultiWait->count = 0;
}

void MoveAllMultiWaitHolder(MultiWaitType* pTo, MultiWaitType* pFrom) {
    const host::ScopedLock lock(s_Mutex);
    for (s32 i = 0; i < pFrom->count; ++i) Append(pTo, pFrom->ppHolders[i]);
    pFrom->count = 0;
}

MultiWaitHolderType* WaitAny(MultiWaitType* pMultiWait) { return Wait(pMultiWait, -1); }
MultiWaitHolderType* TryWaitAny(MultiWaitType* pMultiWait) { return Wait(pMultiWait, 0); }
MultiWaitHolderType* TimedWaitAny(MultiWaitType* pMultiWait, s64 timeout) { return Wait(pMultiWait, detail::AtLeastZero(timeout)); }

}  // namespace nn::os
