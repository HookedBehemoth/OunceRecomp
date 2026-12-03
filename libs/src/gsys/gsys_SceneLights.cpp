#include <algorithm>
#include <cstring>

#include "agl/agl_ComputeList.h"
#include "agl/agl_LocalTargets.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_Reprojection.h"
#include "gsys/gsys_ShadingRateImage.h"
#include "gsys/gsys_JobRecord.h"
#include "agl/agl_CubeMap.h"
#include "gsys/gsys_LightExposure.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SkyTables.h"
#include "nvn/nvn_Procs.h"

// The scene's passes of Phase_Lights (pass_scene_pipeline)

namespace gsys {

using namespace scene;

namespace {

constexpr usize kTextureB = 0xf8;   // the second texture of the pairs in the depth buffer
constexpr u32 kDebugFog = 1u << 27;

/// The world and its environment (their first parts)
struct Environment {
    u8 reserved000[0xc00] = {};
    LightExposure* pExposureSum = nullptr;   // +0xc00
};
static_assert(NN_OFFSETOF(Environment, pExposureSum) == 0xc00);
struct World {
    u8 reserved000[0x1e8] = {};
    const Environment* pEnvironment = nullptr;   // +0x1e8
};
static_assert(NN_OFFSETOF(World, pEnvironment) == 0x1e8);

struct WetMaskInput {
    const void* pPipeline = nullptr;
    const void* pView = nullptr;
    const void* pTexture = nullptr;
    u8 isOn = 0;
    u8 reserved19[7] = {};
};
static_assert(sizeof(WetMaskInput) == 0x20);

agl::TextureSamplerData* AsSampler(void* pSampler) { return static_cast<agl::TextureSamplerData*>(pSampler); }

agl::DepthBufferEx& GetDepth(const ColorCopyEvent& event) {
    return event.pPipeline->pPassConfig->GetEntry(event.pView->viewSlot).depthBuffer;
}

const agl::UniformBlock& GetViewBlock(RmViewRecord& view) {
    RenderViewCamera& camera = *view.pCameras;
    camera.flags46a |= RenderViewCamera::Flag46a_Started;
    return camera.viewBlock;
}

const agl::UniformBlock& GetEnvBlock(RmViewRecord& view) {
    JobEnvBlock& env = *reinterpret_cast<JobPass&>(view).pEnvs;
    if (__atomic_fetch_or(&env.written, 1u, __ATOMIC_ACQ_REL) == 0) view.WriteEnvBlock(0);
    return env.block;
}

void* GetShadowTexture(RenderPipeline& pipeline, u32 viewSlot) {
    SunShadowModule& module = pipeline.shadowModule;
    return const_cast<void*>(static_cast<const void*>(
        module.pShadows[viewSlot < module.shadowCount ? viewSlot : 0].target.pSampledView));
}

/// The sun's static shadow texture, as what the light reads
void* GetLightTexture(RenderPipeline& pipeline) {
    constexpr usize kTexture = 0x480;
    static_assert(kTexture < sizeof(pipeline.shadowModule.staticShadowDraw));
    return pipeline.shadowModule.staticShadowDraw + kTexture;
}

/// The second projected shadow's texture (the first's when there is only one); null: it is off
const void* GetProjectionTexture(const RenderPipeline& pipeline) {
    constexpr usize kTexture = 0x1c0;
    const SunShadowModule& module = pipeline.shadowModule;
    const ProjectionShadow& shadow = module.pProjectionShadows[module.projectionShadowCount < 2 ? 0 : 1];
    return (shadow.enabled & 1) != 0 ? reinterpret_cast<const u8*>(&shadow) + kTexture : nullptr;
}

/// The texture of the view's light direction
void* GetDirectionTexture(const LightDirectionReceiver& receiver, u32 viewSlot) {
    constexpr usize kTexture = 0xe50;
    static_assert(kTexture < sizeof(LightDirectionRecord));
    return reinterpret_cast<u8*>(&receiver.pRecords[viewSlot < receiver.recordCount ? viewSlot : 0]) + kTexture;
}

void FlushBlock(const agl::UniformBlock& block) {
    constexpr u64 kCacheLine = 0x40;
    auto* pPool = const_cast<agl::detail::MemoryPool*>(block.GetMemoryPool());
    if (pPool == nullptr || (nvn::GetProcs().MemoryPoolGetFlags(pPool) & nvn::MemoryPoolFlags_CpuCached) == 0) return;
    const u64 offset = block.GetElementOffset(block.GetCurrentCopy(), 0);
    const u64 first = offset & ~(kCacheLine - 1);
    const u64 end = (offset + block.GetSize() + kCacheLine - 1) & ~(kCacheLine - 1);
    nvn::GetProcs().MemoryPoolFlushMappedRange(pPool, static_cast<s64>(first), end - first);
}

}  // namespace

void ColorCopyPass::DrawLights(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    RenderPipeline& pipeline = *event.pPipeline;
    const u32 viewSlot = view.viewSlot;
    lightEvent.Signal(holder);
    DrawVolumeFog(event);
    DrawExposure(event);
    if ((debugFlags & kDebugFog) != 0) DrawLightPrepass(event);
    DrawLocalShadows(event);
    void* pSource = pDepthSources->pViews[viewSlot < pDepthSources->viewCount ? viewSlot : 0].pSource;
    DrawReprojection(*pSampledViews, holder, viewSlot, *static_cast<agl::DepthBufferDraw*>(pSource));
    DrawSky(event);
    if (!pDispatchSource->IsOn()) calls.volume_fog_draw(pVolumeFog, &holder, &view, 1);

    const WetMaskInput wet = {&pipeline, &view, pWetInputs->pInputs[pWetInputs->count < 2 ? 0 : 1].texture, wetness > 0.0f};
    calls.pass_wet_mask(pTexturePart, &holder, viewSlot, &wet);
    ssaoEvent.Wait(holder);
    if (pipeline.shadowModule.pLightReceiver->flags == 1) DrawLighting(event);
    SetLitTextures(view);
    DrawFog(event);
    if (pOptional != nullptr) DrawShadingRates(event);
}

void ColorCopyPass::DrawVolumeFog(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    agl::DrawHolder compute;
    agl::BeginComputeList(compute, &holder, listOptions & ListOption_Compute, 0, kAnySortKey);
    lightEvent.Wait(compute);
    agl::DrawHolder& fogHolder = (listOptions & ListOption_Fog) != 0 ? compute : holder;
    const u32 index = view.viewSlot < pTexturePart->viewCount ? view.viewSlot : 0u;
    const void* pInput[3] = {event.pPipeline, &view, pTexturePart->pViews[index].inputB};
    engine::GetCalls().volume_fog_chain_record(pVolumeFog, &fogHolder, pInput);
    if ((view.viewFlags & RmViewRecord::ViewFlag_KeepTextures) == 0) {
        const bool isOn = pVolumeFog->isOn == 1;
        const void* pDefault = GetSystemTextures().pFog;
        SetTexture(view, kTexture_FogA, isOn ? pVolumeFog->textureA : pDefault);
        SetTexture(view, kTexture_FogB, isOn ? pVolumeFog->textureB : pDefault);
        SetTexture(view, kTexture_FogC, isOn ? pVolumeFog->textureC : pDefault);
        SetTexture(view, kTexture_FogD, isOn ? pVolumeFog->textureD : pDefault);
    }
    fogEvent.Signal(fogHolder);
}

void ColorCopyPass::DrawExposure(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    agl::DrawHolder compute;
    const u32 kind = (listOptions & ListOption_Compute) == 0 ? 0 : (listOptions & ListOption_OtherQueue) != 0 ? 2u : 1u;
    agl::BeginComputeList(compute, &holder, kind, 0, kAnySortKey);
    shadowEvent.Wait(compute);
    DrawExposureSums(event, compute);
    endEvent.Signal(compute);
    engine::GetCalls().frame_list_end_submit(&compute);
}

void ColorCopyPass::DrawExposureSums(const ColorCopyEvent& event, agl::DrawHolder& compute) {
    constexpr u32 kItemSumC = 1u << 17;
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    RenderPipeline& pipeline = *event.pPipeline;
    const u32 viewSlot = view.viewSlot;
    agl::DepthBufferEx& depth = GetDepth(event);

    const RenderQueue* pQueue = view.pQueues;
    if (pQueue != nullptr && pQueue->recordCount > 0 && (pQueue->presentMask & kItemSumC) != 0 && (pTexturePart->flags & 1) != 0) {
        const TexturePart::View& textures = pTexturePart->pViews[viewSlot < pTexturePart->viewCount ? viewSlot : 0];
        const auto shown = [](const void* pTexture) { return static_cast<const agl::RegisteredTextureData*>(pTexture); };
        const LightExposure::InputC input = {{shown(depth.quarterLinearDepth), shown(textures.pTextureA), shown(textures.pTextureB)}, &GetViewBlock(view)};
        LightExposure& sum = *GetObject<World>(engine::GetAddresses().pWorld).pEnvironment->pExposureSum;
        sum.SumC(UsesCompute(ListOption_SumC) ? compute : holder, input);
    }
    {
        const agl::UniformBlock& viewBlock = GetViewBlock(view);
        const LightExposure::InputB input = {AsSampler(depth.textureB + kTextureB), &viewBlock, &GetEnvBlock(view)};
        pExposure->SumB(UsesCompute(ListOption_SumB) ? compute : holder, input);
    }
    lightEvent.Wait(compute);

    agl::DrawHolder& lightHolder = UsesCompute(ListOption_SumA) ? compute : holder;
    const void* pLight = GetLightTexture(pipeline);
    {
        constexpr u32 kOwnLight = 1u << 0;
        const agl::UniformBlock& viewBlock = GetViewBlock(view);
        const void* pSunLight = (captureFlags & kOwnLight) != 0 ? pLight : GetSystemTextures().pLight;
        const LightExposure::InputA input = {AsSampler(depth.textureB + kTextureB),
                                             AsSampler(GetShadowTexture(pipeline, viewSlot)),
                                             AsSampler(const_cast<void*>(pSunLight)),
                                             AsSampler(const_cast<void*>(GetProjectionTexture(pipeline))),
                                             &viewBlock,
                                             &GetEnvBlock(view)};
        pExposure->SumA(lightHolder, input);
    }
    const agl::UniformBlock& viewBlock = GetViewBlock(view);
    const auto sampler = [](const void* pTexture) { return static_cast<agl::TextureSamplerData*>(const_cast<void*>(pTexture)); };
    const LocalShadowVisibilityInput input = {sampler(GetShadowTexture(pipeline, viewSlot)), sampler(pLight),
                                              sampler(GetProjectionTexture(pipeline)), &viewBlock, &GetEnvBlock(view)};
    reinterpret_cast<LocalShadowManager*>(pLocalShadows)->CountLightVisibility(lightHolder, input);
}

/// The light direction's texture is cleared to white, for a debug view
void ColorCopyPass::DrawLightPrepass(const ColorCopyEvent& event) {
    constexpr s32 kReducedDepth = 1;
    constexpr usize kTargetTexture = 8;   // after the target's table of virtual functions
    constexpr u32 kColor0 = 1;
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    auto& receiver = *static_cast<ReceiverWithMode*>(pFogPipeline->shadowModule.pLightReceiver);
    receiver.flags = 1;
    agl::DepthBufferEx& depth = GetDepth(event);
    u8* pTarget = receiver.depthKind == kReducedDepth ? depth.reducedTextureC : depth.textureC;
    const agl::record::ShownTexture& shown = AsShown(pTarget + kTargetTexture);
    receiver.AllocateTextures(holder, viewSlot, shown.GetWidth(), shown.GetHeight());

    void* pTexture = GetDirectionTexture(receiver, viewSlot);
    agl::record::LocalColorTarget target;
    target.SetTexture(pTexture);
    agl::record::LocalBuffer buffer;
    buffer.buffer.SetRenderTargetColor(0, &target.Get());
    buffer.SetSize(agl::record::GetSize(target.Get()));
    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) std::fill(std::begin(color), std::end(color), 1.0f);
    values.depth = 1.0f;
    buffer.Begin(holder, kColor0, kColor0, values);
    agl::record::PopTarget(holder);
    SetTexture(view, kTexture_LightDirection, pTexture);
}

