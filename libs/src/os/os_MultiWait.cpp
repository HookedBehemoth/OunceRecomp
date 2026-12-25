#include "nn/os/os_MultiWait.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <limits>

#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "os_ObjectState.h"
#include "os_WatchedObjects.h"

namespace nn::os {

namespace {

using Holder = MultiWaitHolderType;

constinit host::Mutex s_Mutex;   ///< every multi-wait's holders, and what they watch
constinit host::ConditionVariable s_Changed;
constinit std::atomic<s32> s_WaitingCount{0};

constinit detail::WatchedObjects s_Watched;

/// 0: a holder that is never ready
u64 GetWatched(const Holder& holder) {
    return holder.kind == Holder::Kind::Thread || holder.kind == Holder::Kind::NativeHandle ? 0 : holder.object;
}

bool IsReady(const Holder& holder) {
    switch (holder.kind) {
    case Holder::Kind::Event: return TryWaitEvent(reinterpret_cast<EventType*>(holder.object));   // (a system event as well: the same futex event)
    case Holder::Kind::TimerEvent: return detail::IsReady(*reinterpret_cast<TimerEventType*>(holder.object));
    case Holder::Kind::Semaphore: return detail::IsAvailable(*reinterpret_cast<const SemaphoreType*>(holder.object));
    case Holder::Kind::QueueNotEmpty: return !detail::IsEmpty(*reinterpret_cast<const MessageQueueType*>(holder.object));
    case Holder::Kind::QueueNotFull: return !detail::IsFull(*reinterpret_cast<const MessageQueueType*>(holder.object));
    case Holder::Kind::Thread:
    case Holder::Kind::NativeHandle: break;
    }
    return false;
}

template <typename T>
void Initialize(Holder* pHolder, Holder::Kind kind, T* pObject) {
    *pHolder = {reinterpret_cast<u64>(pObject), 0, nullptr, kind};
}

void Append(MultiWaitType* pMultiWait, Holder* pHolder) {
    if (pMultiWait->count == pMultiWait->capacity) {
        pMultiWait->capacity = pMultiWait->capacity != 0 ? pMultiWait->capacity * 2 : 8;
        pMultiWait->ppHolders = static_cast<Holder**>(std::realloc(pMultiWait->ppHolders, static_cast<usize>(pMultiWait->capacity) * sizeof(Holder*)));
    }
    pMultiWait->ppHolders[pMultiWait->count++] = pHolder;
    pHolder->pMultiWait = pMultiWait;
}

/// A negative timeout: for ever; 0: only looks. A timer's time ends the sleep by itself, every other change wakes it. Woken
/// with nothing ready, by a change that another thread has taken already, it sleeps on (as the SDK's InternalWaitAnyImpl does)
Holder* Wait(MultiWaitType* pMultiWait, s64 timeoutNs) {
    constexpr s64 kNever = std::numeric_limits<s64>::max(), kLeastSleepNs = 1000;
    const s64 deadline = timeoutNs < 0 ? kNever : host::NowNs() + timeoutNs;
    const host::ScopedLock lock(s_Mutex);
    s_WaitingCount.fetch_add(1);
    Holder* pReady = nullptr;
    for (;;) {
        s64 wake = deadline;
        for (s32 i = 0; i < pMultiWait->count && !pReady; ++i) {
            Holder* pHolder = pMultiWait->ppHolders[i];
            if (IsReady(*pHolder)) {
                pReady = pHolder;
            } else if (pHolder->kind == Holder::Kind::TimerEvent) {
                const s64 due = detail::GetDueNs(*reinterpret_cast<TimerEventType*>(pHolder->object));
                if (due != 0) wake = std::min(wake, due);
            }
        }
        const s64 now = host::NowNs();
        if (pReady || now >= deadline) break;
        s_Changed.Wait(s_Mutex, wake == kNever ? host::kForever : std::max(wake - now, kLeastSleepNs));
    }
    s_WaitingCount.fetch_sub(1);
    return pReady;
}

}  // namespace

/// (The SDK's objects have a list of the holders linked to them, and each change of one notifies them all.) Only an object that a linked holder watches wakes them: woken by every event of the game, three idle network threads made
/// more than half of its context switches. The look is under the lock, as a link and a wait's own look are: a link before it is
/// seen here, one after it is followed by a look that sees the change
void detail::WakeWaitAny(u64 object) {
    if (s_WaitingCount.load() == 0) return;
    {
        const host::ScopedLock lock(s_Mutex);
        if (!s_Watched.Has(object)) return;
    }
    s_Changed.Broadcast();
}

void InitializeMultiWait(MultiWaitType* pMultiWait) { *pMultiWait = {}; }
void FinalizeMultiWait(MultiWaitType* pMultiWait) {
    std::free(pMultiWait->ppHolders);
    *pMultiWait = {};
}

void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, EventType* pEvent) { Initialize(pHolder, Holder::Kind::Event, pEvent); }
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, SystemEventType* pEvent) { Initialize(pHolder, Holder::Kind::Event, pEvent); }
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, TimerEventType* pEvent) { Initialize(pHolder, Holder::Kind::TimerEvent, pEvent); }
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, ThreadType* pThread) { Initialize(pHolder, Holder::Kind::Thread, pThread); }
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, SemaphoreType* pSemaphore) { Initialize(pHolder, Holder::Kind::Semaphore, pSemaphore); }
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, MessageQueueType* pQueue, MessageQueueWaitType waitType) {
    switch (waitType) {
    case MessageQueueWaitType_ForNotFull: return Initialize(pHolder, Holder::Kind::QueueNotFull, pQueue);
    case MessageQueueWaitType_ForNotEmpty: return Initialize(pHolder, Holder::Kind::QueueNotEmpty, pQueue);
    }
    host::Fatal("nn::os::InitializeMultiWaitHolder: no wait type %d of a message queue", static_cast<int>(waitType));
}
void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, u32) { Initialize(pHolder, Holder::Kind::NativeHandle, static_cast<EventType*>(nullptr)); }
void FinalizeMultiWaitHolder(MultiWaitHolderType* pHolder) { *pHolder = {}; }
void SetMultiWaitHolderUserData(MultiWaitHolderType* pHolder, u64 userData) { pHolder->userData = userData; }
u64 GetMultiWaitHolderUserData(const MultiWaitHolderType* pHolder) { return pHolder->userData; }

