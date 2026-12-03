#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_Layer.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_MotionBlur.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_RadialBlur.h"
#include "gsys/gsys_DepthPasses.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ReducedTarget.h"
#include "gsys/gsys_Layer3D.h"
#include "gsys/gsys_LensFlare.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneColor.h"
#include "gsys/gsys_SceneVfx.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_XluZPrePass.h"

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

constexpr u32 kTargets_All = 0xffffffff;          // what view_targets_free gives back
constexpr u32 kTargets_AfterEffects = 0xfff7fff4;
constexpr s32 kPass_Reduced = 0x1e;
constexpr s32 kPass_Quarter = 0x1f;
constexpr s32 kTextures_ReducedPass = 0x16;
constexpr s32 kTextures_QuarterPass = 0x17;
constexpr u8 kVfxDrawsView = 3;
constexpr u32 kXluMask = 1u << 31 | 1u << 17;              // of a queue's presentMask
constexpr u32 kXluNoExtraDepth = 0x40000;
constexpr u32 kXluKey = 0x80000000;
constexpr s32 kXluQueue = 3;
constexpr u32 kXluExtraDepth = 2;

constexpr u32 kListenerSceneLayers = 0x60 / 8;
constexpr u32 kListenerEffects = 0x68 / 8;
constexpr u32 kListenerLast = 0x70 / 8;

/// The effects' manager (its first part)
struct VfxDrawManager {
    u8 reserved0000[0x1030] = {};
    void* pSystem = nullptr;   // +0x1030
    u8 reserved1038[0x13ec - 0x1038] = {};
    u32 methods = 0;           // +0x13ec: a bit per draw method that is on
};
static_assert(NN_OFFSETOF(VfxDrawManager, pSystem) == 0x1030);
static_assert(NN_OFFSETOF(VfxDrawManager, methods) == 0x13ec);

/// The values the debug object's draw is given (filled by the game)
struct DebugDrawValues {
    agl::RenderBuffer* pBuffer = nullptr;
    const agl::Viewport* pViewport = nullptr;
    const agl::RegisteredTextureData* pColor = nullptr;   // the buffer's textures
    const agl::RegisteredTextureData* pDepth = nullptr;
    u64 unk20 = 0;
};

/// One run of a step
class EffectStep {
public:
    EffectStep(RenderPipeline& pipeline_, agl::DrawHolder& holder_, RmViewRecord& view_, s32 viewIndex_, u32 listenerCall_)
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
    bool HasVfxEmitters(const VfxDrawManager& vfx, u32 methodMask) const;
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
        if (pipeline.pListener == nullptr) return;
        calls.listener_draw(engine::GetVirtual(pipeline.pListener, listenerCall), pipeline.pListener, &holder, phase, &pipeline,
                            &GetView(index));
    }
    void TellListener(u32 phase) { TellListener(phase, static_cast<u32>(viewIndex)); }
    void EndTarget(void* pTarget) {
        if (pTarget == nullptr) return;
        agl::record::EndBuffer(holder, *static_cast<agl::RenderBuffer*>(pTarget));
    }
    void EndViewTarget() { EndTarget(GetViewTarget()); }
    void SetViewport() { agl::record::BeginView(holder, reinterpret_cast<const agl::record::ViewTargets&>(view)); }
    void WriteTextures(s32 pass) { reinterpret_cast<agl::SystemTextureTable&>(view).Write(static_cast<u32>(pass)); }
    void CallJobs(s32 pass) { CallPassJobs(view, holder, static_cast<u32>(pass)); }
    bool IsPassOn(s32 pass) const { return (view.passes[pass].flags & RenderPassEntry::Flag_On) != 0; }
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
    void* GetDeferred() {
        constexpr usize kOptions = 0x8;
        return reinterpret_cast<u8*>(&pipeline.pDeferredOptions) - kOptions;
    }
    void* GetViewTarget() { return const_cast<RmViewViewport*>(view.pViewport); }

    const engine::Calls& calls = engine::GetCalls();
    RenderPipeline& pipeline;
    RenderPassConfig& config;
    agl::DrawHolder& holder;
    RmViewRecord& view;
    s32 viewIndex;
    u32 listenerCall;
};

