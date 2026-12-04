#include <algorithm>

#include "agl/agl_RecordTexture.h"
#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_GpuEvent.h"
#include "agl/agl_Layer.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_VolumeMask.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_GBufferDraw.h"
#include "gsys/gsys_GBufferMerge.h"
#include "gsys/gsys_Layer3D.h"
#include "gsys/gsys_OutlineDepth.h"
#include "gsys/gsys_PipelineListener.h"
#include "gsys/gsys_Reflection.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ScreenSpaceOcclusion.h"
#include "gsys/gsys_SceneClear.h"
#include "gsys/gsys_SceneDepth.h"
#include "gsys/gsys_SceneVfx.h"
#include "gsys/gsys_SnapshotModels.h"
#include "gsys/gsys_SunShadow.h"
#include "nvn/nvn_Procs.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_VfxDraw.h"
#include "gsys/gsys_XluZPrePass.h"
#include "gsys/gsys_ViewClusters.h"

// The 3D layer's step 4. Two ways lead to the same end: with a G-buffer (DrawGBuffer) or without (DrawForward)

namespace gsys {

namespace {

// The passes whose jobs the step calls, and the passes the system textures are written for
constexpr s32 kPass_ZPrePass = 0x5;
constexpr s32 kPass_ZPrePassBlend = 0x6;
constexpr s32 kPass_GBuffer = 0x7;
constexpr s32 kPass_GBufferBlend = 0x8;
constexpr s32 kPass_GBufferXlu = 0x9;
constexpr s32 kPass_PreDeferredXlu = 0xa;
constexpr s32 kPass_PreDeferredB = 0xb;
constexpr s32 kPass_PreDeferredC = 0xc;
constexpr s32 kPass_DeferredShading = 0xe;
constexpr s32 kPass_SilhouetteA = 0x13;
constexpr s32 kPass_SilhouetteB = 0x14;
constexpr s32 kPass_Opaque = 0x15;
constexpr s32 kPass_XluDepth = 0x16;
constexpr s32 kPass_Xlu = 0x17;
constexpr s32 kPass_OutlineDepth = 0x21;
constexpr s32 kPass_Outline = 0x22;
constexpr s32 kTextures_Reflection = 0x3;
constexpr s32 kTextures_ZPrePass = 0x4;
constexpr s32 kTextures_GBufferStart = 0x5;
constexpr s32 kTextures_GBuffer = 0x7;
constexpr s32 kTextures_GBufferXlu = 0x9;
constexpr s32 kTextures_PreDeferredXlu = 0xa;
constexpr s32 kTextures_PreDeferredB = 0xb;
constexpr s32 kTextures_PreDeferredC = 0xc;
constexpr s32 kTextures_DeferredShading = 0xe;
constexpr s32 kTextures_Opaque = 0xf;
constexpr s32 kTextures_Outline = 0x10;
constexpr s32 kTextures_Xlu = 0x12;

// The view's texture slots the step sets
constexpr s32 kSlot_StaticShadow = 4;
constexpr s32 kSlot_Reflection = 14;
constexpr s32 kSlot_SsOcclusion = 16;
constexpr s32 kSlot_Depth = 19;
constexpr s32 kSlot_Snapshot = 22;
constexpr s32 kDefaultTexture_SsOcclusion = 7;

constexpr u32 kTargets_AfterProbes = 0x2000;   // what view_targets_free gives back
constexpr u32 kTargets_AfterProbesB = 0x40;
constexpr u32 kTargets_SoftEdge = 0x1;
constexpr u32 kFlag54d8_KeepTargetsB = 1u << 10;
constexpr u32 kBarrierHighlight = 0x28;
constexpr u32 kBarrierOption6a0 = 0x8;
constexpr usize kStaticShadowTexture = 0x480;   // in SunShadowModule::staticShadowDraw
constexpr usize kLightReceiverItems = 0xe50;    // in LightDirectionRecord
constexpr u8 kVfxDrawsView = 3;
constexpr u8 kCameraKind = 1u << 2;             // of ViewCamera::flags46a (meaning U)
constexpr u32 kVfxComputeMask = 3u << 10;       // of VfxManagerHead::flags: when the effects' compute runs
constexpr u32 kVfxComputeEarly = 1u << 10;
constexpr u32 kVfxComputeInGBuffer = 1u << 11;
constexpr u32 kVfxComputeAtGBuffer = 2;


// Where the listener is asked to draw
constexpr u32 kPoint_Start = 0;
constexpr u32 kPoint_Depth = 1;
constexpr u32 kPoint_NoPreDeferred = 2;
constexpr u32 kPoint_GBuffer = 3;
constexpr u32 kPoint_AfterOpaque = 4;
constexpr u32 kPoint_PreDeferred = 5;
constexpr u32 kPoint_PreDeferredAo = 6;
constexpr u32 kPoint_PreDeferredEnd = 7;
constexpr u32 kPoint_DepthGrid = 8;
constexpr u32 kPoint_BeforeShadows = 9;
constexpr u32 kPoint_AfterShadows = 10;
constexpr u32 kPoint_BeforeAo = 11;
constexpr u32 kPoint_AfterAo = 12;
constexpr u32 kPoint_DeferredShading = 13;
constexpr u32 kPoint_DeferredShadingEnd = 14;
constexpr u32 kPoint_BeforeColor = 15;
constexpr u32 kPoint_End = 16;

/// The effects' manager (its first part)
struct VfxManagerHead {
    u8 reserved000[0x1378] = {};
    u32 flags = 0;   // +0x1378
};
static_assert(NN_OFFSETOF(VfxManagerHead, flags) == 0x1378);

struct PrimitiveTextures {
    u8 reserved00[8] = {};
    const void* pTextures[kDefaultTexture_SsOcclusion + 1] = {};   // +0x08
};

VfxManagerHead* GetVfxManager() { return *static_cast<VfxManagerHead**>(engine::GetAddresses().pVfxManager); }

const void* GetDefaultSsOcclusion() {
    const auto* pTextures = *static_cast<const PrimitiveTextures* const*>(engine::GetAddresses().pPrimitiveTextures);
    return pTextures->pTextures[kDefaultTexture_SsOcclusion];
}

/// The record of a view in an array that takes the first for a view past its end
template <typename T>
T& GetRecord(T* pRecords, u32 count, u32 index) {
    return pRecords[index < count ? index : 0u];
}

/// One run of the step
class OpaqueXluStep {
public:
    OpaqueXluStep(RenderPipeline& pipeline_, agl::DrawHolder& holder_, RmViewRecord& view_, s32 viewIndex_)
        : pipeline(pipeline_), shadow(pipeline_.shadowModule), config(*pipeline_.pPassConfig), holder(holder_), view(view_),
          viewIndex(viewIndex_) {}