void LinkMultiWaitHolder(MultiWaitType* pMultiWait, MultiWaitHolderType* pHolder) {
    {
        const host::ScopedLock lock(s_Mutex);
        Append(pMultiWait, pHolder);
        s_Watched.Add(GetWatched(*pHolder));
    }
    s_Changed.Broadcast();   // (a thread that waits on this multi-wait looks at the new holder)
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
    for (s32 i = 0; i < pMultiWait->count; ++i) {
        s_Watched.Remove(GetWatched(*pMultiWait->ppHolders[i]));
        pMultiWait->ppHolders[i]->pMultiWait = nullptr;
    }
    pMultiWait->count = 0;
}

void MoveAllMultiWaitHolder(MultiWaitType* pTo, MultiWaitType* pFrom) {
    const host::ScopedLock lock(s_Mutex);
    for (s32 i = 0; i < pFrom->count; ++i) Append(pTo, pFrom->ppHolders[i]);
    pFrom->count = 0;
}

MultiWaitHolderType* WaitAny(MultiWaitType* pMultiWait) { return Wait(pMultiWait, -1); }
MultiWaitHolderType* TryWaitAny(MultiWaitType* pMultiWait) { return Wait(pMultiWait, 0); }
MultiWaitHolderType* TimedWaitAny(MultiWaitType* pMultiWait, s64 timeout) { return Wait(pMultiWait, timeout > 0 ? timeout : 0); }

}  // namespace nn::os