void ColorCopyPass::DrawLocalShadows(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    auto& shadows = reinterpret_cast<LocalShadowManager&>(*pLocalShadows);
    shadows.DrawStaticMaps(holder, viewSlot);
    shadows.DrawUpdatableMaps(holder, viewSlot);
    const bool hasOwn = (pLocalShadows->flags & LocalShadows::Flag_OwnTexture) != 0;
    SetTexture(view, kTexture_LocalShadow, hasOwn ? pLocalShadows->texture : GetSystemTextures().pLight);
    const LocalShadowView& camera = pLocalShadowViews[viewSlot < localShadowViewCount ? viewSlot : 0];
    shadows.Draw(holder, view, *event.pPipeline, {static_cast<const LightCamera*>(camera.pCamera), camera.pProjection},
                 (debugFlags & kDebugFog) == 0);
    FlushBlock(reinterpret_cast<const agl::UniformBlock&>(static_cast<LightBlocks*>(pLayerDraw)->block));
}

void ColorCopyPass::DrawSky(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    /// A view's camera (its first part)
    struct Camera {
        u8 reserved000[0x60] = {};
        u8 inverseView[0xa8] = {};       // +0x060: matrices
        u8 viewMatrix[0xa0] = {};        // +0x108
        u8 projection[0x80] = {};        // +0x1a8
        f32 nearDistance = 0.0f;         // +0x228
        f32 farDistance = 0.0f;          // +0x22c
    };
    static_assert(NN_OFFSETOF(Camera, viewMatrix) == 0x108);
    static_assert(NN_OFFSETOF(Camera, projection) == 0x1a8);
    static_assert(NN_OFFSETOF(Camera, nearDistance) == 0x228);
    Camera& camera = reinterpret_cast<Camera&>(*view.pCameras);
    BeginView(holder, view);
    if ((pSky->flags & Sky::Flags_Drawn) == Sky::Flags_Drawn) {
        SkyCamera skyCamera;
        skyCamera.nearDistance = camera.nearDistance;
        skyCamera.farDistance = camera.farDistance;
        skyCamera.pProjection = reinterpret_cast<const nn::util::MatrixRowMajor4x4f*>(camera.projection);
        skyCamera.pView = reinterpret_cast<const nn::util::MatrixRowMajor4x3f*>(camera.viewMatrix);
        gsys::DrawSky(*pSky, holder, view.viewSlot, skyCamera, 1.0f, false);
    } else if (pSkyModel != nullptr) {
        calls.sky_model_draw(pSkyModelDraw, &holder, camera.inverseView, pSkyModel, 0);
    }
    scene::EndView(holder, view);
}