    void Run();

private:
    void Prepare();
    void DrawSnapshotModels();
    void SetStaticShadowTexture();
    void BeginVfxCompute();
    void DrawReflection();
    void DrawDepth();
    bool BeginGBuffer();
    bool DrawZPrePass();
    bool DrawForward();      // true: the depth grid was made (what follows may read it)
    bool DrawGBuffer();
    void DrawGBufferBlend();
    void DrawPreDeferred();
    void DrawLinearDepthGrid();
    void DrawShadowsAndAo();
    bool DrawVolumeMask();
    void FreeShadowTexture();
    void DrawViewItems();
    void DrawDeferredShading();
    void DrawColor(bool hasDepthGrid);
    void DrawOutlines();
    void ReturnDepth();
    void FreeDepthCopy();
    void End();
    void FreeLightTexture();
    void FreeSsOcclusion();

    void TellListener(u32 point);
    void DrawSunShadowPass();
    void DrawSunShadow(s32 point);
    void DrawSunShadowAfterOpaque();
    void DrawPreDeferredDepth();
    bool UseDepthCopy();
    bool MakeSoftEdgeDepth();
    bool HasGBufferVfxCompute() const;
    void DrawGBufferVfx();
    void DrawPreDeferredXlu();
    void WaitForEvent();
    void EndViewTarget();
    void WaitForTargets() {
        const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
        Barrier(nvn::BarrierBits_OrderFragments | nvn::BarrierBits_InvalidateTexture | (takesL2 ? nvn::BarrierBits_InvalidateL2Cache : 0u));
    }
    void Barrier(u32 bits) { nvn::GetProcs().CommandBufferBarrier(holder.pCommands, bits); }
    void SetViewport() { agl::record::BeginView(holder, reinterpret_cast<const agl::record::ViewTargets&>(view)); }
    void WriteTextures(s32 pass) { reinterpret_cast<agl::SystemTextureTable&>(view).Write(static_cast<u32>(pass)); }
    void CallJobs(s32 pass) { CallPassJobs(view, holder, static_cast<u32>(pass)); }
    bool IsHighlighted() const { return (view.flags54dc & RmViewRecord::Flag54dc_Highlight) != 0; }
    RmViewRecord& GetIndexedView() {
        return GetRecord(pipeline.pViews, static_cast<u32>(pipeline.viewCount), static_cast<u32>(viewIndex));
    }
    RenderPassConfigEntry& GetEntry() { return config.GetEntry(view.viewSlot); }
    /// The object pDeferredOptions and pPassConfig are in (its +0x8 and +0x18)
    void* GetDeferred() {
        constexpr usize kOptions = 0x8;
        return reinterpret_cast<u8*>(&pipeline.pDeferredOptions) - kOptions;
    }
    RenderTargetFormat& GetFormat() { return const_cast<RenderTargetFormat&>(*GetEntry().pFormat); }
    void* GetViewTarget() { return const_cast<RmViewViewport*>(view.pViewport); }