void EffectStep::MakeHalfColor(bool isFlagSet) {
    DrawHalfColor(*pipeline.pPassConfig, holder, view.viewSlot, isFlagSet ? 0u : 1u);
    view.SetTexture(kSlot_HalfColor, pipeline.pPassConfig->GetEntry(view.viewSlot).halfColor);
}

/// The layers drawn into the reduced target, or without one into the view's (pass_scene_layers_b)
/// The passes into the reduced and the quarter target (post_pass_at)
void EffectStep::DrawReducedPasses() {
    if (!BeginReducedTarget(config, holder, view.viewSlot, true)) return;
    const bool isQuarterLast = (pipeline.flags2ee1 & RenderPipeline::Flag2ee1_QuarterLast) != 0;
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
    auto& buffer = reinterpret_cast<agl::RenderBuffer&>(entry.reducedBuffer);
    agl::record::EndBuffer(holder, buffer);
    if (BeginQuarterTarget(config, holder, view.viewSlot)) {
        WriteTextures(kTextures_QuarterPass);
        CallJobs(kPass_Quarter);
        EndQuarterTarget(config, holder, view.viewSlot);
    }
    agl::record::BeginTargets(holder, buffer, 0);
    agl::record::SetViewport(holder, entry.reducedViewport, buffer);
}

void EffectStep::DrawReducedLayers() {
    const DeferredOptions& options = *pipeline.pDeferredOptions;
    RenderPassConfigEntry& entry = GetEntry();
    if (options.reducedTarget != 1) {
        SetViewport();
        WriteTextures(kTextures_Reduced);
        CallJobs(kPass_ReducedA);
        CallJobs(kPass_ReducedB);
        EndViewTarget();
        constexpr s32 kPointAfterLayers = 5;
        if ((options.depthAfterLayers & 1) != 0) calls.linear_depth_steps(GetDeferred(), &holder, kPointAfterLayers, &view);
        return;
    }
    BeginReducedTarget(config, holder, view.viewSlot, false);
    WriteTextures(kTextures_Reduced);
    CallJobs(kPass_ReducedA);
    CallJobs(kPass_ReducedB);
    EndReducedTarget(config, holder, view.viewSlot);
    constexpr u32 kModeReduced = 2;
    if (entry.depthBuffer.pReducedLevelPool != nullptr) DrawReducedDepth(config, holder, view.viewSlot, kModeReduced, false, false, false);
    const u32 depthA = options.depthReducedA;
    const u32 depthB = options.depthReducedB;
    if ((depthA & 1) != 0 || depthB != 0) calls.reduced_depth_draw(&entry.depthBuffer, &holder, depthA, (depthB | ~depthA) & 1);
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
    if (shadow.pShadowMask == nullptr || shadow.pParam->enableShadowMaskPresets != 1) return;
    const u8 flags = shadow.pShadowMask->enabled;
    if ((flags & ShadowMask::Flag_On) == 0) return;
    agl::DepthBufferEx& depth = GetEntry().depthBuffer;
    const bool isReduced = (flags & ShadowMask::Flag_Reduced) != 0;
    const bool hasReducedTextureB = isReduced && (flags & ShadowMask::Flag_WholeTextureB) == 0;
    auto& target = *static_cast<agl::RenderBuffer*>(GetViewTarget());
    const void* pDepthTarget = isReduced ? static_cast<const void*>(depth.reducedTextureC) : depth.textureC;
    void* pDepthTexture = hasReducedTextureB ? static_cast<void*>(depth.reducedTextureB) : depth.textureB;
    shadow.pShadowMask->Draw(holder, view.viewSlot, target, *static_cast<const agl::RenderTargetDepth*>(pDepthTarget),
                             *static_cast<const agl::RegisteredTextureData*>(pDepthTexture));
}

