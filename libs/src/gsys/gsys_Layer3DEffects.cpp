#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_GameLayer.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_Layer.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_GameLayer3D.h"
#include "gsys/gsys_MotionBlur.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_RadialBlur.h"
#include "gsys/gsys_DepthPasses.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ReducedTarget.h"
#include "gsys/gsys_Reflection.h"
#include "gsys/gsys_FrameOutput.h"
#include "gsys/gsys_Layer3D.h"
#include "gsys/gsys_LensFlare.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_PipelineListener.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_Smaa.h"
#include "gsys/gsys_SceneColor.h"
#include "gsys/gsys_SceneVfx.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_VolumeMask.h"
#include "gsys/gsys_WorldEnv.h"
#include "gsys/gsys_XluZPrePass.h"
#include "gsys/gsys_GBufferDraw.h"

// The 3D layer's steps 5, 7 and 9: the water and indirect passes, the post effects, the picture's end

namespace gsys {

namespace {

// The passes whose jobs the steps call, and the passes the system textures are written for
constexpr s32 kPass_ReducedA = 0x18;
constexpr s32 kPass_ReducedB = 0x19;
constexpr s32 kPass_XluLate = 0x1a;
constexpr s32 kPass_IndirectA = 0x1b;
constexpr s32 kPass_IndirectB = 0x1c;
constexpr s32 kPass_IndirectC = 0x1d;
constexpr s32 kPass_AfterToneMapping = 0x20;
constexpr s32 kTextures_Reduced = 0x13;
constexpr s32 kTextures_XluLateA = 0x14;
constexpr s32 kTextures_XluLateB = 0x18;
constexpr s32 kTextures_Indirect = 0x15;
constexpr s32 kTextures_AfterToneMapping = 0x1a;
constexpr s32 kTextures_XluZPrePass = 0x1b;
constexpr s32 kSlot_HalfColor = 18;

constexpr ViewTarget kTargets_AfterEffects =   // (the rest at the view's end)
    ViewTarget::All & ~(ViewTarget::LinearFull | ViewTarget::LinearHalf | ViewTarget::RawHalf | ViewTarget::Motion);
constexpr s32 kPass_Reduced = 0x1e;
constexpr s32 kPass_Quarter = 0x1f;
constexpr s32 kTextures_ReducedPass = 0x16;
constexpr s32 kTextures_QuarterPass = 0x17;
constexpr u8 kVfxDrawsView = 3;
constexpr u32 kXluMask = 1u << 31 | 1u << 17;              // of a queue's presentMask
constexpr u32 kXluNoExtraDepth = 0x40000;
constexpr u32 kXluKey = 0x80000000;
constexpr s32 kXluQueue = 3;

/// The values the debug object's draw is given (filled by the game)
struct DebugDrawValues {
    agl::RenderBuffer* pBuffer = nullptr;
    const agl::Viewport* pViewport = nullptr;
    const agl::TextureData* pColor = nullptr;   // the buffer's textures
    const agl::TextureData* pDepth = nullptr;
    u64 unk20 = 0;
};

/// One run of a step
class EffectStep {
public:
    EffectStep(RenderPipeline& pipeline_, agl::DrawHolder& holder_, RmViewRecord& view_, s32 viewIndex_, PipelineListener::Call listenerCall_)
        : pipeline(pipeline_), config(*pipeline_.pPassConfig), holder(holder_), view(view_), viewIndex(viewIndex_),
          listenerCall(listenerCall_) {}

    void DrawSceneLayers();
    void DrawEffects();
    void DrawLast();

private:
    void MakeHalfColor(bool isFlagSet);
    void DrawReducedLayers();
    void DrawReducedPasses();
    void DrawQuarterPass();
    void DrawXluLate();
    void DrawIndirect();
    void DrawShadowMaskTemp();
    void FreeLightTexture();
    void DrawDepthOfField();
    void DrawRadialBlurs();
    void DrawMotionBlur();
    void DrawVfxMethod(u32 method);
    bool HasVfxEmitters(const VfxManager& vfx, u32 methodMask) const;
    void* GetBloomDepth();
    bool DrawXluZPrePass();
    void DrawDebug();
    void DrawDebugObject();
    void EndShadows(RmViewRecord& shown);
    bool HasToneTarget();
    bool IsToneMapped();
    void DrawAntiAliasing(bool isToneMapped, u8& result);
    void DrawSmaa(void* pBuffer, const agl::Viewport* pViewport);
    void DrawAfterToneMapping(bool isToneMapped);