    const engine::Calls& calls = engine::GetCalls();
    RenderPipeline& pipeline;
    SunShadowModule& shadow;
    RenderPassConfig& config;
    agl::DrawHolder& holder;
    RmViewRecord& view;
    s32 viewIndex;
    bool vfxCompute = false;
};

void OpaqueXluStep::TellListener(u32 point) {
    PipelineListener* pListener = GetPipelineListener(pipeline);
    if (pListener == nullptr) return;
    pListener->Send(PipelineListener::Call_Draw, holder, static_cast<s32>(point), pipeline, GetIndexedView());
}

void OpaqueXluStep::DrawSunShadowPass() {
    RmViewRecord& shown = GetIndexedView();
    if (engine::IsChecking() == 0) {
        shadow.DrawPass(&holder.GetJobHolder(), shown);
    } else {
        calls.pass_sun_shadow(&shadow, &holder, &shown);
    }
}

void OpaqueXluStep::DrawSunShadow(s32 point) {
    const RenderOptions& options = *pipeline.pOptions;
    if ((options.sunShadowAfterOpaque & 1) != 0 || options.sunShadowPoint != point) return;
    DrawSunShadowPass();
}

void OpaqueXluStep::DrawSunShadowAfterOpaque() {
    const RenderOptions& options = *pipeline.pOptions;
    if ((options.sunShadowAfterOpaque & 1) == 0 && options.sunShadowPoint != RenderOptions::SunShadowPoint_AfterOpaque) return;
    DrawSunShadowPass();
}

/// The list waits for the compute work of the view (the view's event is taken by whoever asks first)
void OpaqueXluStep::WaitForEvent() {
    agl::GpuEventManager& manager = agl::GpuEventManager::Get();
    engine::LockMutex(&view.eventMutex);
    if (view.eventIndex == RmViewRecord::NoEvent) {
        view.eventValue = static_cast<u32>(agl::GpuEventManager::TakeValue());
        view.eventIndex = static_cast<u16>(manager.TakeEvent());
    }
    engine::UnlockMutex(&view.eventMutex);
    manager.Wait(holder, view.eventIndex, view.eventValue);
}

void OpaqueXluStep::EndViewTarget() {
    void* pTarget = GetViewTarget();
    if (pTarget == nullptr) return;
    agl::record::PopTarget(holder);
}

void OpaqueXluStep::Prepare() {
    const RenderPassConfigEntry& entry = GetEntry();
    if ((entry.flags & RenderPassConfigEntry::Flag_HasSceneDepth) == 0) {
        const u32 cameraKind = (view.pCameras->flags46a & kCameraKind) != 0 ? 2u : 0u;
        const u32 targetKind = view.pViewport != nullptr ? 1u : 0u;
        PrepareSceneDepth(config, holder, view.viewSlot, cameraKind + targetKind, view.pCameras->frustum);
        TellListener(kPoint_Start);
    }
    DrawSnapshotModels();
    const RenderPassConfigEntry& indexed = config.GetEntry(static_cast<u32>(viewIndex));
    view.unk5c8[0] = indexed.unk0c[0];
    view.unk5c8[1] = indexed.unk0c[1];
    SetStaticShadowTexture();
    DrawSunShadow(RenderOptions::SunShadowPoint_First);
    BeginVfxCompute();
    DrawReflection();
}

void OpaqueXluStep::DrawSnapshotModels() {
    if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) == 0) return;
    if (pipeline.pObject3b68 == nullptr || pipeline.pOptions->object3b68On != 1) return;
    RmViewTextureState& state = view.textureStates[kSlot_Snapshot];
    if (state.pSaved == nullptr) {
        state.pSaved = view.pTextures[kSlot_Snapshot];
        view.SetTexture(kSlot_Snapshot, pipeline.pSnapshotTexture);
    }
    reinterpret_cast<SnapshotModels*>(pipeline.pObject3b68)->Draw(holder, view);
    view.RestoreTexture(kSlot_Snapshot);
}

void OpaqueXluStep::SetStaticShadowTexture() {
    if ((shadow.flags & SunShadowModule::Flag_StaticDepthShadow) == 0 || shadow.pParam->enableStaticDepthShadow != 1) return;
    for (s32 i = 0; i < 3; ++i) {
        if (shadow.staticShadowBoxMin[i] > shadow.staticShadowBoxMax[i]) return;
    }
    view.SetTexture(kSlot_StaticShadow, shadow.staticShadowDraw + kStaticShadowTexture);
}

void OpaqueXluStep::BeginVfxCompute() {
    if ((view.vfxFlags & kVfxDrawsView) != kVfxDrawsView) return;
    if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) == 0) return;
    if ((pipeline.flags3b16 & RenderPipeline::Flag3b16_VfxCompute) == 0) return;
    vfxCompute = true;
    VfxManagerHead* pVfx = GetVfxManager();
    if ((pVfx->flags & kVfxComputeMask) == kVfxComputeEarly) calls.gsys_vfx_compute(pVfx, &holder, &view, &config, 1);
}

void OpaqueXluStep::DrawReflection() {
    if (pipeline.pReflection == nullptr || pipeline.pProbeOptions->reflectionPasses != 1) return;
    if ((view.flags54d8 & RmViewRecord::Flag54d8_Reflection) == 0) return;
    WriteTextures(kTextures_Reflection);
    reinterpret_cast<Reflection*>(const_cast<ReflectionTarget*>(pipeline.pReflection))->Draw(holder, view.viewSlot, *static_cast<const agl::RenderBuffer*>(GetViewTarget()));
    const ReflectionTarget& target = *pipeline.pReflection;
    view.SetTexture(kSlot_Reflection, GetRecord(target.pRecords, target.recordCount, view.viewSlot).texture);
}

