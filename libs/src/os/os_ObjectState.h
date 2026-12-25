#pragma once

#include "nn/os/os_MessageQueue.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_Semaphore.h"
#include "nn/os/os_TimerEvent.h"

/// What nn::os' files ask of each other's objects
namespace nn::os::detail {

struct MutexState {
    u32 owner;   ///< the PC's thread id, or 0
    u32 count;
    u32 state;
};
MutexState GetState(const MutexType& mutex);
/// Gives up a mutex however often the calling thread locked it: how often that was, for Relock
u32 ReleaseAll(MutexType* pMutex);
void Relock(MutexType* pMutex, u32 count);

/// Whether it is signalled, once it is if it is due
bool IsReady(TimerEventType& timer);
/// 0: stopped
s64 GetDueNs(TimerEventType& timer);
bool IsAvailable(const SemaphoreType& semaphore);
bool IsEmpty(const MessageQueueType& queue);
bool IsFull(const MessageQueueType& queue);

/// After every change of the object at that address that can make a holder of it ready: the threads in WaitAny look again
void WakeWaitAny(u64 object);

}  // namespace nn::os::detail
