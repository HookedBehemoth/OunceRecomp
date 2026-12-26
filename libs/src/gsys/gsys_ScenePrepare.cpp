// What the scene needs before it is drawn (pass_vegetation_compute)
#include "agl/agl_ComputeList.h"
#include "agl/agl_CubeMap.h"
#include "agl/agl_OcclusionQuery.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_CameraAlpha.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_DrawRequests.h"
#include "gsys/gsys_EndViewPoints.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_NoiseTexture.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SkyTables.h"
#include "nn/gfx/gfx_CommandBuffer.h"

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
    return *static_cast<PipelineList*>(engine::pPipelineList)->pObjects->pOcclusionQueries;
}

void ColorCopyPass::EndObject::DrawPoints(agl::DrawHolder& holder, u32 viewSlot, const EndTexture& texture) {
    const auto draw = [&](EndViewPoints& points, const auto& getTexture) {
        if (points.pViews[viewSlot < points.viewCount ? viewSlot : 0].pointCount <= 0) return;
        const RmModelScene* pScene = *s_pRmRoot->ppMainScene;
        if (pScene == nullptr) return;
        const agl::TextureData& drawn = getTexture(*pScene);
        EndViewPoints::Inputs inputs;
        inputs.pTexture0 = &drawn;
        inputs.width = static_cast<s32>(drawn.GetWidth());
        inputs.height = static_cast<s32>(drawn.GetHeight());
        points.Draw(holder, inputs, viewSlot);
    };
    draw(*pScenePoints, [](const RmModelScene& scene) -> const agl::TextureData& { return scene.texture580; });
    draw(*pTexturePoints, [&](const RmModelScene&) -> const agl::TextureData& { return texture.texture; });
}

void ColorCopyPass::Prepare(const ColorCopyEvent& event) {
    if (event.kind != ColorCopyEvent::Kind_View) return;
    if (event.phase == ColorCopyEvent::Phase_Draw) PrepareView(event);
    if (event.phase == ColorCopyEvent::Phase_Middle) PrepareMiddle(event);
}

void ColorCopyPass::PrepareMiddle(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    event1328.Signal(holder);
    const bool isProbeView = (event.pView->flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) != 0;
    if (isProbeView && event.pPipeline->clockStep > 0.0f) static_cast<agl::env::CubeProbeCopy*>(pCubeMaps)->Draw(holder);
    pRequests->Draw(holder);
}

/// The foliage's work into a list of its own, or into the frame's; what follows it waits on the events either way
void ColorCopyPass::DispatchFoliage(agl::DrawHolder& holder, RmViewRecord& view) {
    auto& foliage = *s_pFoliageSystem;
    agl::DrawHolder compute;
    if (UsesCompute(ColorCopyListOption::Foliage)) {
        agl::BeginComputeList(compute, &holder, static_cast<u32>(listOptions & ColorCopyListOption::Compute), 0,
                              kAnySortKey);
        foliage.DispatchCulling(compute, view);
        foliageCullingEvent.Signal(compute);
        foliage.DispatchMeshPlacement(compute, view);
        foliagePlacementEvent.Signal(compute);
        foliage.DispatchShadowImpostors(compute, view);
    } else {
        foliage.DispatchCulling(holder, view);
        foliage.DispatchMeshPlacement(holder, view);
        foliage.DispatchShadowImpostors(holder, view);
        agl::BeginComputeList(compute, &holder, static_cast<u32>(listOptions & ColorCopyListOption::Compute), 0,
                              kAnySortKey);
        foliageCullingEvent.Signal(compute);
        foliagePlacementEvent.Signal(compute);
    }
    surfaceEvent.Signal(compute);
    agl::EndComputeList(compute);
}

void ColorCopyPass::PrepareView(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    const agl::lyr::Layer& cameras = *event.pPipeline->pViews[GetViewIndex(event)].pCameraHolder;
    const bool isSuspended = NN_UTIL_HAS_ANY(cameras.layer3DFlags, agl::lyr::Layer3DFlag::Suspended);
    if (!isSuspended) DispatchFoliage(holder, view);

    agl::OcclusionQueryContext& queries = GetOcclusionQueries();
    event.pPipeline->pPassConfig->GetEntry(viewSlot).depthBuffer.DrawOcclusionDepth(
        holder, queries, reinterpret_cast<const agl::OcclusionDepthView&>(view));
    if (queries.pQuerySet != nullptr && NN_UTIL_HAS_ANY(queries.status, agl::OcclusionQueryStatus::Ran)) {
        nn::gfx::CommandBuffer(holder.pCommands).Barrier(nn::gfx::BarrierBit_OrderIndirectData);
    }
    pCameraAlphaRenderer->Draw(holder, viewSlot);
    pEnd->DrawPoints(holder, viewSlot, *pEndTexture);

    const auto drawSky = [&](Sky& sky) {
        BakeSkyOnDemand(sky, holder, viewSlot);
        DrawSkyTables(sky, holder, viewSlot);
    };
    if (!isSuspended && NN_UTIL_HAS_ANY(pSky->flags, RmSkyGroundFlag::Copy)) {
        drawSky(*pSky);
        drawSky(*pFrameSky);
    }
    if (NN_UTIL_HAS_ANY(pSky->flags, RmSkyGroundFlag::Copy)) SetTexture(view, kTexture_Sky, &pSky->pFogSettings->table);

    if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) != 0) {
        constexpr u8 kStartFrames = 5;
        if ((switches & kSwitch_Started) == 0) {
            if (startFrames < kStartFrames) {
                ++startFrames;
            } else {
                switches |= kSwitch_Started;
            }
        }
        pNoises->Draw(holder);
    }
    pExposure->MakeRecord(holder, pSky->pFogSettings[viewSlot < pSky->viewCount ? viewSlot : 0].table);
}

}  // namespace gsys