void OpaqueXluStep::DrawDepth() {
    ClearScene(config, holder, view, pipeline.pObject32f0);
    SetViewport();
    if ((view.occluder.flags & GridOccluderFlag::kDebugDraw) != 0) calls.grid_occluder_draw(&view.occluder, &holder, GetViewTarget(), const_cast<agl::Viewport*>(view.pViewport528));
    EndViewTarget();
    TellListener(kPoint_Depth);
    if (pipeline.lateCompute == RenderPipeline::LateCompute_InStep4) {
        DispatchViewClusters(pipeline, holder, viewIndex, (pipeline.flags3b20 & RenderPipeline::Flag3b20_EarlyCompute) != 0);
    }
}

bool OpaqueXluStep::BeginGBuffer() {
    if ((config.flags & RenderPassConfig::Flag_EarlyLinearDepth) != 0) {
        calls.linear_depth_steps(GetDeferred(), &holder, 0, &view);
    }
    if ((pipeline.flags2ef8 & RenderPipeline::Flag2ef8_NoGBuffer) != 0) return false;
    return gsys::BeginGBuffer(GetFormat(), holder, reinterpret_cast<agl::RenderBuffer&>(GetEntry().targetViewport));
}

/// The passes read a softened copy of the depth. False: the options have it off
bool OpaqueXluStep::MakeSoftEdgeDepth() {
    const DeferredOptions& options = *pipeline.pDeferredOptions;
    if (options.depthCopy != 1) return false;
    RmViewTextureState& state = view.textureStates[kSlot_Depth];
    if (state.pSaved == nullptr) {
        state.pSaved = view.pTextures[kSlot_Depth];
        view.SetTexture(kSlot_Depth, GetEntry().softEdgeDepth);
    }
    CopySoftEdgeDepth(config, holder, view.viewSlot, (options.softEdgeOptions & 1) == 0, (options.softEdgeUnk & 1) != 0);
    return true;
}

/// The models' depth, then that of the blended ones, which read a softened copy of the first (pass_opaque). False: the depth
/// grid's first step has begun, or there is no such pass
bool OpaqueXluStep::DrawZPrePass() {
    const DeferredOptions& options = *pipeline.pDeferredOptions;
    if (options.zPrePass != 1 || (view.flags54dc & RmViewRecord::Flag54dc_ZPrePass) == 0) return false;
    WriteTextures(kTextures_ZPrePass);
    CallJobs(kPass_ZPrePass);
    if (options.depthCopy == 1) {
        EndViewTarget();
        MakeSoftEdgeDepth();
        SetViewport();
    }
    CallJobs(kPass_ZPrePassBlend);
    if (options.selectableZPrePass != 1 || (options.noZPrePassGrid & 1) != 0) return true;
    agl::DepthBufferDraw::Get(GetEntry().depthBuffer).DispatchNearest(holder, true);
    return false;
}

bool OpaqueXluStep::DrawForward() {
    SetViewport();
    const bool hasDepthGrid = DrawZPrePass();
    EndViewTarget();
    TellListener(kPoint_AfterOpaque);
    DrawSunShadowAfterOpaque();
    if (pipeline.pDeferredOptions->zPrePassHighlight == 1 && IsHighlighted()) Barrier(kBarrierHighlight);
    if (pipeline.pOptions->queueBuildBit1 == 1) Barrier(kBarrierOption6a0);
    WaitForEvent();
    if (hasDepthGrid) DrawLinearDepthGrid();
    return hasDepthGrid;
}

void OpaqueXluStep::DrawLinearDepthGrid() {
    TellListener(kPoint_DepthGrid);
    gsys::DrawLinearDepthGrid(GetDeferred(), *pipeline.pDeferredOptions, config, GetFormat(), holder, view);
}

/// The jobs that blend into the G-buffer, after what was drawn into it (pass_gbuffer_blend)
void OpaqueXluStep::DrawGBufferBlend() {
    if (pipeline.pDeferredOptions->gbufferBlend != 1) return;
    agl::record::PopTarget(holder);
    WaitForTargets();
    BindGBuffer(GetFormat(), holder);
    WriteTextures(kPass_GBufferBlend);
    CallJobs(kPass_GBufferBlend);
}