/// The value of the settings, of the first of the chain that has its own
f32 ColorCopyPass::GetShadowValue() const {
    constexpr usize kVtableHeader = 0x10;
    const engine::Addresses& addresses = engine::GetAddresses();
    const SettingsNode* pNode = pSettings->pNode;
    for (;;) {
        if ((pNode->flags & 1) != 0 || pNode->pParent == nullptr || pNode->pLink == nullptr || pNode->pLink->id != pNode->linkId ||
            pNode->pLink->pTarget == nullptr) {
            return pNode->value;
        }
        // (the class's type object is made at its first use; it is only its table of virtual functions)
        *static_cast<void**>(addresses.pSettingsType) = static_cast<u8*>(addresses.pSettingsTypeVtable) + kVtableHeader;
        void* pTarget = pNode->pLink->pTarget;
        const void* pNext = engine::GetCalls().settings_cast(engine::GetVirtual(pTarget, 0), pTarget, addresses.pSettingsType);
        if (pNext == nullptr) return pNode->value;
        pNode = static_cast<const SettingsNode*>(pNext);
    }
}

void ColorCopyPass::DrawLighting(const ColorCopyEvent& event) {
    constexpr u32 kOwnLights = 3;
    constexpr u32 kFlags8_Texture7 = 1u << 11;
    constexpr usize kTexture7 = 0x1e68 - 0x1850;
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    RenderPipeline& pipeline = *event.pPipeline;
    const u32 viewSlot = view.viewSlot;
    RenderPassConfigEntry& entry = pipeline.pPassConfig->GetEntry(viewSlot);
    agl::DepthBufferEx& depth = entry.depthBuffer;
    const bool isDebug = (debugFlags & kDebugFog) != 0;

    DeferredLighting::Input input;
    if ((pScreenSpaceShadow->flags & 1) != 0) {
        input.pTexture5 = &pScreenSpaceShadow->sampler;
        input.valueA = pScreenSpaceShadow->nearDistance;
        input.valueB = GetShadowValue();
    }
    if (pSsao != nullptr && pSsao->isOn == 1) input.pTexture6 = &pSsao->GetView(viewSlot).sampler;
    if ((entry.flags8 & kFlags8_Texture7) != 0) input.pTexture7 = AsSampler(depth.unk1850 + kTexture7);
    if (isDebug && pLightSwitch->isOff != 1) input.pLight = AsSampler(GetShadowTexture(pipeline, viewSlot));
    if (isDebug && (captureFlags & kOwnLights) != 0) {
        input.pReflection = AsSampler(GetLightTexture(pipeline));
        input.pReflectionB = AsSampler(pLocalShadows->reflection);
    }
    input.pTexture0 = AsSampler(depth.textureB + kTextureB);
    input.pTexture1 = AsSampler(depth.reducedTextureB + kTextureB);
    input.pUniform0 = &GetViewBlock(view);
    input.pUniform1 = &GetEnvBlock(view);
    input.pStorage0 = static_cast<const agl::UniformBlock*>(view.pBlocks538[0]);
    input.pStorage1 = static_cast<const agl::UniformBlock*>(view.pBlocks538[1]);
    input.pColor = &AsShown(static_cast<u8*>(GetDirectionTexture(*pipeline.shadowModule.pLightReceiver, viewSlot)));
    const bool isBlurred = (pLocalShadows->flags & LocalShadows::Flag_Blur) != 0;
    pLighting->flags = (pLighting->flags & ~DeferredLighting::Flag_Blur) | (isBlurred ? DeferredLighting::Flag_Blur : 0u);
    pLighting->Draw(holder, input);

    if (pSsao != nullptr) {
        SsaoView& textures = pSsao->GetView(viewSlot);
        agl::record::FreeTexture(textures.pWorkDepth);
        agl::record::FreeTexture(textures.pWorkA);
        agl::record::FreeTexture(textures.pWorkB);
    }
    agl::record::FreeTexture(pScreenSpaceShadow->pTexture);
    if (pSsao != nullptr) agl::record::FreeTexture(pSsao->GetView(viewSlot).pTexture);
}

