#pragma once

#include "nn/os/os_MessageQueue.h"
#include "nn/os/os_MultiWait.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_Semaphore.h"
#include "nn/os/os_TimerEvent.h"

/// What nn::os' files ask of each other's objects
namespace nn::os::detail {

/// The game's thread that a lock's owner (the PC's thread id, or 0) is, as the SDK answers it: 0, or one of these
constexpr u32 kResultNotOwned = 0x1C03, kResultThreadNotFound = 0x1E03;
u32 FindOwner(ThreadType** ppOutThread, u32 owner);

struct MutexState {
    u32 owner;   ///< the PC's thread id, or 0
    u32 count;
    u32 state;
};
MutexState GetState(const MutexType& mutex);
/// Gives up a mutex however often the calling thread locked it: how often that was, for Relock
u32 ReleaseAll(MutexType* pMutex);
void Relock(MutexType* pMutex, u32 count);
/// For a signalled thread, which locked it `count` times. True: it was free, and is the thread's now. False: its holder calls
/// GiveToSignaled in place of the unlock
bool TakeOrPromise(MutexType* pMutex, u32 thread, u32 count);
/// The calling thread's mutex, which it unlocks, to the first signalled thread that waits for it
void GiveToSignaled(MutexType* pMutex);
/// Its holder is another thread from now on; isPromised: and yet another waits for it as that one did
void Give(MutexType* pMutex, u32 thread, u32 count, bool isPromised);

/// At a thread's end: call(pDestructor, value) for the values of its slots, which are 0 afterwards
void InvokeTlsDestructors(void (*call)(void (*pDestructor)(u64), u64 value));

/// Whether it is signalled, once it is if it is due
bool IsReady(TimerEventType& timer);
bool IsSignaled(const EventType& event);
/// The threads that sleep in a wait on it, or are about to
u32 GetSleeperCount(const EventType& event);
/// 0: stopped
s64 GetDueNs(TimerEventType& timer);
bool IsAvailable(const SemaphoreType& semaphore);
bool IsEmpty(const MessageQueueType& queue);
bool IsFull(const MessageQueueType& queue);

/// The object at that address was signalled: a thread in WaitAny with a holder of it of that kind takes the holder, whatever
/// becomes of the object until the thread runs. After the change, as WaitAny looks at the object after it is known to wait
void NotifyHolders(u64 object, MultiWaitHolderType::Kind kind);
/// The threads in WaitAny: one that is counted has looked at its objects, or takes what is signalled from now on
s32 GetWaiterCount();
/// The object's time changed: the threads in WaitAny with a holder of it look again
void WakeHolders(u64 object);

}  // namespace nn::os::detail
