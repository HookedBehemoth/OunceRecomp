// The pipeline's view phases (one thread's share of every view's phase indices)

#include "agl/agl_CubeMap.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/os/os_Atomic.h"

namespace gsys {

void RenderPipeline::RunViewPhases(u64 viewportVtable) {
    const s32 count = viewCount;
    for (s32 k = 0; k < count; k++) {
        RmViewRecord& view = pViews[k];
        if ((view.flags54dc & RmViewRecord::Flag54dc_Phases) == 0) continue;
        const u32 slot = view.viewSlot;
        nn::os::AtomicRef<u32> claim(pClaims[claimLimit > slot ? slot : 0u].phase);
        s32 index = static_cast<s32>(claim.fetch_add(1));
        if (index > ViewPhaseLast) continue;
        do {
            RunViewPhase(view, index, viewportVtable);
            index = static_cast<s32>(claim.fetch_add(1));
            nn::os::YieldThread();
        } while (index <= ViewPhaseLast);
    }
}

void RenderPipeline::RunViewPhase(RmViewRecord& view, s32 index, u64 viewportVtable) {
    if (index >= ViewPhaseListenerFirst) {
        if (pListener != nullptr) pListener->OnViewJob(0, *this, view, static_cast<u32>(index - ViewPhaseListenerFirst));
        return;
    }
    switch (index) {
    case 0:
        view.smallBlock.WriteBlock();
        break;
    case 1: {
        const ViewItemSet* pItems = itemRenderer.pItems;
        if (pItems == nullptr || itemRenderer.pOptions->occludedEffect != 1 || pItems->enable == 0) break;
        if (!(pItems->mode > 3 || pItems->mode == 2)) break;
        const RenderViewCamera* pCamera = view.pCameras + view.cameraIndex;
        for (s32 i = 0; i < pItems->itemCount; i++) {
            UpdateViewItem(pItems->ppItems[i], view.viewSlot, pCamera, pCamera->frustum.projection, pCamera->frustum.offset,
                           pCamera->frustum.nearZ, pCamera->frustum.farZ, pCamera->frustum.fovy, pCamera->frustum.aspect);
        }
        break;
    }
    case 2:
        shadowModule.BindViewSlots(view);
        break;
    case 3:
        shadowModule.UpdateViewShadow(view);
        if (pLightPrePass != nullptr && pProbeOptions->lightPrePass == 1) {
            const RenderViewCamera* pCamera = view.pCameras;
            UpdateObject3100(pLightPrePass, view.viewSlot, pCamera, pCamera->frustum.projection, pCamera->frustum.offset,
                             pCamera->frustum.nearZ, pCamera->frustum.farZ, pCamera->frustum.fovy, pCamera->frustum.aspect);
        }
        break;
    case 4: {
        UpdateViewFlags(view);
        CreateViewPasses(view, viewportVtable);
        RenderPassConfig& config = *pPassConfig;
        const u32 slot = view.viewSlot;
        agl::DepthBufferExFlag bit = agl::DepthBufferExFlag::None;
        if (NN_UTIL_HAS_ANY(flags3b16, PipelineFlag3b16::ConfigQueueBit)) {
            const s64 set = view.queueSet;
            const ModelView& queues = pQueueSets[queueSetCount > static_cast<u32>(set) ? set : 0];
            bit = static_cast<agl::DepthBufferExFlag>((static_cast<u32>(queues.queues[0].flags) << 3) &
                                                     nn::util::ToUnderlying(agl::DepthBufferExFlag::Queue0Bit1));
        }
        RenderPassConfigEntry& entry = config.pEntries[config.entryCount > slot ? slot : 0u];
        entry.depthBuffer.flags08 = (entry.depthBuffer.flags08 & ~agl::DepthBufferExFlag::Queue0Bit1) | bit;
        break;
    }
    case 5:
        UpdateViewSlot(view.viewSlot);
        break;
    case 6:
        if (pOcclusionQuery != nullptr && pOptions->occlusionQuery == 1)
            UpdateObject3b70(pOcclusionQuery, view.viewSlot, view.pCameras, view.pCameras->frustum.projection);
        break;
    case 7:
        itemRenderer.UpdateView(view);
        break;
    case 8: {
        if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) == 0) break;
        if (pLightMap != nullptr && pProbeOptions->lightMap == 1) UpdateObject3108(pLightMap);
        const agl::env::CubeManager* pProbeSet = pProbes;
        if (pProbeSet == nullptr || pProbeOptions->envCubeMap != 1) break;
        for (s32 i = 0; i < static_cast<s32>(pProbeSet->clusterCount); i++) pProbeSet->pClusters[i].WriteBlock();
        break;
    }
    case 9:
        viewHelper.UpdateView(view, NN_UTIL_HAS_ANY(flags3b14, PipelineFlag3b14::PostEffects) ? 1u : 0u);
        break;
    default:
        break;
    }
}

}  // namespace gsys