bool OpaqueXluStep::DrawGBuffer() {
    RenderTargetFormat& format = GetFormat();
    SetGBufferTextures(format, view);
    WriteTextures(kTextures_GBufferStart);
    const DeferredOptions& options = *pipeline.pDeferredOptions;
    if (options.zPrePass == 1 && (view.flags54dc & RmViewRecord::Flag54dc_ZPrePass) != 0) {
        WriteTextures(kTextures_ZPrePass);
        CallJobs(kPass_ZPrePass);
        if (options.selectableZPrePass == 1 && (options.noZPrePassGrid & 1) == 0) {
            agl::DepthBufferDraw::Get(GetEntry().depthBuffer).DispatchNearest(holder, true);
        }
    }
    if (options.zPrePassHighlight == 1 && IsHighlighted()) {
        agl::record::PopTarget(holder);
        Barrier(kBarrierHighlight);
        BindGBuffer(format, holder);
    }
    if (pipeline.pOptions->queueBuildBit1 == 1) Barrier(kBarrierOption6a0);
    WriteTextures(kTextures_GBuffer);
    CallJobs(kPass_GBuffer);
    if (options.gbufferHighlight == 1 && IsHighlighted()) {
        agl::record::PopTarget(holder);
        Barrier(kBarrierHighlight);
        BindGBuffer(format, holder);
    }
    TellListener(kPoint_GBuffer);
    DrawGBufferBlend();
    DrawGBufferVfx();
    agl::record::PopTarget(holder);
    TellListener(kPoint_AfterOpaque);
    DrawSunShadowAfterOpaque();
    if (vfxCompute) calls.gsys_vfx_compute(GetVfxManager(), &holder, &view, pipeline.pPassConfig, kVfxComputeAtGBuffer);
    if ((calls.pass_pre_deferred_begin(GetDeferred(), &holder, &view, pipeline.probeCapture) & 1) != 0) {
        DrawPreDeferred();
        WaitForEvent();
    } else {
        TellListener(kPoint_NoPreDeferred);
        calls.pass_before_xlu(GetDeferred(), &holder, &view);
        WaitForEvent();
        DrawLinearDepthGrid();
    }
    return true;
}

/// Whether the effects' compute runs among the G-buffer's effects
bool OpaqueXluStep::HasGBufferVfxCompute() const {
    const VfxManagerHead* pVfx = GetVfxManager();
    if (pVfx == nullptr || (view.vfxFlags & kVfxDrawsView) != kVfxDrawsView) return false;
    if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) == 0 || (pVfx->flags & kVfxComputeInGBuffer) == 0) return false;
    const auto* pLayer = reinterpret_cast<const agl::lyr::Layer*>(view.pCameraHolder);
    const RenderPipeline* pLayerPipeline = pLayer != nullptr ? pLayer->pPipeline : nullptr;
    return pLayerPipeline == nullptr || (pLayerPipeline->flags3b16 & RenderPipeline::Flag3b16_VfxCompute) != 0;
}

/// The effects drawn into the G-buffer, and the models blended over it (pass_gbuffer_vfx). The G-buffer is bound
void OpaqueXluStep::DrawGBufferVfx() {
    constexpr s32 kPointGBuffer = 1;
    constexpr u32 kPointVfxFirst = 1;
    constexpr u32 kPointVfxLast = 4;
    constexpr u32 kMethod_GBuffer = 0x16;
    constexpr agl::record::BarrierStages kFragments = {2};
    const bool hasCompute = HasGBufferVfxCompute();
    if (hasCompute) {
        agl::record::PopTarget(holder);
        calls.gsys_vfx_compute(GetVfxManager(), &holder, &view, &config, kPointVfxFirst);
        calls.vfx_compute_after(GetVfxManager(), &holder, &view, &config, kPointVfxFirst);
        BindGBuffer(GetFormat(), holder);
    }
    auto* pManager = reinterpret_cast<VfxManager*>(GetVfxManager());
    const auto& views = *static_cast<const VfxViewSetHolder*>(GetDeferred());
    auto& vfxView = reinterpret_cast<VfxDrawView&>(view);
    auto* pGfx = reinterpret_cast<VfxGfxContext*>(&holder);
    const auto& textures = **static_cast<const VfxPrimitiveTextures* const*>(engine::GetAddresses().pSystemTextures);
    DrawVfxMethods14And15(views, pGfx, vfxView, false, pManager, textures);
    DrawVfxMethods11And12(views, pGfx, vfxView, false, pManager, textures);
    const bool hasBlend = (view.passes[kPass_GBufferXlu].flags & RenderPassEntry::Flag_On) != 0;
    if (hasBlend || (pipeline.flags2ef9 & RenderPipeline::Flag2ef9_GBufferXlu) != 0) {
        agl::record::PopTarget(holder);
        calls.linear_depth_steps(GetDeferred(), &holder, kPointGBuffer, &view);
        const bool hasSoftEdge = MakeSoftEdgeDepth();
        agl::record::Barrier(holder, kFragments);
        BindGBuffer(GetFormat(), holder);
        WriteTextures(kTextures_GBufferXlu);
        CallJobs(kPass_GBufferXlu);
        if (hasSoftEdge) calls.view_targets_free(&config, view.viewSlot, kTargets_SoftEdge);
    }
    if (hasCompute) {
        agl::record::PopTarget(holder);
        calls.gsys_vfx_compute(GetVfxManager(), &holder, &view, &config, kPointVfxLast);
        BindGBuffer(GetFormat(), holder);
    }
    DrawVfxSceneMethod(view, holder, config, kMethod_GBuffer, nullptr);
}