void ColorCopyPass::SetLitTextures(RmViewRecord& view) {
    constexpr s32 kPass = 0x1e;
    TexturePart::View& textures = pTexturePart->pViews[view.viewSlot < pTexturePart->viewCount ? view.viewSlot : 0u];
    ShowMeanwhile(view, kTexture_Surfaces, pMiddle->texture);
    ShowMeanwhile(view, kTexture_PartOutput, textures.output);
    ShowMeanwhile(view, kTexture_PartB, textures.inputB);
    reinterpret_cast<agl::SystemTextureTable&>(view).Write(kPass);
}

void ColorCopyPass::DrawFog(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    RenderPassConfig& config = *event.pPipeline->pPassConfig;
    calls.pass_fog_prepass_depth(pDispatchSource, &holder, viewSlot, &view, &config);
    if (pDispatchSource->IsOn()) {
        SetTexture(view, kTexture_FogDepth, pDispatchSource->GetView(viewSlot).samplerB);
    } else if (const void* pDefault = GetSystemTextures().pFluid) {
        SetTexture(view, kTexture_FogDepth, pDefault);
    }
    if (pViewTextures != nullptr) {
        calls.pass_skin_shading(pViewTextures, &holder, &view, &config);
        SetTexture(view, kTexture_Skin, pViewTextures->pViews[viewSlot < pViewTextures->viewCount ? viewSlot : 0].sampler);
    }
    calls.pass_fog_half_depth(pDispatchSource, &holder, viewSlot, &view, &config);
    fogEvent.Wait(holder);
    SetShadingRatePalettes(holder);
    calls.pass_reduce_prepass(pDispatchSource, &holder, viewSlot, &view, &config);
    calls.pass_fog_water(pDispatchSource, &holder, viewSlot, &view, &config);
    if (!pDispatchSource->IsOn()) return;
    if (const void* pDefault = GetSystemTextures().pFog) {
        SetTexture(view, kTexture_FogA, pDefault);
        SetTexture(view, kTexture_FogB, pDefault);
    }
}

