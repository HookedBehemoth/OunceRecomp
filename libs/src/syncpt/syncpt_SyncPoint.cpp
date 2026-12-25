#include "nn/syncpt/syncpt_SyncPoint.h"

#include "nn/gs/gs_VideoFences.h"

namespace nn::syncpt::sdk {

bool TryWaitSyncPoint(const SyncPointHandle& sync) { return gs::TryWaitNativeSync(sync); }
bool TimedWaitSyncPoint(const SyncPointHandle& sync, s64 timeout) { return gs::TimedWaitNativeSync(sync, timeout); }

u32 CreateSyncPointEvent(SyncPointEventType* pEvent) { return os::CreateSystemEvent(&pEvent->event, os::EventClearMode_ManualClear, false); }
void DestroySyncPointEvent(SyncPointEventType* pEvent) {
    gs::GetVideoFences().Cancel(&pEvent->event);
    os::DestroySystemEvent(&pEvent->event);
}

u32 RequestSyncPointEvent(SyncPointEventType* pEvent, const SyncPointHandle& sync) {
    if (!gs::GetVideoFences().SignalWhenReached(&pEvent->event, sync)) os::SignalSystemEvent(&pEvent->event);
    return 0;
}
void CancelSyncPointEvent(SyncPointEventType* pEvent) {
    gs::GetVideoFences().Cancel(&pEvent->event);
    os::ClearSystemEvent(&pEvent->event);
}
bool TryWaitSyncPointEvent(const SyncPointEventType* pEvent) { return !gs::GetVideoFences().IsWaiting(&pEvent->event); }

void InitializeMultiWaitHolder(os::MultiWaitHolderType* pHolder, SyncPointEventType* pEvent) {
    os::InitializeMultiWaitHolder(pHolder, &pEvent->event);
}

void MakeNvRmFenceFromSyncPointHandle(u32* pOutId, u32* pOutValue, const SyncPointHandle&) {
    if (pOutId) *pOutId = 0;
    if (pOutValue) *pOutValue = 0;
}

SyncPointHandle MakeSyncPointHandleFromNvRmFence(u32, u32) { return {}; }   // engine: no hardware fence, so a reached one
gs::NativeSyncHandle MakeNativeSyncHandleFromSyncPointHandle(const SyncPointHandle& sync) { return sync; }

}  // namespace nn::syncpt::sdk