    void TellListener(u32 phase, u32 index) {
        PipelineListener* pListener = GetPipelineListener(pipeline);
        if (pListener != nullptr) pListener->Send(listenerCall, holder, static_cast<s32>(phase), pipeline, GetView(index));
    }
    void TellListener(u32 phase) { TellListener(phase, static_cast<u32>(viewIndex)); }
    void EndTarget(void* pTarget) {
        if (pTarget == nullptr) return;
        agl::record::PopTarget(holder);
    }
    void EndViewTarget() { EndTarget(GetViewTarget()); }
    void SetViewport() {
        const bool clearsToZero = NN_UTIL_HAS_ANY(view.pCameras->flags, agl::ViewCameraFlag::ProjectionSign);
        agl::record::BeginView(view.pViewport, holder, view.pViewport528, clearsToZero);
    }
    void WriteTextures(s32 pass) { view.WriteTextureTable(static_cast<u32>(pass)); }
    void CallJobs(s32 pass) { CallPassJobs(view, holder, static_cast<u32>(pass)); }
    bool IsPassOn(s32 pass) const { return NN_UTIL_HAS_ANY(view.passes[pass].flags, RenderPassEntryFlag::On); }
    RmViewRecord& GetView(u32 index) {
        return pipeline.pViews[index < static_cast<u32>(pipeline.viewCount) ? index : 0u];
    }
    RenderPassConfigEntry& GetEntry() { return config.GetEntry(view.viewSlot); }
    RenderPassConfigEntry& GetIndexedEntry() { return config.GetEntry(static_cast<u32>(viewIndex)); }
    ModelView& GetQueueSet(const RmViewRecord& of) {
        const auto set = static_cast<u32>(static_cast<s32>(of.queueSet));
        return pipeline.pQueueSets[set < pipeline.queueSetCount ? set : 0u];
    }
    static bool HasXlu(const RenderQueue& queue) { return queue.recordCount >= 1 && (queue.presentMask & kXluMask) != 0; }
    static bool HasXlu(const ModelView& set) { return HasXlu(*set.materialGroups.pFirst) || HasXlu(*set.materialGroups.pSecond); }
    /// The object pDeferredOptions and pPassConfig are in (its +0x8 and +0x18)
    RenderPipelineDeferred* GetDeferred() { return GetDeferredHolder(pipeline); }
    void* GetViewTarget() { return view.pViewport; }