void OpaqueXluStep::DrawPreDeferred() {
    TellListener(kPoint_PreDeferred);
    gsys::DrawVolumeMask(pipeline.itemRenderer, holder, view, config, shadow);
    DrawSsOcclusion(holder, view, config, shadow);
    TellListener(kPoint_PreDeferredAo);
    void* pShading = const_cast<ShadingSet*>(pipeline.pShading);
    calls.pass_pre_deferred_bind(GetDeferred(), &holder, &view, pipeline.probeCapture);
    calls.shading_set_bind(pShading, &holder, viewIndex);
    WriteTextures(kTextures_PreDeferredB);
    CallJobs(kPass_PreDeferredB);
    agl::record::PopTarget(holder);
    DrawPreDeferredXlu();
    DrawPreDeferredDepth();
    calls.shading_set_bind_cleared(pShading, &holder, viewIndex);
    WriteTextures(kTextures_PreDeferredC);
    CallJobs(kPass_PreDeferredC);
    agl::record::PopTarget(holder);
    FreeSsOcclusion();
    TellListener(kPoint_PreDeferredEnd);
}

/// The depth of the blended models and pass 10, into the shading's own target; then what comes before the blended models
/// (pass_pre_deferred_xlu)
void OpaqueXluStep::DrawPreDeferredXlu() {
    constexpr u32 kXlu = 1u << 31;
    const auto hasXlu = [&](const RenderQueue& queue) { return queue.recordCount >= 1 && (queue.presentMask & kXlu) != 0; };
    ModelView& set = GetRecord(pipeline.pQueueSets, pipeline.queueSetCount, view.viewSlot);
    const bool drawsModels = pipeline.pOptions->xluZPrePass == 1 && (hasXlu(*set.materialGroups.pFirst) || hasXlu(*set.materialGroups.pSecond));
    const bool drawsPass = (view.passes[kPass_PreDeferredXlu].flags & RenderPassEntry::Flag_On) != 0;
    const ShadingSet& shading = *pipeline.pShading;
    const ShadingRecord& record = GetRecord(shading.pRecords, shading.recordCount, view.viewSlot);
    if ((drawsModels || drawsPass) && (record.flags0 & ShadingRecord::Flag0_XluTarget) != 0) {
        agl::record::LocalColorTarget color;
        agl::record::LocalDepthTarget depth;
        color.SetTexture(record.xluTexture);
        depth.SetTexture(agl::DepthBufferDraw::Get(GetEntry().depthBuffer).levels[1].GetDepthTarget().GetTexture());
        agl::record::LocalBuffer local;
        local.SetSize(agl::record::GetSize(color.Get()));
        local.buffer.SetRenderTargetColor(0, &color.Get());
        local.buffer.SetRenderTargetDepth(&depth.Get());
        agl::record::SetViewport(holder, local.viewport, local.buffer);
        agl::record::BeginTargets(holder, local.buffer, 0);
        if (drawsModels) {
            DrawXluZPrePass(reinterpret_cast<const XluZPrePassGroups&>(set.materialGroups), holder, view, kXlu, false, view.pInlineArg,
                            XluZPrePassCamera::First);
        }
        if (drawsPass) {
            WriteTextures(kTextures_PreDeferredXlu);
            CallJobs(kPass_PreDeferredXlu);
        }
        agl::record::PopTarget(holder);
    }
    TellListener(kPoint_NoPreDeferred);
    calls.pass_before_xlu(GetDeferred(), &holder, &view);
    TellListener(kPoint_DepthGrid);
}

/// (pass_pre_deferred_depth)
void OpaqueXluStep::DrawPreDeferredDepth() {
    constexpr s32 kPointPreDeferred = 3;
    constexpr s32 kMergedSet = 1;
    constexpr u32 kSelectedChannel = 2;
    auto& format = const_cast<RenderTargetFormat&>(*GetEntry().pFormat);
    MergeGBuffer(format, holder);
    // (the game's function also makes text for a debug view here, which nothing reads)
    calls.linear_depth_steps(GetDeferred(), &holder, kPointPreDeferred, &view);
    calls.gbuffer_depth_resolve(&format, &holder, kMergedSet, kSelectedChannel);
}

void OpaqueXluStep::DrawShadowsAndAo() {
    DrawSunShadow(RenderOptions::SunShadowPoint_AfterDepthGrid);
    const bool noVolumeMask = !DrawVolumeMask();
    FreeShadowTexture();
    TellListener(kPoint_AfterShadows);
    calls.probe_capture_step4(pipeline.probeCapture, &holder, &view, &config, noVolumeMask ? 1u : 0u);
    calls.view_targets_free(&config, static_cast<u32>(viewIndex), kTargets_AfterProbes);
    TellListener(kPoint_BeforeAo);
    if ((view.flags54d8 & kFlag54d8_KeepTargetsB) == 0) {
        calls.view_targets_free(&config, static_cast<u32>(viewIndex), kTargets_AfterProbesB);
    }
    if (!noVolumeMask) DrawSsOcclusion(holder, view, config, shadow);
    calls.pass_shadow_after_ao(&shadow, &holder, &view, &config);
    DrawViewItems();
    TellListener(kPoint_AfterAo);
    if ((calls.pass_deferred_shading_begin(GetDeferred(), &holder, &view) & 1) != 0) DrawDeferredShading();
}