void EffectStep::FreeLightTexture() {
    SunShadowModule& shadow = pipeline.shadowModule;
    if (pipeline.pOptions->keepLightTexture != 1 || shadow.pParam->writeLightDirection != 1) return;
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
    if ((GetIndexedEntry().flags6 & RenderPassConfigEntry::Flag6_HalfColor) != 0) {
        MakeHalfColor((pipeline.flags2ee2 & RenderPipeline::Flag2ee2_HalfColor) != 0);
    }
    TellListener(0);
    if ((GetIndexedEntry().flags6 & RenderPassConfigEntry::Flag6_HalfColor) != 0) {
        DrawReducedLayers();
    }
    TellListener(1);
    DrawXluLate();
    TellListener(2);
    if ((GetIndexedEntry().flags4 & RenderPassConfigEntry::Flag4_LateHalfColor) != 0) {
        MakeHalfColor((pipeline.flags2ee2 & RenderPipeline::Flag2ee2_LateHalfColor) != 0);
    }
    DrawIndirect();
    if (pipeline.pDeferredOptions->reducedLate == 0) DrawReducedPasses();
    DrawShadowMaskTemp();
    FreeLightTexture();
}

void EffectStep::DrawDepthOfField() {
    const RenderOptions& options = *pipeline.pOptions;
    RenderPassConfigEntry& entry = GetIndexedEntry();
    const bool isOff = options.option1188 == 1 && (options.option11a8 & 1) != 0;
    const bool hasTexture = (entry.flags8 & RenderPassConfigEntry::Flag8_DepthOfField) != 0 && !isOff && options.noDepthOfFieldTexture == 0;
    const RenderViewHelper& helper = pipeline.viewHelper;
    if (helper.pOptions->depthOfField != 1 || helper.pPost70 == nullptr) return;
    /// What the depth of field takes of the view
    struct Camera {
        u8 reserved000[0x228] = {};
        f32 nearZ = 0.0f;   // +0x228
        f32 farZ = 0.0f;    // +0x22c
        u8 reserved230[0x98] = {};
        u8 flags = 0;       // +0x2c8
    };
    static_assert(NN_OFFSETOF(Camera, flags) == 0x2c8);
    auto& targets = reinterpret_cast<agl::record::ViewTargets&>(view);
    const auto& camera = *reinterpret_cast<const Camera*>(targets.pOptions);
    agl::RenderTarget* pDepth = targets.pBuffer->GetRenderTargetDepth();
    if (!hasTexture && pDepth == nullptr) return;
    const agl::RegisteredTextureData& depth =
        hasTexture ? *reinterpret_cast<const agl::RegisteredTextureData*>(entry.depthBuffer.textureB) : agl::record::GetShown(*pDepth);
    reinterpret_cast<DofStage&>(*helper.pPost70)
        .Draw(holder, view.viewSlot, *targets.pBuffer, depth, hasTexture, (camera.flags & 1) != 0, (camera.flags & 2) != 0, camera.nearZ,
              camera.farZ);
}

void EffectStep::DrawRadialBlurs() {
    const ViewItemRenderer& items = pipeline.itemRenderer;
    RadialBlur* pBlur = items.pRadialBlur;
    if (pBlur == nullptr || items.pOptions->radialBlur != 1) return;
    const auto texture = [](void* pTexture) -> const agl::RegisteredTextureData& {
        return *static_cast<const agl::RegisteredTextureData*>(pTexture);
    };
    const u32 slot = view.viewSlot;
    RenderPassConfigEntry& entry = GetIndexedEntry();
    agl::RenderBuffer& target = *static_cast<agl::RenderBuffer*>(GetViewTarget());
    if (pBlur->count >= 1) {
        pBlur->Begin(holder, slot, texture(entry.halfColor));
        pBlur->DrawObjects(holder, slot, target, texture(entry.halfColor));
        pBlur->End(slot);
    }
    if ((pBlur->viewMask >> (slot & 31u) & 1) == 0) return;
    pBlur->Begin(holder, slot, texture(entry.halfColor));
    pBlur->DrawMiddle(holder, slot, target, texture(entry.blurTextureA));
    pBlur->End(slot);
}

