#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_ViewClusters.h"

#include "agl/agl_ComputeList.h"
#include "agl/agl_GpuEvent.h"
#include "engine/engine_System.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

namespace {

constexpr s32 kOwnNumber = -1;

/// The view's event and its value, taken by the first who needs them
void TakeEvent(RmViewRecord& view, agl::GpuEventManager& manager) {
    nn::os::LockMutex(&view.eventMutex);
    if (view.eventIndex == RmViewRecord::NoEvent) {
        view.eventValue = static_cast<u32>(agl::GpuEventManager::TakeValue());
        view.eventIndex = static_cast<u16>(manager.TakeEvent());
    }
    nn::os::UnlockMutex(&view.eventMutex);
}

}  // namespace

void DispatchViewClusters(RenderPipeline& pipeline, agl::DrawHolder& parent, s32 viewIndex, bool waitsForParent) {
    agl::GpuEventManager& manager = agl::GpuEventManager::Get();
    const u32 viewCount = static_cast<u32>(pipeline.viewCount);

    agl::DrawHolder holder;
    const u32 kind = NN_UTIL_HAS_ANY(pipeline.flags3b20, PipelineFlag3b20::ClusterList) ? 1u : 0u;
    agl::BeginComputeList(holder, &parent, kind, 0, kOwnNumber);
    if (waitsForParent) {
        const u32 value = static_cast<u32>(agl::GpuEventManager::TakeValue());
        const u16 event = static_cast<u16>(manager.TakeEvent());
        manager.Signal(parent, event, value);
        manager.Wait(holder, event, value);
    }
    RmViewRecord& view = pipeline.pViews[static_cast<u32>(viewIndex) < viewCount ? static_cast<u32>(viewIndex) : 0u];
    agl::DispatchViewFrustumCluster(reinterpret_cast<agl::ViewFrustumCluster&>(view.smallBlock), holder);
    TakeEvent(view, manager);
    manager.Signal(holder, view.eventIndex, view.eventValue);
    agl::EndComputeList(holder);
}

}  // namespace gsys
