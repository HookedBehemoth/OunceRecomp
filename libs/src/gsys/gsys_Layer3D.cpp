#include "gsys/gsys_Layer3D.h"

#include "agl/agl_Layer.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ViewCameraHolder.h"

namespace gsys {

namespace {

constexpr u16 kViewCameraStep = 1u << 0;   // of RmViewRecord::flags54dc
constexpr u16 kViewSetupStep = 1u << 1;
constexpr u32 kPipelineCameraCut = 1u << 2;
constexpr u32 kEventTargetSet = 4;
constexpr u32 kListenerViewEvent = 0x48 / 8;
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

}  // namespace

void DrawLayer3D(agl::lyr::Layer& layer, agl::lyr::LayerStep& step) {
    const engine::Calls& calls = engine::GetCalls();
    const bool isOff = layer.pUnk228 != nullptr && (layer.flags884 & agl::lyr::Layer::Flag884_Unk4) != 0;
    if (isOff || step.part != 0 || layer.pPipeline == nullptr) return;
    RenderPipeline& pipeline = *layer.pPipeline;
    const s32 view = layer.view;
    if ((layer.flags8e9 & agl::lyr::Layer::Flag8e9_OnlyStep2) != 0 && step.step != Layer3DStep::DecalsStaticShadow) return;
    switch (step.step) {
    case Layer3DStep::Setup: DrawLayer3DSetup(pipeline, step, view); break;
    case Layer3DStep::Camera: WriteLayer3DCamera(pipeline, view); break;
    case Layer3DStep::DecalsStaticShadow: calls.layer_decals_static_shadow(&pipeline, &step, view); break;
    case Layer3DStep::OpaqueXlu: calls.pass_opaque_xlu(&pipeline, &step, view); break;
    case Layer3DStep::SceneLayers: calls.layer_scene_layers(&pipeline, &step, view); break;
    case Layer3DStep::PostEffects: calls.layer_post_effects(&pipeline, &step, view); break;
    case Layer3DStep::Last: calls.layer_step_kind9(&pipeline, &step, view); break;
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