void EffectStep::DrawMotionBlur() {
    const RenderViewHelper& helper = pipeline.viewHelper;
    if (helper.pOptions->motionBlur != 1 || helper.pMotionBlur == nullptr) return;
    RenderPassConfigEntry& entry = GetEntry();
    const MotionBlur::Textures textures = {reinterpret_cast<const agl::RegisteredTextureData*>(entry.blurTextureB),
                                           reinterpret_cast<agl::DynamicTexture*>(entry.blurTextureA)};
    helper.pMotionBlur->Draw(holder, textures);
}

bool EffectStep::HasVfxEmitters(const VfxDrawManager& vfx, u32 methodMask) const {
    const RmViewShadowHolder& groups = *view.pShadowHolder;
    const auto& system = *static_cast<const nn::vfx::System*>(vfx.pSystem);
    for (s32 i = 0, count = groups.vfxGroupCount; i < count; ++i) {
        if (system.HasGroupEmitters(groups.vfxGroups[i], methodMask)) return true;
    }
    const s32 lastGroup = system.GetLastGroup();
    return system.HasGroupEmitters(lastGroup, methodMask);
}

void EffectStep::DrawVfxMethod(u32 method) {
    if ((view.vfxFlags & kVfxDrawsView) != kVfxDrawsView) return;
    const auto* pVfx = *static_cast<const VfxDrawManager* const*>(engine::GetAddresses().pVfxManager);
    const u32 mask = 1u << method;
    if (pVfx == nullptr || (pVfx->methods & mask) == 0 || !HasVfxEmitters(*pVfx, mask)) return;
    SetViewport();
    DrawVfxSceneMethod(view, holder, config, method);
    EndViewTarget();
}

void* EffectStep::GetBloomDepth() {
    RenderPassConfigEntry& entry = pipeline.pPassConfig->GetEntry(static_cast<u32>(viewIndex));
    agl::DepthBufferEx& depth = entry.depthBuffer;
    if ((pipeline.flags2ee0 & RenderPipeline::Flag2ee0_BloomDepth) == 0) return depth.linearDepth;
    if ((entry.flags8 & RenderPassConfigEntry::Flag8_ReducedTextureB) != 0) return depth.reducedTextureB;
    if ((entry.flags8 & RenderPassConfigEntry::Flag8_DepthOfField) != 0) return depth.textureB;
    if ((entry.flags8 & RenderPassConfigEntry::Flag8_ReducedDepth) != 0) return depth.reducedLinearDepth;
    return depth.linearDepth;
}

