#pragma once

#include <cstddef>

#include "engine/engine_Boundary.h"
#include "nn/os/os_Event.h"
#include "nn/os/os_MessageQueue.h"
#include "nn/os/os_Semaphore.h"
#include "nn/os/os_TimerEvent.h"
#include "nn/types.h"

namespace nn::os {

struct ThreadType;
struct InterruptEventType;
struct MultiWaitHolderType;

/// The objects a thread waits on together, in the game's memory: of the SDK's object only the first words are used
struct MultiWaitType {
    MultiWaitHolderType** ppHolders;   ///< the host's
    s32 count, capacity;
    u64 reserved[4];
};
static_assert(sizeof(MultiWaitType) == 0x30);

/// One of them
struct MultiWaitHolderType {
    enum class Kind : u32 {
        Event,
        TimerEvent,
        Thread,   ///< ready from the thread's end on
        Semaphore,
        QueueNotEmpty,
        QueueNotFull,
        NativeHandle,   ///< never ready: there is no kernel behind it
    };
    MultiWaitType* pMultiWait;   ///< null: linked to none
    Kind kind;
    u32 reserved0;
    u64 reserved1[4];
    u64 object;     ///< its address; 0: a native handle
    u64 userData;   ///< (the SDK's own code reads it here)
};
static_assert(offsetof(MultiWaitHolderType, object) == 0x30 && offsetof(MultiWaitHolderType, userData) == 0x38 && sizeof(MultiWaitHolderType) == 0x40);

enum MessageQueueWaitType {
    MessageQueueWaitType_ForNotFull = 1,
    MessageQueueWaitType_ForNotEmpty = 2,
};

GUEST_REPLACE_SDK() void InitializeMultiWait(MultiWaitType* pMultiWait);
GUEST_REPLACE_SDK() void FinalizeMultiWait(MultiWaitType* pMultiWait);

GUEST_REPLACE_SDK() void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, EventType* pEvent);
GUEST_REPLACE_SDK() void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, SystemEventType* pEvent);
GUEST_REPLACE_SDK() void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, TimerEventType* pEvent);
GUEST_REPLACE_SDK() void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, ThreadType* pThread);
GUEST_REPLACE_SDK() void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, SemaphoreType* pSemaphore);
GUEST_REPLACE_SDK() void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, MessageQueueType* pQueue, MessageQueueWaitType waitType);
GUEST_REPLACE_SDK() void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, u32 handle);
/// No interrupt comes: never ready
GUEST_REPLACE_SDK() void InitializeMultiWaitHolder(MultiWaitHolderType* pHolder, InterruptEventType* pEvent);
/// Unlinked before; its object may be gone already
GUEST_REPLACE_SDK() void FinalizeMultiWaitHolder(MultiWaitHolderType* pHolder);
GUEST_REPLACE_SDK() void SetMultiWaitHolderUserData(MultiWaitHolderType* pHolder, u64 userData);
GUEST_REPLACE_SDK() u64 GetMultiWaitHolderUserData(const MultiWaitHolderType* pHolder);

GUEST_REPLACE_SDK() void LinkMultiWaitHolder(MultiWaitType* pMultiWait, MultiWaitHolderType* pHolder);
GUEST_REPLACE_SDK() void UnlinkMultiWaitHolder(MultiWaitHolderType* pHolder);
GUEST_REPLACE_SDK() void UnlinkAllMultiWaitHolder(MultiWaitType* pMultiWait);
GUEST_REPLACE_SDK() void MoveAllMultiWaitHolder(MultiWaitType* pTo, MultiWaitType* pFrom);

/// The first holder that is ready, else the first that is signalled. The object keeps its signal, also an event that clears
/// itself: the caller takes it from there
GUEST_REPLACE_SDK() MultiWaitHolderType* WaitAny(MultiWaitType* pMultiWait);
/// Null: none is ready
GUEST_REPLACE_SDK() MultiWaitHolderType* TryWaitAny(MultiWaitType* pMultiWait);
GUEST_REPLACE_SDK(_ZN2nn2os12TimedWaitAnyEPNS0_13MultiWaitTypeENS_8TimeSpanE)
MultiWaitHolderType* TimedWaitAny(MultiWaitType* pMultiWait, s64 timeout);

}  // namespace nn::os
