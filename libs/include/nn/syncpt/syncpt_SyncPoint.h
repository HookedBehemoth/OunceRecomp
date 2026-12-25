#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gs/gs_NativeSync.h"
#include "nn/os/os_Event.h"
#include "nn/os/os_MultiWait.h"
#include "nn/types.h"

/// The console's GPU sync points and the events that wait for them, which the SDK and the game's movie library take from a
/// library the image does not carry. There is no GPU timeline to wait on here: every sync point counts as reached, but the
/// video decoders' fences (nn::gs::VideoFences)
namespace nn::syncpt {

GUEST_ANSWER_SDK(1, "one library") u32 GetLibraryVersion();

namespace sdk {

enum LibraryOptions : u32 {};

/// A native sync
using SyncPointHandle = gs::NativeSyncHandle;

/// A system event, in the game's memory
struct SyncPointEventType {
    os::SystemEventType event;
};

GUEST_ANSWER_SDK(0, "there is nothing to set up", _ZN2nn6syncpt3sdk12InitializeExEPvmNS1_14LibraryOptionsE)
u32 InitializeEx(u8* pMemory, u64 size, LibraryOptions options);

// (as the native syncs' functions, which are the same in the SDK)
GUEST_ANSWER_SDK(0, "as WaitNativeSync", _ZN2nn6syncpt3sdk13WaitSyncPointERKNS1_15SyncPointHandleE) u32 WaitSyncPoint(const SyncPointHandle& sync);
GUEST_REPLACE_SDK(_ZN2nn6syncpt3sdk16TryWaitSyncPointERKNS1_15SyncPointHandleE) bool TryWaitSyncPoint(const SyncPointHandle& sync);
GUEST_REPLACE_SDK(_ZN2nn6syncpt3sdk18TimedWaitSyncPointERKNS1_15SyncPointHandleENS_8TimeSpanE)
bool TimedWaitSyncPoint(const SyncPointHandle& sync, s64 timeout);

GUEST_REPLACE_SDK() u32 CreateSyncPointEvent(SyncPointEventType* pEvent);
GUEST_REPLACE_SDK() void DestroySyncPointEvent(SyncPointEventType* pEvent);
/// Signals the event when the sync point is reached: at once, but for a video fence
GUEST_REPLACE_SDK(_ZN2nn6syncpt3sdk21RequestSyncPointEventEPNS1_18SyncPointEventTypeERKNS1_15SyncPointHandleE)
u32 RequestSyncPointEvent(SyncPointEventType* pEvent, const SyncPointHandle& sync);
/// Clears it too, for the next request
GUEST_REPLACE_SDK() void CancelSyncPointEvent(SyncPointEventType* pEvent);
GUEST_REPLACE_SDK() bool TryWaitSyncPointEvent(const SyncPointEventType* pEvent);
GUEST_REPLACE_SDK() void InitializeMultiWaitHolder(os::MultiWaitHolderType* pHolder, SyncPointEventType* pEvent);

// ---- conversions ----

GUEST_REPLACE_SDK(_ZN2nn6syncpt3sdk32MakeNvRmFenceFromSyncPointHandleEPjS2_RKNS1_15SyncPointHandleE)
void MakeNvRmFenceFromSyncPointHandle(u32* pOutId, u32* pOutValue, const SyncPointHandle& sync);
/// One that is reached
GUEST_REPLACE_SDK() SyncPointHandle MakeSyncPointHandleFromNvRmFence(u32 id, u32 value);
/// The same words
GUEST_REPLACE_SDK(_ZN2nn6syncpt3sdk39MakeNativeSyncHandleFromSyncPointHandleERKNS1_15SyncPointHandleE)
gs::NativeSyncHandle MakeNativeSyncHandleFromSyncPointHandle(const SyncPointHandle& sync);

}  // namespace sdk

}  // namespace nn::syncpt