/// Whether the translucent models' depth was drawn
bool EffectStep::DrawXluZPrePass() {
    if (pipeline.pOptions->xluZPrePass != 1 || !HasXlu(GetQueueSet(GetView(view.viewSlot)))) return false;
    ModelView& set = GetQueueSet(view);
    const RenderQueue& queue = set.queues[kXluQueue];
    if (queue.recordCount >= 1 && (queue.presentMask & kXluNoExtraDepth) != 0) {
        calls.pass_extra_depth(GetDeferred(), &holder, &view, kXluExtraDepth);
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
    if (pipeline.pObject3100 != nullptr && pipeline.pProbeOptions->object3100Update == 1) {
        calls.object3100_view_end(pipeline.pObject3100, shown.viewSlot);
    }
    if (pipeline.pReflection != nullptr && pipeline.pProbeOptions->reflectionPasses == 1 &&
        (shown.flags54d8 & RmViewRecord::Flag54d8_Reflection) != 0) {
        calls.reflection_view_end(const_cast<ReflectionTarget*>(pipeline.pReflection), shown.viewSlot);
    }
    ViewItemRenderer& items = pipeline.itemRenderer;
    if (items.pObject90 != nullptr && items.pOptions->object90Free == 1 && items.pObject90->isOn == 1) {
        calls.view_item_object90_end(items.pObject90, viewIndex);
    }
    shown.flags54dc &= static_cast<u16>(~RmViewRecord::Flag54dc_Unk3);
}

void EffectStep::DrawEffects() {
    const bool hasEffects = (pipeline.flags3b14 & RenderPipeline::Flag3b14_PostEffects) != 0;
    TellListener(0);
    if (hasEffects) {
        DrawDepthOfField();
        TellListener(2);
        DrawRadialBlurs();
        DrawMotionBlur();
    }
    if (pipeline.pDeferredOptions->reducedLate == 1) DrawReducedPasses();
    constexpr u32 kVfxMethodA = 7;
    constexpr u32 kVfxMethodB = 9;
    DrawVfxMethod(kVfxMethodA);
    void* pBloomDepth = GetBloomDepth();
    TellListener(1, view.viewSlot);
    if (DrawXluZPrePass() && pipeline.pOptions->noBloomDepth == 1) pBloomDepth = nullptr;
    DrawVfxMethod(kVfxMethodB);
    DrawDebug();
    EndShadows(GetView(static_cast<u32>(viewIndex)));
    calls.view_targets_free_at_effects(GetDeferred(), &view);
    const RenderViewHelper& helper = pipeline.viewHelper;
    if (helper.pObject78 != nullptr && helper.pOptions->object78 == 1) {
        calls.view_helper_object78_draw(helper.pObject78, &holder, view.viewSlot, GetViewTarget(), nullptr);
    }
    if (hasEffects) {
        auto& bloomView = reinterpret_cast<BloomView&>(view);
        reinterpret_cast<BloomStage&>(pipeline.viewHelper).Draw(holder, bloomView, static_cast<const PostTexture*>(pBloomDepth));
        DrawLensFlares(holder, pipeline.itemRenderer, bloomView.index, *bloomView.pBuffer, *bloomView.pViewport);
    }
    TellListener(3);
    const bool hasXlu = pipeline.pOptions->xluZPrePass == 1 && HasXlu(GetQueueSet(GetView(static_cast<u32>(viewIndex))));
    agl::DepthBufferDraw::Get(GetIndexedEntry().depthBuffer).DispatchEnd(holder, hasXlu);
    calls.view_targets_free(&config, static_cast<u32>(viewIndex), kTargets_AfterEffects);
}

/// The debug object's two draws
void EffectStep::DrawDebugObject() {
    ViewWorkEnd* pWork = pipeline.pObject32f0;
    if (pWork == nullptr || pWork->pUnkD8 == nullptr) return;
    DebugDrawValues values;
    calls.debug_values_make(&values, &view, nullptr);
    calls.debug_object_draw_a(pWork->pUnkD8, &holder, view.viewSlot, &values);
    if (pWork->pUnkD8 == nullptr) return;
    calls.debug_values_make(&values, &view, nullptr);
    pWork->pUnkD8->DrawColor(holder, *values.pBuffer, *values.pViewport, *values.pColor);
}

/// (pass_tone_target_gate)
bool EffectStep::HasToneTarget() {
    constexpr u32 kMethod = 0x13;
    constexpr s32 kPassAfterToneMapping = 0x20;
    if ((pipeline.flags2ef9 & RenderPipeline::Flag2ef9_ToneTarget) != 0) return true;
    if ((pipeline.flags2ee1 & RenderPipeline::Flag2ee1_ToneTarget) != 0) return true;
    const bool isAsked = (calls.vfx_view_has_method(&view, kMethod) & 1) != 0 ||
                         (view.passes[kPassAfterToneMapping].flags & RenderPassEntry::Flag_On) != 0;
    return isAsked && (pipeline.pPassConfig->flags & RenderPassConfig::Flag_ToneTarget) != 0;
}

bool EffectStep::IsToneMapped() {
    const DeferredOptions& options = *pipeline.pDeferredOptions;
    const ToneMappingGate& gate = *pipeline.pToneGate;
    bool isOn = options.toneGateA == 1 && pipeline.toneGateC == 1 && pipeline.toneGateValue > 0.0f;
    if (!isOn) isOn = options.toneGateB == 1 && gate.enable == 1 && (gate.viewMask & 1u << (view.viewSlot & 31u)) != 0;
    if (!isOn) isOn = (pipeline.flags2ee1 & RenderPipeline::Flag2ee1_ToneMapped) != 0;
    if (!isOn) isOn = HasToneTarget();
    return isOn && (pipeline.pPassConfig->GetEntry(view.viewSlot).flags & RenderPassConfigEntry::Flag_ToneMappedTarget) != 0;
}

/// The settings of the anti-aliasing (the game's object; its first part)
struct SmaaSettings {
    static constexpr u32 Flag_History = 1u << 0;
    static constexpr u32 Flag_SecondHistory = 1u << 1;
    static constexpr u32 Flag_Unk2 = 1u << 2;

    struct View {
        u8 reserved000[0x100] = {};
        void* pSecondHistory = nullptr;   // +0x100
        void* pHistory = nullptr;         // +0x108
        u8 reserved110[0x10] = {};
        void* pUnk120 = nullptr;          // +0x120
        u8 reserved128[0x18] = {};
    };
    static_assert(sizeof(View) == 0x140);

    u8 reserved000[0x1c0] = {};
    u32 viewCount = 0;      // +0x1c0
    u8 reserved1c4[4] = {};
    View* pViews = nullptr; // +0x1c8
    u8 reserved1d0[0x278 - 0x1d0] = {};
    u32 flags = 0;          // +0x278

    View& GetView(u32 slot) const { return pViews[slot < viewCount ? slot : 0u]; }
};
static_assert(NN_OFFSETOF(SmaaSettings, pViews) == 0x1c8);
static_assert(NN_OFFSETOF(SmaaSettings, flags) == 0x278);

/// What the game's anti-aliasing object is given
struct SmaaInput {
    const RmViewRecord* pView = nullptr;
    void* pColor = nullptr;
    void* pLinearDepth = nullptr;
    void* pReducedDepth = nullptr;
    void* pTextureB = nullptr;
    void* pBuffer = nullptr;
    const agl::Viewport* pViewport = nullptr;
    void* pHistory = nullptr;
    void* pSecondHistory = nullptr;
    void* pUnk120 = nullptr;
    u8 isUnk2 = 0;
};

void EffectStep::DrawSmaa(void* pBuffer, const agl::Viewport* pViewport) {
    RenderViewHelper& helper = pipeline.viewHelper;
    RenderPassConfigEntry& entry = GetEntry();
    auto& settings = *static_cast<SmaaSettings*>(helper.pSmaa);
    constexpr u32 kIsReady = 2;
    constexpr u32 kDraw = 0;
    void* pOutput = helper.smaaOutput;
    const bool isReady = (calls.smaa_output_is_ready(engine::GetVirtual(pOutput, kIsReady), pOutput) & 1) != 0;
    if (!isReady || (helper.noSmaaOutput & 1) != 0) {
        constexpr agl::record::BarrierStages kStages = {2};
        agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(entry.blurTextureA), kStages);
        calls.smaa_draw(&settings, &holder, view.viewSlot, pBuffer, const_cast<agl::Viewport*>(pViewport), entry.blurTextureA);
        return;
    }
    const SmaaSettings::View& record = settings.GetView(view.viewSlot);
    SmaaInput input;
    input.pView = &view;
    input.pColor = entry.blurTextureA;
    input.pLinearDepth = entry.depthBuffer.linearDepth;
    const bool hasReducedDepth = (entry.flags8 & RenderPassConfigEntry::Flag8_ReducedDepth) != 0;
    input.pReducedDepth = hasReducedDepth ? entry.depthBuffer.reducedLinearDepth : nullptr;
    input.pTextureB = entry.depthBuffer.textureB;
    input.pBuffer = pBuffer;
    input.pViewport = pViewport;
    if ((settings.flags & SmaaSettings::Flag_History) != 0) input.pHistory = record.pHistory;
    if ((settings.flags & SmaaSettings::Flag_SecondHistory) != 0) input.pSecondHistory = record.pSecondHistory;
    input.pUnk120 = record.pUnk120;
    input.isUnk2 = (settings.flags & SmaaSettings::Flag_Unk2) != 0 ? 1 : 0;
    calls.smaa_output_draw(engine::GetVirtual(pOutput, kDraw), pOutput, &holder, &input);
}