    RenderPipeline& pipeline;
    RenderPassConfig& config;
    agl::DrawHolder& holder;
    RmViewRecord& view;
    s32 viewIndex;
    PipelineListener::Call listenerCall;
};

void EffectStep::MakeHalfColor(bool isFlagSet) {
    DrawHalfColor(*pipeline.pPassConfig, holder, view.viewSlot, isFlagSet ? 0u : 1u);
    view.SetTexture(kSlot_HalfColor, &pipeline.pPassConfig->GetEntry(view.viewSlot).halfColor);
}

/// The layers drawn into the reduced target, or without one into the view's (pass_scene_layers_b)
/// The passes into the reduced and the quarter target (post_pass_at)
void EffectStep::DrawReducedPasses() {
    if (!BeginReducedTarget(config, holder, view.viewSlot, true)) return;
    const bool isQuarterLast = NN_UTIL_HAS_ANY(pipeline.flags2ee1, PipelineOutputFlag::QuarterLast);
    if (!isQuarterLast) DrawQuarterPass();
    if (IsPassOn(kPass_Reduced)) {
        WriteTextures(kTextures_ReducedPass);
        CallJobs(kPass_Reduced);
    }
    if (isQuarterLast) DrawQuarterPass();
    EndReducedTarget(config, holder, view.viewSlot);
}

/// (the quarter target is drawn over the reduced one, which is drawn to again after it)
void EffectStep::DrawQuarterPass() {
    if (!IsPassOn(kPass_Quarter)) return;
    RenderPassConfigEntry& entry = GetEntry();
    agl::RenderBuffer& buffer = entry.reducedBuffer;
    agl::record::PopTarget(holder);
    if (BeginQuarterTarget(config, holder, view.viewSlot)) {
        WriteTextures(kTextures_QuarterPass);
        CallJobs(kPass_Quarter);
        EndQuarterTarget(config, holder, view.viewSlot);
    }
    agl::record::BeginTargets(buffer, holder, 0);
    agl::record::SetViewport(entry.reducedViewport, holder, buffer);
}

void EffectStep::DrawReducedLayers() {
    const DeferredOptions& options = *pipeline.pDeferredOptions;
    RenderPassConfigEntry& entry = GetEntry();
    if (options.waterResolutionHalf != 1) {
        SetViewport();
        WriteTextures(kTextures_Reduced);
        CallJobs(kPass_ReducedA);
        CallJobs(kPass_ReducedB);
        EndViewTarget();
        if ((options.waterUpdateNldFull & 1) != 0)
            DrawLinearDepthSteps(*GetDeferred(), holder, LinearDepthPoint::All, view);
        return;
    }
    BeginReducedTarget(config, holder, view.viewSlot, false);
    WriteTextures(kTextures_Reduced);
    CallJobs(kPass_ReducedA);
    CallJobs(kPass_ReducedB);
    EndReducedTarget(config, holder, view.viewSlot);
    if (entry.depthBuffer.pReducedLinearDepth != nullptr) {
        DrawReducedDepth(config, holder, view.viewSlot, DepthSizeFlag::LinearHalf, false, false, false);
    }
    const u32 depthA = options.waterDrawBackReducedLinearDepth;
    const u32 depthB = options.waterDrawBackReducedRawDepth;
    if ((depthA & 1) != 0 || depthB != 0) agl::DepthBufferDraw::Get(entry.depthBuffer).DrawFullFromHalf(holder, (depthA & 1) != 0, ((depthB | ~depthA) & 1) != 0);
}

void EffectStep::DrawXluLate() {
    if (!IsPassOn(kPass_XluLate)) return;
    SetViewport();
    WriteTextures(kTextures_XluLateA);
    WriteTextures(kTextures_XluLateB);
    CallJobs(kPass_XluLate);
    EndViewTarget();
}

void EffectStep::DrawIndirect() {
    if (!IsPassOn(kPass_IndirectA) && !IsPassOn(kPass_IndirectB) && !IsPassOn(kPass_IndirectC)) return;
    SetViewport();
    WriteTextures(kTextures_Indirect);
    CallJobs(kPass_IndirectA);
    CallJobs(kPass_IndirectB);
    CallJobs(kPass_IndirectC);
    EndViewTarget();
}

void EffectStep::DrawShadowMaskTemp() {
    SunShadowModule& shadow = pipeline.shadowModule;
    if (shadow.pShadowMask == nullptr || shadow.pParam->shadowMask != 1) return;
    const ShadowMaskFlag flags = shadow.pShadowMask->enabled;
    if (!NN_UTIL_HAS_ANY(flags, ShadowMaskFlag::On)) return;
    agl::DepthBufferEx& depth = GetEntry().depthBuffer;
    const bool isReduced = NN_UTIL_HAS_ANY(flags, ShadowMaskFlag::Reduced);
    const bool hasReducedTextureB = isReduced && !NN_UTIL_HAS_ANY(flags, ShadowMaskFlag::WholeTextureB);
    auto& target = *static_cast<agl::RenderBuffer*>(GetViewTarget());
    shadow.pShadowMask->Draw(holder, view.viewSlot, target, isReduced ? depth.reducedDepthTarget : depth.depthTarget,
                             hasReducedTextureB ? depth.reducedLinearDepth[0] : depth.linearDepth[0]);
}

void EffectStep::FreeLightTexture() {
    SunShadowModule& shadow = pipeline.shadowModule;
    if (pipeline.pOptions->releaseShadowPrePassAtXlu != 1 || shadow.pParam->shadowPrePass != 1) return;
    if (shadow.pLightReceiver == nullptr || shadow.pLightReceiver->flags != 1) return;
    LightDirectionReceiver& receiver = *shadow.pLightReceiver;
    LightDirectionRecord& record = receiver.pRecords[view.viewSlot < receiver.recordCount ? view.viewSlot : 0u];
    if (record.pTexture != nullptr) {
        agl::record::FreeTexture(record.pTexture);
        record.isFreed = 1;
    }
    record.isDrawn = 0;
}

void EffectStep::DrawSceneLayers() {
    if (NN_UTIL_HAS_ANY(GetIndexedEntry().flags6, PassEntryEffectFlag::HalfColor)) {
        MakeHalfColor(NN_UTIL_HAS_ANY(pipeline.flags2ee2, PipelineHalfColorFlag::HalfColor));
    }
    TellListener(0);
    if (NN_UTIL_HAS_ANY(GetIndexedEntry().flags6, PassEntryEffectFlag::HalfColor)) {
        DrawReducedLayers();
    }
    TellListener(1);
    DrawXluLate();
    TellListener(2);
    if (NN_UTIL_HAS_ANY(GetIndexedEntry().flags4, DepthSizeAskFlag::LateHalfColor)) {
        MakeHalfColor(NN_UTIL_HAS_ANY(pipeline.flags2ee2, PipelineHalfColorFlag::LateHalfColor));
    }
    DrawIndirect();
    if (pipeline.pDeferredOptions->reducedBufferDrawTimingType == 0) DrawReducedPasses();
    DrawShadowMaskTemp();
    FreeLightTexture();
}

void EffectStep::DrawDepthOfField() {
    const RenderOptions& options = *pipeline.pOptions;
    RenderPassConfigEntry& entry = GetIndexedEntry();
    const bool isOff = options.zPrePassSelectable == 1 && (options.zPrePassSelectableDrawBeforeMat & 1) != 0;
    const bool hasTexture = NN_UTIL_HAS_ANY(entry.flags8, DepthSizeFlag::LinearFull) && !isOff &&
        options.dofUseRawDepth == 0;
    const RenderViewHelper& helper = pipeline.viewHelper;
    if (helper.pOptions->dof != 1 || helper.pDof == nullptr) return;
    /// What the depth of field takes of the view
    struct Camera {
        u8 reserved000[0x228] = {};
        f32 nearZ = 0.0f;   // +0x228
        f32 farZ = 0.0f;    // +0x22c
        u8 reserved230[0x98] = {};
        u8 flags = 0;       // +0x2c8
    };
    static_assert(NN_OFFSETOF(Camera, flags) == 0x2c8);
    const auto& camera = *reinterpret_cast<const Camera*>(view.pCameras);
    agl::RenderTarget* pDepth = view.pViewport->GetRenderTargetDepth();
    if (!hasTexture && pDepth == nullptr) return;
    const agl::TextureData& depth =
        hasTexture ? static_cast<const agl::TextureData&>(entry.depthBuffer.linearDepth[0]) : agl::record::GetShown(*pDepth);
    reinterpret_cast<DofStage&>(*helper.pDof)
        .Draw(holder, view.viewSlot, *view.pViewport, depth, hasTexture, (camera.flags & 1) != 0, (camera.flags & 2) != 0, camera.nearZ,
              camera.farZ);
}

void EffectStep::DrawRadialBlurs() {
    const ViewItemRenderer& items = pipeline.itemRenderer;
    RadialBlur* pBlur = items.pRadialBlur;
    if (pBlur == nullptr || items.pOptions->radialBlur != 1) return;
    const u32 slot = view.viewSlot;
    RenderPassConfigEntry& entry = GetIndexedEntry();
    agl::RenderBuffer& target = *static_cast<agl::RenderBuffer*>(GetViewTarget());
    if (pBlur->count >= 1) {
        pBlur->Begin(holder, slot, entry.halfColor);
        pBlur->DrawObjects(holder, slot, target, entry.halfColor);
        pBlur->End(slot);
    }
    if ((pBlur->viewMask >> (slot & 31u) & 1) == 0) return;
    pBlur->Begin(holder, slot, entry.halfColor);
    pBlur->DrawMiddle(holder, slot, target, entry.blurTextureA);
    pBlur->End(slot);
}

void EffectStep::DrawMotionBlur() {
    const RenderViewHelper& helper = pipeline.viewHelper;
    if (helper.pOptions->motionBlur != 1 || helper.pMotionBlur == nullptr) return;
    RenderPassConfigEntry& entry = GetEntry();
    const MotionBlur::Textures textures = {&entry.blurTextureB, &entry.blurTextureA};
    helper.pMotionBlur->Draw(holder, textures);
}

bool EffectStep::HasVfxEmitters(const VfxManager& vfx, u32 methodMask) const {
    const RmViewShadowHolder& groups = *view.pShadowHolder;
    const nn::vfx::System& system = *vfx.pSystem;
    for (s32 i = 0, count = groups.vfxGroupCount; i < count; ++i) {
        if (system.HasGroupEmitters(groups.vfxGroups[i], methodMask)) return true;
    }
    const s32 lastGroup = system.GetLastGroup();
    return system.HasGroupEmitters(lastGroup, methodMask);
}

void EffectStep::DrawVfxMethod(u32 method) {
    if ((view.vfxFlags & kVfxDrawsView) != kVfxDrawsView) return;
    const VfxManager* pVfx = s_pVfxManager;
    const u32 mask = 1u << method;
    if (pVfx == nullptr || (pVfx->methodEnable & mask) == 0 || !HasVfxEmitters(*pVfx, mask)) return;
    SetViewport();
    DrawVfxSceneMethod(view, holder, config, method);
    EndViewTarget();
}

void* EffectStep::GetBloomDepth() {
    RenderPassConfigEntry& entry = pipeline.pPassConfig->GetEntry(static_cast<u32>(viewIndex));
    agl::DepthBufferEx& depth = entry.depthBuffer;
    if (!NN_UTIL_HAS_ANY(pipeline.depthFlags, PipelineDepthFlag::BloomDepth)) return &depth.rawDepth;
    if (NN_UTIL_HAS_ANY(entry.flags8, DepthSizeFlag::LinearHalf)) return &depth.reducedLinearDepth[0];
    if (NN_UTIL_HAS_ANY(entry.flags8, DepthSizeFlag::LinearFull)) return &depth.linearDepth[0];
    if (NN_UTIL_HAS_ANY(entry.flags8, DepthSizeFlag::RawHalf)) return &depth.reducedRawDepth;
    return &depth.rawDepth;
}

/// Whether the translucent models' depth was drawn
bool EffectStep::DrawXluZPrePass() {
    if (pipeline.pOptions->xluZPrePass != 1 || !HasXlu(GetQueueSet(GetView(view.viewSlot)))) return false;
    ModelView& set = GetQueueSet(view);
    const RenderQueue& queue = set.queues[kXluQueue];
    if (queue.recordCount >= 1 && (queue.presentMask & kXluNoExtraDepth) != 0) {
        MakeHalfColor(NN_UTIL_HAS_ANY(pipeline.flags2ee2, PipelineHalfColorFlag::XluHalfColor));
    }
    SetViewport();
    WriteTextures(kTextures_XluZPrePass);
    gsys::DrawXluZPrePass(reinterpret_cast<const XluZPrePassGroups&>(set.materialGroups), holder, view, kXluKey, false, view.pInlineArg,
                    XluZPrePassCamera::First);
    EndViewTarget();
    return true;
}

void EffectStep::DrawDebug() {
    if (pipeline.pObject32f0 == nullptr) return;
    SetViewport();
    pipeline.pObject32f0->DrawTranslucent(holder, view);
    EndViewTarget();
}

/// The view's shadows, probes and reflection are not read after this
void EffectStep::EndShadows(RmViewRecord& shown) {
    if ((shown.flags54dc & RmViewRecord::Flag54dc_Unk3) == 0) return;
    pipeline.shadowModule.EndView(&holder.GetJobHolder(), shown, true);
    if (pipeline.pLightPrePass != nullptr && pipeline.pProbeOptions->lightPrePass == 1) {
        pipeline.pLightPrePass->EndView(shown.viewSlot);
    }
    if (pipeline.pReflection != nullptr && pipeline.pProbeOptions->reflection == 1 &&
        (shown.flags54d8 & RmViewRecord::Flag54d8_Reflection) != 0) {
        pipeline.pReflection->EndView(shown.viewSlot);
    }
    ViewItemRenderer& items = pipeline.itemRenderer;
    if (items.pVolumeMask != nullptr && items.pOptions->volumeMask == 1 && items.pVolumeMask->isOn == 1) {
        items.pVolumeMask->EndView(static_cast<u32>(viewIndex));
    }
    shown.flags54dc &= static_cast<u16>(~RmViewRecord::Flag54dc_Unk3);
}

void EffectStep::DrawEffects() {
    const bool hasEffects = NN_UTIL_HAS_ANY(pipeline.flags3b14, PipelineFlag3b14::PostEffects);
    TellListener(0);
    if (hasEffects) {
        DrawDepthOfField();
        TellListener(2);
        DrawRadialBlurs();
        DrawMotionBlur();
    }
    if (pipeline.pDeferredOptions->reducedBufferDrawTimingType == 1) DrawReducedPasses();
    constexpr u32 kVfxMethodA = 7;
    constexpr u32 kVfxMethodB = 9;
    DrawVfxMethod(kVfxMethodA);
    void* pBloomDepth = GetBloomDepth();
    TellListener(1, view.viewSlot);
    if (DrawXluZPrePass() && pipeline.pOptions->bloomCorrectDepth == 1) pBloomDepth = nullptr;
    DrawVfxMethod(kVfxMethodB);
    DrawDebug();
    EndShadows(GetView(static_cast<u32>(viewIndex)));
    FreeTargetsAtEffects(*GetDeferred(), view);
    const RenderViewHelper& helper = pipeline.viewHelper;
    if (helper.pAutoExposure != nullptr && helper.pOptions->autoExposure == 1) {
        DrawViewObject78(helper.pAutoExposure, holder, view.viewSlot, GetViewTarget(), nullptr);
    }
    if (hasEffects) {
        auto& bloomView = reinterpret_cast<BloomView&>(view);
        reinterpret_cast<BloomStage&>(pipeline.viewHelper).Draw(holder, bloomView, static_cast<const PostTexture*>(pBloomDepth));
        DrawLensFlares(holder, pipeline.itemRenderer, bloomView.index, *bloomView.pBuffer, *bloomView.pViewport);
    }
    TellListener(3);
    const bool hasXlu = pipeline.pOptions->xluZPrePass == 1 && HasXlu(GetQueueSet(GetView(static_cast<u32>(viewIndex))));
    agl::DepthBufferDraw::Get(GetIndexedEntry().depthBuffer).DispatchEnd(holder, hasXlu);
    config.FreeTargets(static_cast<u32>(viewIndex), kTargets_AfterEffects);
}

/// The debug object's two draws
void EffectStep::DrawDebugObject() {
    ViewWorkEnd* pWork = pipeline.pObject32f0;
    if (pWork == nullptr || pWork->pUnkD8 == nullptr) return;
    DebugDrawValues values;
    MakeDebugValues(&values, &view, nullptr);
    gsys::DrawDebugObject(pWork->pUnkD8, holder, view.viewSlot, &values);
    if (pWork->pUnkD8 == nullptr) return;
    MakeDebugValues(&values, &view, nullptr);
    pWork->pUnkD8->DrawColor(holder, *values.pBuffer, *values.pViewport, *values.pColor);
}

/// (pass_tone_target_gate)
bool EffectStep::HasToneTarget() {
    constexpr u32 kMethod = 0x13;
    constexpr s32 kPassAfterToneMapping = 0x20;
    if (NN_UTIL_HAS_ANY(pipeline.flags2ef9, PipelineFlag2ef9::ToneTarget)) return true;
    if (NN_UTIL_HAS_ANY(pipeline.flags2ee1, PipelineOutputFlag::ToneTarget)) return true;
    const bool isAsked = HasVfxMethod(view, kMethod) ||
                         NN_UTIL_HAS_ANY(view.passes[kPassAfterToneMapping].flags, RenderPassEntryFlag::On);
    return isAsked && NN_UTIL_HAS_ANY(pipeline.pPassConfig->flags, RenderPassConfigFlag::ToneTarget);
}

bool EffectStep::IsToneMapped() {
    const DeferredOptions& options = *pipeline.pDeferredOptions;
    const ToneMappingGate& gate = *pipeline.pToneGate;
    bool isOn = options.filterAa == 1 && pipeline.frameFilter.isOn == 1 && pipeline.frameFilter.amount > 0.0f;
    if (!isOn) isOn = options.ndsr == 1 && gate.enable == 1 && (gate.viewMask & 1u << (view.viewSlot & 31u)) != 0;
    if (!isOn) isOn = NN_UTIL_HAS_ANY(pipeline.flags2ee1, PipelineOutputFlag::ToneMapped);
    if (!isOn) isOn = HasToneTarget();
    return isOn && NN_UTIL_HAS_ANY(pipeline.pPassConfig->GetEntry(view.viewSlot).flags, RenderPassConfigEntryFlag::ToneMappedTarget);
}

void EffectStep::DrawSmaa(void* pBuffer, const agl::Viewport* pViewport) {
    RenderViewHelper& helper = pipeline.viewHelper;
    RenderPassConfigEntry& entry = GetEntry();
    auto& settings = *static_cast<SmaaSettings*>(helper.pHdr);
    auto& output = *reinterpret_cast<SmaaOutput*>(helper.hdrOutput);
    const bool isReady = !engine::HasVirtuals(&output, engine::pEmptySmaaOutput);
    if (!isReady || (helper.noHdrOutput & 1) != 0) {
        constexpr agl::record::BarrierStages kStages = {2};
        agl::record::Barrier(entry.blurTextureA, holder, kStages);
        settings.Draw(holder, view.viewSlot, *static_cast<agl::RenderBuffer*>(pBuffer), *pViewport, entry.blurTextureA);
        return;
    }
    const SmaaSettings::View& record = settings.GetView(view.viewSlot);
    SmaaInput input;
    input.pView = &view;
    input.pColor = &entry.blurTextureA;
    input.pLinearDepth = &entry.depthBuffer.rawDepth;
    const bool hasReducedDepth = NN_UTIL_HAS_ANY(entry.flags8, DepthSizeFlag::RawHalf);
    input.pReducedDepth = hasReducedDepth ? &entry.depthBuffer.reducedRawDepth : nullptr;
    input.pTextureB = &entry.depthBuffer.linearDepth[0];
    input.pBuffer = pBuffer;
    input.pViewport = pViewport;
    if (NN_UTIL_HAS_ANY(settings.flags, SmaaSettingsFlag::History)) input.pHistory = record.pHistory;
    if (NN_UTIL_HAS_ANY(settings.flags, SmaaSettingsFlag::SecondHistory)) input.pSecondHistory = record.pSecondHistory;
    input.pUnk120 = record.pUnk120;
    input.isUnk2 = NN_UTIL_HAS_ANY(settings.flags, SmaaSettingsFlag::Unk2) ? 1 : 0;
    output.Draw(holder, input);
}

/// The anti-aliasing (pass_aa). result: whether the game's output object draws the picture
void EffectStep::DrawAntiAliasing(bool isToneMapped, u8& result) {
    RenderViewHelper& helper = pipeline.viewHelper;
    bool hasOutput = false;
    result = helper.pColorCorrection != nullptr ? helper.pOptions->colorCorrection : 0;
    if (result == 1) {
        hasOutput = true;
        if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) != 0) {
            helper.pColorCorrection->DrawTable(holder);
            result &= helper.pColorCorrection->isOn;
            hasOutput = result != 0;
        }
    }
    if (helper.pOptions->hdr == 1 && helper.pHdr != nullptr && !NN_UTIL_HAS_ANY(helper.flags58, RenderViewHelperFlag::NoHdr)) {
        if (isToneMapped) {
            BeginAntiAliasingColor(config, holder, view.viewSlot);
            DrawSmaa(GetViewTarget(), view.pViewport528);
            EndAntiAliasingColor(config, view.viewSlot);
        } else {
            RenderPassConfigEntry& entry = GetEntry();
            DrawSmaa(&entry.preToneBuffer, &entry.preToneViewport);
        }
        hasOutput = false;
        result = 0;
    }
    if (helper.pBloom != nullptr && !NN_UTIL_HAS_ANY(helper.flags58, RenderViewHelperFlag::KeepsBloom)) {
        EndPost60View(*helper.pBloom, view.viewSlot, view.viewSlot);
        hasOutput = result == 1;
    }
    if (hasOutput) agl::DrawOutputObject(helper.pColorCorrection, holder, view.viewSlot, GetViewTarget());
}