/// False: the view's shading has the volume mask and the ambient occlusion off
bool OpaqueXluStep::DrawVolumeMask() {
    if (pipeline.pShading != nullptr) {
        const ShadingSet& shading = *pipeline.pShading;
        const ShadingRecord& record = GetRecord(shading.pRecords, shading.recordCount, static_cast<u32>(viewIndex));
        if ((record.flags & ShadingRecord::Flag_NoVolumeMask) != 0) return false;
    }
    gsys::DrawVolumeMask(pipeline.itemRenderer, holder, view, config, shadow);
    return true;
}

/// The sun shadow's second texture is not read after this
void OpaqueXluStep::FreeShadowTexture() {
    const DepthShadowParam& param = *shadow.pParam;
    if (param.createDepthShadow != 1 || param.enableSunShadow != 1 || (param.disableFlags & 1) != 0) return;
    if ((shadow.viewEnable & 1u << (static_cast<u32>(viewIndex) & 31u)) == 0) return;
    SunShadow& sun = GetRecord(shadow.pShadows, shadow.shadowCount, static_cast<u32>(viewIndex));
    agl::record::FreeTexture(sun.target.pBlock4E0);
}

void OpaqueXluStep::DrawViewItems() {
    if (pipeline.pOptions->viewItems != 1) return;
    ViewItemRenderer& items = pipeline.itemRenderer;
    calls.pass_view_items(&items, &holder, &view, &config, &shadow);
    if (items.pOptions->lightReceiver != 1) return;
    LightDirectionReceiver& receiver = *shadow.pLightReceiver;
    LightDirectionRecord& record = GetRecord(receiver.pRecords, receiver.recordCount, static_cast<u32>(viewIndex));
    calls.pass_view_items_light(&items, &holder, viewIndex, &config, &receiver,
                                reinterpret_cast<u8*>(&record) + kLightReceiverItems);
}

void OpaqueXluStep::DrawDeferredShading() {
    TellListener(kPoint_DeferredShading);
    WriteTextures(kTextures_DeferredShading);
    CallJobs(kPass_DeferredShading);
    TellListener(kPoint_DeferredShadingEnd);
    calls.pass_deferred_shading_end(GetDeferred(), &holder, &view);
}

/// The outlined models' depth, then their outlines, which read it (pass_silhouette)
void OpaqueXluStep::DrawOutlines() {
    if ((view.passes[kPass_Outline].flags & RenderPassEntry::Flag_On) == 0 || pipeline.pOutlineDepth->isOn != 1) return;
    EndViewTarget();
    const f32* pArea = reinterpret_cast<const agl::RenderBuffer&>(GetEntry().targetViewport).GetPhysicalArea();
    OutlineDepth::View& outline = *pipeline.pOutlineDepth->ppViews[view.viewSlot];
    outline.SetSize(static_cast<s32>(pArea[2] - pArea[0]), static_cast<s32>(pArea[3] - pArea[1]));
    outline.Begin(holder);
    CallJobs(kPass_OutlineDepth);
    outline.End(holder);
    SetViewport();

    RmViewTextureState& state = view.textureStates[kSlot_Depth];
    if (state.pSaved == nullptr) {
        state.pSaved = view.pTextures[kSlot_Depth];
        view.SetTexture(kSlot_Depth, &outline.sampler);
    }
    WriteTextures(kTextures_Outline);
    CallJobs(kPass_Outline);
    agl::record::FreeTexture(outline.pTexture);
    view.RestoreTexture(kSlot_Depth);
}

void OpaqueXluStep::DrawColor(bool hasDepthGrid) {
    const bool usesDepthCopy = UseDepthCopy();
    TellListener(kPoint_BeforeColor);
    SetViewport();
    WriteTextures(kTextures_Opaque);
    CallJobs(kPass_Opaque);
    if (usesDepthCopy) {
        EndViewTarget();
        ReturnDepth();
        SetViewport();
    }
    DrawOutlines();
    CallJobs(kPass_SilhouetteA);
    CallJobs(kPass_SilhouetteB);
    FreeDepthCopy();
    CallJobs(kPass_XluDepth);
    if (!hasDepthGrid) {
        EndViewTarget();
        DrawLateDepthGrid(GetDeferred(), *pipeline.pDeferredOptions, config, holder, view);
        SetViewport();
    }
    WriteTextures(kTextures_Xlu);
    CallJobs(kPass_Xlu);
}

/// Whether the opaque models draw into the depth's copy; if not, it is given back here (pass_depth_copy_gate)
bool OpaqueXluStep::UseDepthCopy() {
    const DeferredOptions& options = *pipeline.pDeferredOptions;
    if (options.depthCopy != 1) return false;
    if ((options.softEdgeOptions & 1) == 0) {
        ReturnDepth();
        FreeDepthCopy();
        return false;
    }
    RenderPassConfigEntry& entry = GetEntry();
    if (entry.depthEvent.IsOfThisFrame()) entry.depthEvent.Wait(holder);
    if (entry.pDepthCopy == nullptr) return true;
    agl::DepthBufferEx& depthBuffer = entry.depthBuffer;
    depthBuffer.pSavedDepth = depthBuffer.pDepth;
    agl::DepthBufferDraw::Get(depthBuffer).SetTexture(0, agl::DepthLevel::Raw, *static_cast<const agl::DynamicTexture*>(entry.pDepthCopy));
    return true;
}

