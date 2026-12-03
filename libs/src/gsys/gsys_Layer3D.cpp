#include "gsys/gsys_EnvCubeCapture.h"
#include "gsys/gsys_Layer3D.h"

#include "agl/agl_Layer.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_DecalAo.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ViewCameraHolder.h"
#include "gsys/gsys_ViewClusters.h"

namespace gsys {

namespace {

constexpr u16 kViewCameraStep = 1u << 0;   // of RmViewRecord::flags54dc
constexpr u16 kViewSetupStep = 1u << 1;
constexpr u16 kProbeView = 1u << 2;
constexpr u8 kPipelineEarlyCompute = 1u << 4;   // of RenderPipeline::flags3b20
constexpr u32 kPhaseBegin = 0;
constexpr u32 kPhaseEnd = 1;
constexpr u32 kPipelineCameraCut = 1u << 2;
constexpr u32 kEventTargetSet = 4;
constexpr u32 kListenerViewEvent = 0x48 / 8;
constexpr u32 kListenerStep = 0x50 / 8;
constexpr u32 kListenerCameraWritten = 0x88 / 8;
constexpr u32 kWorkItemCamera = 0x48 / 8;

RmViewRecord& GetView(RenderPipeline& pipeline, s32 view) {
    const u32 index = static_cast<u32>(view);
    return pipeline.pViews[index < static_cast<u32>(pipeline.viewCount) ? index : 0u];
}

ViewTurn& GetTurn(RenderPipeline& pipeline, u32 slot) {
    return pipeline.pViewTurns[slot < static_cast<u32>(pipeline.viewTurnCount) ? slot : 0u];
}

/// The object pPassConfig is in (its +0x18)
void* GetPassConfigHolder(RenderPipeline& pipeline) {
    constexpr usize kPassConfig = 0x18;
    return reinterpret_cast<u8*>(&pipeline.pPassConfig) - kPassConfig;
}

/// A skipped view shows what its last turn left, any other gives that back
void UseLastTurn(RenderPipeline& pipeline, agl::lyr::LayerStep& step, RmViewRecord& view) {
    const engine::Calls& calls = engine::GetCalls();
    ViewTurn& turn = GetTurn(pipeline, view.viewSlot);
    if (turn.state == ViewTurn::State_Skipped) {
        auto& layer = *reinterpret_cast<agl::lyr::Layer*>(const_cast<ViewCameraHolder*>(view.pCameraHolder));
        void* pTarget = layer.hasOwnTarget != 0 ? layer.ownTarget : step.GetTarget();
        calls.view_turn_copy(pipeline.turns, step.pHolder, view.viewSlot, pTarget,
                             const_cast<agl::Viewport*>(view.pViewport528));
        return;
    }
    if (turn.pPrevious != nullptr) {
        calls.dta_free(*static_cast<void**>(engine::GetAddresses().pDynamicTextures), const_cast<void*>(turn.pPrevious));
    }
    turn.pPrevious = nullptr;
}

/// The listener told that a part of a layer's drawing begins or ends
void TellListener(RenderPipeline& pipeline, agl::DrawHolder* pHolder, u32 phase, s32 viewIndex) {
    if (pipeline.pListener == nullptr) return;
    engine::GetCalls().listener_step(engine::GetVirtual(pipeline.pListener, kListenerStep), pipeline.pListener, pHolder,
                                     phase, &pipeline, &GetView(pipeline, viewIndex));
}

/// The sun shadow's static depth shadow of the view (f_8006fbc0 in the game)
void DrawStaticShadow(SunShadowModule& shadow, agl::DrawHolder* pHolder, RmViewRecord& view) {
    const engine::Calls& calls = engine::GetCalls();
    if ((view.flags54dc & kProbeView) == 0 || (shadow.flags & 1) == 0) return;
    if (shadow.pParam->enableStaticDepthShadow != 1 || (shadow.staticShadowFlags & 3) == 0) return;
    for (s32 i = 0; i < 3; ++i) {
        if (shadow.staticShadowBoxMin[i] > shadow.staticShadowBoxMax[i]) return;
    }
    constexpr s32 kStaticShadowPass = 0;
    if ((view.passes[kStaticShadowPass].flags & RenderPassEntry::Flag_On) == 0) return;
    reinterpret_cast<StaticShadowDraw&>(shadow.staticShadowDraw)
        .Begin(*pHolder, static_cast<u8>(shadow.staticShadowChannel), static_cast<u32>(shadow.staticShadowSize));
    CallPassJobs(view, *pHolder, kStaticShadowPass);
    calls.pass_static_shadow_end(shadow.staticShadowDraw, pHolder);
}

void DrawDecalAo(ViewItemRenderer& renderer, agl::DrawHolder* pHolder) {
    const ViewItemOptions& options = *renderer.pOptions;
    if (options.decals != 1 || renderer.pDecals == nullptr || options.decalAo != 1) return;
    renderer.pDecals->Draw(*pHolder);
}

}  // namespace

void DrawLayer3D(agl::lyr::Layer& layer, agl::lyr::LayerStep& step) {
    const bool isOff = layer.pStartTexture != nullptr && (layer.flags884 & agl::lyr::Layer::Flag884_StartTexture) != 0;
    if (isOff || step.part != 0 || layer.pPipeline == nullptr) return;
    RenderPipeline& pipeline = *layer.pPipeline;
    const s32 view = layer.view;
    if ((layer.flags8e9 & agl::lyr::Layer::Flag8e9_OnlyStep2) != 0 && step.step != Layer3DStep::DecalsStaticShadow) return;
    switch (step.step) {
    case Layer3DStep::Setup: DrawLayer3DSetup(pipeline, step, view); break;
    case Layer3DStep::Camera: WriteLayer3DCamera(pipeline, view); break;
    case Layer3DStep::DecalsStaticShadow: DrawLayer3DDecalsStaticShadow(pipeline, step, view); break;
    case Layer3DStep::OpaqueXlu: DrawLayer3DOpaqueXlu(pipeline, step, view); break;
    case Layer3DStep::SceneLayers: DrawLayer3DSceneLayers(pipeline, step, view); break;
    case Layer3DStep::PostEffects: DrawLayer3DEffects(pipeline, step, view); break;
    case Layer3DStep::Last: DrawLayer3DLast(pipeline, step, view); break;
    default: break;
    }
}

void DrawLayer3DSetup(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 viewIndex) {
    const engine::Calls& calls = engine::GetCalls();
    RmViewRecord& view = GetView(pipeline, viewIndex);
    if ((view.flags54dc & kViewSetupStep) == 0) return;
    calls.count_step(Layer3DStep::Setup);
    UseLastTurn(pipeline, step, view);
    if (GetTurn(pipeline, view.viewSlot).state != ViewTurn::State_Skipped) {
        const RenderPassConfig& config = *pipeline.pPassConfig;
        RenderPassConfigEntry& entry = config.pEntries[view.viewSlot < config.entryCount ? view.viewSlot : 0u];
        view.pViewport = entry.GetTargetViewport();
        view.pViewport528 = &entry.viewport;
    }
    if (pipeline.pObject32f0 != nullptr) calls.debug_view_write(pipeline.pObject32f0, &view, GetPassConfigHolder(pipeline));
    if (pipeline.pListener != nullptr) {
        calls.listener_view_event(engine::GetVirtual(pipeline.pListener, kListenerViewEvent), pipeline.pListener,
                                  kEventTargetSet, &pipeline, &view);
    }
}

void DrawLayer3DDecalsStaticShadow(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 viewIndex) {
    const engine::Calls& calls = engine::GetCalls();
    RmViewRecord& view = GetView(pipeline, viewIndex);
    if ((view.flags54dc & kViewCameraStep) == 0) return;
    calls.count_step(Layer3DStep::DecalsStaticShadow);
    agl::DrawHolder* pHolder = step.pHolder;
    const bool onlyThisStep = (view.pCameraHolder->flags8e9 & agl::lyr::Layer::Flag8e9_OnlyStep2) != 0;
    if (!onlyThisStep && pipeline.lateCompute == 0) {
        DispatchViewClusters(pipeline, *pHolder, viewIndex, (pipeline.flags3b20 & kPipelineEarlyCompute) != 0);
    }
    TellListener(pipeline, pHolder, kPhaseBegin, viewIndex);
    if (pipeline.pObject3108 != nullptr && pipeline.pProbeOptions->object3108Update == 1) {
        calls.probe_objects_draw(pipeline.pObject3108, pHolder, view.viewSlot, (view.flags54dc & kProbeView) != 0 ? 1u : 0u);
    }
    DrawStaticShadow(pipeline.shadowModule, pHolder, view);
    DrawDecalAo(pipeline.itemRenderer, pHolder);
    calls.cull_geometry_draw_view(const_cast<PipelineObject3b78*>(pipeline.pObject3b78), pHolder, &view);
    DrawEnvCubeCaptures(reinterpret_cast<const EnvCubeScene&>(pipeline.probeCapture), *pHolder, view);
    if (!onlyThisStep && pipeline.lateCompute == 1) {
        const bool hasProbes = (view.flags54dc & kProbeView) != 0 && pipeline.pProbes != nullptr;
        DispatchViewClusters(pipeline, *pHolder, viewIndex, hasProbes && (pipeline.pProbeOptions->probeJobs & 1) != 0);
    }
    TellListener(pipeline, pHolder, kPhaseEnd, viewIndex);
}

void WriteLayer3DCamera(RenderPipeline& pipeline, s32 viewIndex) {
    const engine::Calls& calls = engine::GetCalls();
    RmViewRecord& view = GetView(pipeline, viewIndex);
    if ((view.flags54dc & kViewCameraStep) == 0) return;
    calls.count_step(Layer3DStep::Camera);
    for (s32 i = 0; i < pipeline.workItemCount; ++i) {
        ViewWorkItem* pItem = pipeline.ppWorkItems[i];
        calls.work_item_camera(engine::GetVirtual(pItem, kWorkItemCamera), pItem, &view);
    }
    if (pipeline.pObject32f0 != nullptr) calls.debug_view_flip(pipeline.pObject32f0, &view);
    const u32 depthMode = *static_cast<const u32*>(engine::GetAddresses().pGraphicsDepthMode);
    view.WriteCameras((pipeline.flags3b14 & kPipelineCameraCut) != 0, depthMode != 0);
    if (pipeline.pListener != nullptr) {
        calls.listener_camera_written(engine::GetVirtual(pipeline.pListener, kListenerCameraWritten), pipeline.pListener,
                                      &view, &pipeline);
    }
}

}  // namespace gsys