void ColorCopyPass::DrawShadingRates(const ColorCopyEvent& event) {
    constexpr u32 kSurfaceBit = 4;
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    const agl::record::ShownTexture& shown = AsShown(GetDepth(event).linearDepth);
    AllocateShadingRateImage(*pOptional, holder, shown.GetWidth(), shown.GetHeight(), viewSlot);
    const void* pDefault = GetSystemTextures().pFluid;
    const void* pTextureB = pDefault;
    const void* pTextureD = pDefault;
    if (pDispatchSource->IsOn()) {
        const SceneDispatchSource::View& textures = pDispatchSource->GetView(viewSlot);
        pTextureB = textures.samplerB;
        if (textures.pTextureC != nullptr) pTextureD = textures.samplerD;
    }
    DrawShadingRateImage(*pOptional, holder, view, *event.pPipeline->pPassConfig, pTextureB, pTextureD, (pMiddle->flags >> kSurfaceBit & 1) != 0);
    calls.shading_rate_finish(pOptional, &holder, viewSlot);
    calls.shading_rate_set(pOptional, &holder, viewSlot, 1);
}

void ColorCopyPass::DrawCubeExposure(const ColorCopyEvent& event, agl::DrawHolder& compute) {
    constexpr u32 kMode_Graphics = 0;
    constexpr u32 kMode_Compute = 1;
    agl::DrawHolder& holder = *event.pHolder;
    agl::DrawHolder& target = (listOptions & ListOption_CubeExposure) != 0 ? compute : holder;
    const auto setMode = [&](u32 mode) {
        if (target.jobKind != 0) return;
        nvn::GetProcs().CommandBufferSetRecordingMode(holder.GetCommands(), mode);
        holder.recordingMode = static_cast<u8>(mode);
    };
    setMode(kMode_Compute);
    event1328.Wait(target);
    LightExposure::InputB input;
    const auto& cube = *static_cast<const agl::env::CubeProbeCopy*>(pCubeMaps);
    if ((cube.flags & agl::env::CubeCopyFlag::kEnabled) != 0) {
        input.pDepth = AsSampler(const_cast<void*>(static_cast<const void*>(cube.pTexture)));
    } else if (const agl::env::CubeManager* pManager = event.pPipeline->pProbes) {
        const SystemTextures& textures = GetSystemTextures();
        const bool isSecond = (pManager->pool.mode & agl::env::CubeUnitPool::Mode_SecondSlot22) != 0;
        input.pDepth = AsSampler(const_cast<void*>(isSecond ? textures.pCubeB : textures.pCubeA));
    }
    input.pViewBlock = &GetViewBlock(*event.pView);
    input.pEnvBlock = &GetEnvBlock(*event.pView);
    pExposure->AddCube(target, input);
    setMode(kMode_Graphics);
}

}  // namespace gsys