/// The passes after this one draw into the view's own depth again, not the copy
void OpaqueXluStep::ReturnDepth() {
    if (pipeline.pDeferredOptions->depthCopy != 1) return;
    RenderPassConfigEntry& entry = GetEntry();
    if (entry.pDepthCopy == nullptr) return;
    agl::DepthBufferEx& depthBuffer = entry.depthBuffer;
    agl::DepthBufferDraw::Get(depthBuffer).SetTexture(0, agl::DepthLevel::Raw, *static_cast<const agl::DynamicTexture*>(depthBuffer.pSavedDepth));
    depthBuffer.pSavedDepth = nullptr;
    if ((entry.flags & RenderPassConfigEntry::Flag_DepthTargetChanged) == 0) return;
    auto& format = const_cast<RenderTargetFormat&>(*entry.pFormat);
    reinterpret_cast<agl::TargetData&>(format.depthTarget)
        .Show(*reinterpret_cast<const agl::RegisteredTextureData*>(depthBuffer.pDepth), format.depthTargetLevel, format.depthTargetLayer);
    entry.flags &= ~RenderPassConfigEntry::Flag_DepthTargetChanged;
}

void OpaqueXluStep::FreeDepthCopy() {
    if (pipeline.pDeferredOptions->depthCopy != 1) return;
    RenderPassConfigEntry& entry = GetEntry();
    if (entry.pDepthCopy == nullptr) return;
    agl::record::FreeTexture(entry.pDepthCopy);
    view.RestoreTexture(kSlot_Depth);
}

void OpaqueXluStep::End() {
    if (pipeline.pObject32f0 != nullptr) pipeline.pObject32f0->DrawOpaque(holder, view);
    if (PipelineListener* pListener = GetPipelineListener(pipeline)) {
        pListener->Send(PipelineListener::Call_DrawEnd, holder, 0, pipeline, GetIndexedView());
    }
    EndViewTarget();
    agl::DepthBufferDraw::Get(GetEntry().depthBuffer).FinishGrid(holder);
    calls.view_targets_free(pipeline.pPassConfig, view.viewSlot, pipeline.unusedTargets);
    FreeLightTexture();
    FreeSsOcclusion();
    TellListener(kPoint_End);
    if (!vfxCompute) return;
    VfxManagerHead* pVfx = GetVfxManager();
    if ((pVfx->flags & kVfxComputeMask) == 0) calls.gsys_vfx_compute(pVfx, &holder, &view, &config, 1);
}

void OpaqueXluStep::FreeLightTexture() {
    if ((pipeline.pOptions->keepLightTexture & 1) != 0 || shadow.pParam->writeLightDirection != 1) return;
    if (shadow.pLightReceiver == nullptr || shadow.pLightReceiver->flags != 1) return;
    LightDirectionReceiver& receiver = *shadow.pLightReceiver;
    LightDirectionRecord& record = GetRecord(receiver.pRecords, receiver.recordCount, view.viewSlot);
    if (record.pTexture != nullptr) {
        agl::record::FreeTexture(record.pTexture);
        record.isFreed = 1;
    }
    record.isDrawn = 0;
}

void OpaqueXluStep::FreeSsOcclusion() {
    const DepthShadowParam& param = *shadow.pParam;
    if (param.createSsOcclusion != 1 || param.freeSsOcclusion != 1 || shadow.pSsOcclusion == nullptr) return;
    ScreenSpaceOcclusion& occlusion = *shadow.pSsOcclusion;
    agl::record::FreeTexture(GetRecord(occlusion.pRecords, occlusion.recordCount, view.viewSlot).pTexture);
    view.pTextures[kSlot_SsOcclusion] = GetDefaultSsOcclusion();
    view.textureStates[kSlot_SsOcclusion].flags |= RmViewTextureState::Flag_Stale;
}

void OpaqueXluStep::Run() {
    Prepare();
    DrawDepth();
    const bool hasDepthGrid = BeginGBuffer() ? DrawGBuffer() : DrawForward();
    TellListener(kPoint_BeforeShadows);
    if (hasDepthGrid) DrawShadowsAndAo();
    DrawColor(hasDepthGrid);
    End();
}

}  // namespace

void DrawLayer3DOpaqueXlu(RenderPipeline& pipeline, agl::lyr::LayerStep& step, s32 viewIndex) {
    const u32 index = static_cast<u32>(viewIndex);
    RmViewRecord& view = pipeline.pViews[index < static_cast<u32>(pipeline.viewCount) ? index : 0u];
    if ((view.flags54dc & RmViewRecord::Flag54dc_Phases) == 0) return;
    engine::CountStep(Layer3DStep::OpaqueXlu);
    OpaqueXluStep(pipeline, *step.pHolder, view, viewIndex).Run();
}

}  // namespace gsys
