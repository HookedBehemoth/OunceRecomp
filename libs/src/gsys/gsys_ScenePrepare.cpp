// What the scene needs before it is drawn (pass_vegetation_compute)
#include "agl/agl_ComputeList.h"
#include "agl/agl_CubeMap.h"
#include "agl/agl_OcclusionQuery.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_CameraAlpha.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_LightExposure.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SkyTables.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

using namespace scene;

namespace {

constexpr s32 kTexture_Sky = 24;
constexpr u64 kSwitch_Started = 1u << 2;

u32 GetViewIndex(const ColorCopyEvent& event) {
    const u32 viewSlot = event.pView->viewSlot;
    return viewSlot < static_cast<u32>(event.pPipeline->viewCount) ? viewSlot : 0;
}

}  // namespace

agl::OcclusionQueryContext& GetOcclusionQueries() {
    struct Objects {
        u8 reserved00[8] = {};
        agl::OcclusionQueryContext* pOcclusionQueries = nullptr;   // +0x08
    };
    struct PipelineList {
        u8 reserved00[0x58] = {};
        const Objects* pObjects = nullptr;   // +0x58
    };
    static_assert(NN_OFFSETOF(PipelineList, pObjects) == 0x58);
    return *GetObject<PipelineList>(engine::GetAddresses().pPipelineList).pObjects->pOcclusionQueries;
}

void ColorCopyPass::Prepare(const ColorCopyEvent& event) {
    if (event.kind != ColorCopyEvent::Kind_View) return;
    if (event.phase == ColorCopyEvent::Phase_Draw) PrepareView(event);
    if (event.phase == ColorCopyEvent::Phase_Middle) PrepareMiddle(event);
}

void ColorCopyPass::PrepareMiddle(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    event1328.Signal(holder);
    const bool isProbeView = (event.pView->flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) != 0;
    if (isProbeView && event.pPipeline->clockStep > 0.0f) static_cast<agl::env::CubeProbeCopy*>(pCubeMaps)->Draw(holder);
    calls.prepare_requests(pRequests, &holder);
}

/// The foliage's work into a list of its own, or into the frame's; what follows it waits on the events either way
void ColorCopyPass::DispatchFoliage(agl::DrawHolder& holder, RmViewRecord& view) {
    auto& foliage = GetObject<FoliageSystem>(engine::GetAddresses().pFoliageSystem);
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder compute;
    if (UsesCompute(ListOption_Foliage)) {
        agl::BeginComputeList(compute, &holder, listOptions & ListOption_Compute, 0, kAnySortKey);
        calls.foliage_lists_reset(&compute, 0);
        foliage.DispatchCulling(compute, view);
        foliageCullingEvent.Signal(compute);
        foliage.DispatchMeshPlacement(compute, view);
        foliagePlacementEvent.Signal(compute);
        foliage.DispatchShadowImpostors(compute, view);
    } else {
        calls.foliage_lists_reset(&holder, 1);
        foliage.DispatchCulling(holder, view);
        foliage.DispatchMeshPlacement(holder, view);
        foliage.DispatchShadowImpostors(holder, view);
        agl::BeginComputeList(compute, &holder, listOptions & ListOption_Compute, 0, kAnySortKey);
        foliageCullingEvent.Signal(compute);
        foliagePlacementEvent.Signal(compute);
    }
    surfaceEvent.Signal(compute);
    calls.frame_list_end_submit(&compute);
}

void ColorCopyPass::PrepareView(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    const ViewCameraHolder& cameras = *event.pPipeline->pViews[GetViewIndex(event)].pCameraHolder;
    const bool keepsTarget = (cameras.flags8e9 & ViewCameraHolder::Flag8e9_KeepTarget) != 0;
    if (!keepsTarget) DispatchFoliage(holder, view);

    agl::OcclusionQueryContext& queries = GetOcclusionQueries();
    event.pPipeline->pPassConfig->GetEntry(viewSlot).depthBuffer.DrawOcclusionDepth(
        holder, queries, reinterpret_cast<const agl::OcclusionDepthView&>(view));
    if (queries.pQuerySet != nullptr && (queries.status & agl::OcclusionQueryContext::Status_Ran) != 0) {
        nvn::GetProcs().CommandBufferBarrier(holder.pCommands, nvn::BarrierBits_OrderIndirectData);
    }
    pCameraAlphaRenderer->Draw(holder, viewSlot);
    calls.pass_end_view_images(pEnd, &holder, viewSlot, event.pPipeline, pWetInputs, pUnk0be0);

    const auto drawSky = [&](Sky& sky) {
        calls.sky_bake_on_demand_gate(&sky, &holder, viewSlot);
        DrawSkyTables(sky, holder, viewSlot);
    };
    if (!keepsTarget && (pSky->flags & Sky::Flag_Copy) != 0) {
        drawSky(*pSky);
        drawSky(*pFrameSky);
    }
    if ((pSky->flags & Sky::Flag_Copy) != 0) SetTexture(view, kTexture_Sky, &pSky->pFogSettings->table);

    if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) != 0) {
        constexpr u8 kStartFrames = 5;
        if ((switches & kSwitch_Started) == 0) {
            if (startFrames < kStartFrames) {
                ++startFrames;
            } else {
                switches |= kSwitch_Started;
            }
        }
        calls.noise_gen_holder_render(pWetInputs, &holder);
    }
    pExposure->MakeRecord(holder, pSky->pFogSettings[viewSlot < pSky->viewCount ? viewSlot : 0].table);
}

}  // namespace gsys