void EffectStep::DrawAfterToneMapping(bool isToneMapped) {
    if (!IsPassOn(kPass_AfterToneMapping)) return;
    RenderPassConfigEntry& entry = GetEntry();
    void* pTarget = isToneMapped ? GetViewTarget() : static_cast<void*>(&entry.preToneBuffer);
    const agl::Viewport* pViewport = isToneMapped ? view.pViewport528 : &entry.preToneViewport;
    agl::record::BeginTargets(*static_cast<agl::RenderBuffer*>(pTarget), holder, 0);
    agl::record::SetViewport(*pViewport, holder, *static_cast<const agl::RenderBuffer*>(pTarget));
    WriteTextures(kTextures_AfterToneMapping);
    CallJobs(kPass_AfterToneMapping);
    EndTarget(pTarget);
}

void EffectStep::DrawLast() {
    TellListener(0);
    EndShadows(GetView(static_cast<u32>(viewIndex)));
    DrawDebugObject();
    u8 result = 0;
    const bool isToneMapped = IsToneMapped();
    DrawAntiAliasing(isToneMapped, result);
    DrawAfterToneMapping(isToneMapped);
    TellListener(1);
    const RenderViewHelper& helper = pipeline.viewHelper;
    FrameOutputState state;
    state.isHdrDrawn = helper.pOptions->hdr == 1 && helper.pHdr != nullptr && !NN_UTIL_HAS_ANY(helper.flags58, RenderViewHelperFlag::NoHdr);
    state.hasToneTarget = state.isHdrDrawn && HasToneTarget();
    state.needsBarrier = (result & 1) != 0;
    DrawFrameOutput(pipeline, holder, view, state);
    agl::DepthBufferDraw::Get(GetIndexedEntry().depthBuffer).FinishEnd(holder);
    config.FreeTargets(static_cast<u32>(viewIndex), ViewTarget::All);
    TellListener(2);
    if (pipeline.pObject32f8 != nullptr && view.pInlineArg != nullptr) ReportRenderJob(pipeline.pObject32f8, view.pInlineArg);
}