/// The anti-aliasing (pass_aa). result: whether the game's output object draws the picture
void EffectStep::DrawAntiAliasing(bool isToneMapped, u8& result) {
    RenderViewHelper& helper = pipeline.viewHelper;
    bool hasOutput = false;
    result = helper.pOutput != nullptr ? helper.pOptions->output : 0;
    if (result == 1) {
        hasOutput = true;
        if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) != 0) {
            calls.output_object_begin(helper.pOutput, &holder);
            result &= helper.pOutput->isOn;
            hasOutput = result != 0;
        }
    }
    if (helper.pOptions->smaa == 1 && helper.pSmaa != nullptr && (helper.flags58 & RenderViewHelper::Flag58_NoSmaa) == 0) {
        if (isToneMapped) {
            BeginAntiAliasingColor(config, holder, view.viewSlot);
            DrawSmaa(GetViewTarget(), view.pViewport528);
            EndAntiAliasingColor(config, view.viewSlot);
        } else {
            RenderPassConfigEntry& entry = GetEntry();
            DrawSmaa(entry.preToneTarget, &entry.preToneViewport);
        }
        hasOutput = false;
        result = 0;
    }
    if (helper.pPost60 != nullptr && (helper.flags58 & RenderViewHelper::Flag58_NoPost60) == 0) {
        calls.post60_view_end(helper.pPost60, view.viewSlot, view.viewSlot);
        hasOutput = result == 1;
    }
    if (hasOutput) calls.output_object_draw(helper.pOutput, &holder, view.viewSlot, GetViewTarget());
}