/// The view, null: the step has nothing to do
RmViewRecord* GetActiveView(RenderPipeline& pipeline, s32 viewIndex, s32 step) {
    const u32 index = static_cast<u32>(viewIndex);
    RmViewRecord& view = pipeline.pViews[index < static_cast<u32>(pipeline.viewCount) ? index : 0u];
    if ((view.flags54dc & RmViewRecord::Flag54dc_Phases) == 0) return nullptr;
    engine::CountStep(step);
    return &view;
}

}  // namespace

void DrawLayer3DSceneLayers(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 viewIndex) {
    RmViewRecord* pView = GetActiveView(pipeline, viewIndex, Layer3DStep::SceneLayers);
    if (pView != nullptr) EffectStep(pipeline, *step.pHolder, *pView, viewIndex, PipelineListener::Call_SceneLayers).DrawSceneLayers();
}

void DrawLayer3DEffects(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 viewIndex) {
    RmViewRecord* pView = GetActiveView(pipeline, viewIndex, Layer3DStep::PostEffects);
    if (pView != nullptr) EffectStep(pipeline, *step.pHolder, *pView, viewIndex, PipelineListener::Call_Effects).DrawEffects();
}

void DrawLayer3DLast(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 viewIndex) {
    RmViewRecord* pView = GetActiveView(pipeline, viewIndex, Layer3DStep::Last);
    if (pView != nullptr) EffectStep(pipeline, *step.pHolder, *pView, viewIndex, PipelineListener::Call_Last).DrawLast();
}

void LightPrePass::EndView(u32 viewSlot) {
    View& view = pViews[viewSlot < viewCount ? viewSlot : 0];
    if (view.pTexture != nullptr) {
        agl::record::FreeTexture(view.pTexture);
        if (NN_UTIL_HAS_ANY(flags, LightPrePassFlag::On)) flags |= LightPrePassFlag::Freed;
    }
    const LightPrePassViewState state = view.state;
    view.state = NN_UTIL_HAS_ANY(state, LightPrePassViewState::Reset) ? state & ~LightPrePassViewState::LowBits
                                                                      : state | LightPrePassViewState::Ended;
}

void ReflectionTarget::EndView(u32 viewSlot) {
    agl::record::FreeTexture(pRecords[viewSlot < recordCount ? viewSlot : 0].pTexture);
}

void EndPost60View(EnvPost1a48& post, u32 viewSlot, u32) {
    EnvPost1a48::View& view = post.pViews[viewSlot < post.viewCount ? viewSlot : 0];
    for (void*& pTexture : view.pTexturesA) agl::record::FreeTexture(pTexture);
    for (void*& pTexture : view.pTexturesB) agl::record::FreeTexture(pTexture);
}

}  // namespace gsys