void EffectStep::DrawAfterToneMapping(bool isToneMapped) {
    if (!IsPassOn(kPass_AfterToneMapping)) return;
    RenderPassConfigEntry& entry = GetEntry();
    void* pTarget = isToneMapped ? GetViewTarget() : static_cast<void*>(entry.preToneTarget);
    const agl::Viewport* pViewport = isToneMapped ? view.pViewport528 : &entry.preToneViewport;
    agl::record::BeginTargets(holder, *static_cast<agl::RenderBuffer*>(pTarget), 0);
    agl::record::SetViewport(holder, *pViewport, *static_cast<const agl::RenderBuffer*>(pTarget));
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
    calls.layer3d_frame_output(GetDeferred(), &holder, &view, &pipeline.viewHelper, result);
    agl::DepthBufferDraw::Get(GetIndexedEntry().depthBuffer).FinishEnd(holder);
    calls.view_targets_free(&config, static_cast<u32>(viewIndex), kTargets_All);
    TellListener(2);
    if (pipeline.pObject32f8 != nullptr && view.pInlineArg != nullptr) calls.render_job_report(pipeline.pObject32f8, view.pInlineArg);
}

/// The view, null: the step has nothing to do
RmViewRecord* GetActiveView(RenderPipeline& pipeline, s32 viewIndex, s32 step) {
    const u32 index = static_cast<u32>(viewIndex);
    RmViewRecord& view = pipeline.pViews[index < static_cast<u32>(pipeline.viewCount) ? index : 0u];
    if ((view.flags54dc & RmViewRecord::Flag54dc_Phases) == 0) return nullptr;
    engine::GetCalls().count_step(step);
    return &view;
}

}  // namespace

void DrawLayer3DSceneLayers(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 viewIndex) {
    RmViewRecord* pView = GetActiveView(pipeline, viewIndex, Layer3DStep::SceneLayers);
    if (pView != nullptr) EffectStep(pipeline, *step.pHolder, *pView, viewIndex, kListenerSceneLayers).DrawSceneLayers();
}

void DrawLayer3DEffects(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 viewIndex) {
    RmViewRecord* pView = GetActiveView(pipeline, viewIndex, Layer3DStep::PostEffects);
    if (pView != nullptr) EffectStep(pipeline, *step.pHolder, *pView, viewIndex, kListenerEffects).DrawEffects();
}

void DrawLayer3DLast(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 viewIndex) {
    RmViewRecord* pView = GetActiveView(pipeline, viewIndex, Layer3DStep::Last);
    if (pView != nullptr) EffectStep(pipeline, *step.pHolder, *pView, viewIndex, kListenerLast).DrawLast();
}

}  // namespace gsys
