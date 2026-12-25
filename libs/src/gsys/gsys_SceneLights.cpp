#include <algorithm>
#include <cstring>
#include <iterator>

#include "agl/agl_ComputeList.h"
#include "agl/agl_LocalTargets.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_EnvLightGather.h"
#include "gsys/gsys_NoiseTexture.h"
#include "gsys/gsys_Reprojection.h"
#include "gsys/gsys_ShadingRateImage.h"
#include "gsys/gsys_JobRecord.h"
#include "agl/agl_CubeMap.h"
#include "agl/agl_Parameter.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SkinShading.h"
#include "gsys/gsys_VolumeFogDraw.h"
#include "gsys/gsys_SkyTables.h"
#include "gsys/gsys_WetMask.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_BitUtil.h"

// The scene's passes of Phase_Lights (pass_scene_pipeline)

namespace gsys {

using namespace scene;

namespace {

constexpr usize kTextureB = 0xf8;   // the second texture of the pairs in the depth buffer

agl::TextureSamplerData* AsSampler(void* pSampler) { return static_cast<agl::TextureSamplerData*>(pSampler); }

agl::DepthBufferEx& GetDepth(const ColorCopyEvent& event) {
    return event.pPipeline->pPassConfig->GetEntry(event.pView->viewSlot).depthBuffer;
}

const agl::UniformBlock& GetViewBlock(RmViewRecord& view) {
    RenderViewCamera& camera = *view.pCameras;
    camera.flags = camera.flags | agl::ViewCameraFlag::Used;
    return camera.viewBlock;
}

const agl::UniformBlock& GetEnvBlock(RmViewRecord& view) {
    EnvUniformBlock& env = view.envBlocks[0];
    if (__atomic_fetch_or(&env.writeClaimed, 1u, __ATOMIC_ACQ_REL) == 0) view.WriteEnvBlock(0);
    return env.block;
}

void* GetShadowTexture(RenderPipeline& pipeline, u32 viewSlot) {
    SunShadowModule& module = pipeline.shadowModule;
    return const_cast<void*>(static_cast<const void*>(
        module.pShadows[viewSlot < module.shadowCount ? viewSlot : 0].target.pSampledView));
}

/// The sun's static shadow texture, as what the light reads
void* GetLightTexture(RenderPipeline& pipeline) {
    return &pipeline.shadowModule.staticShadowDraw.sampler;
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
    agl::detail::MemoryPool* pPool = block.GetMemoryPool();
    if (pPool == nullptr || !NN_UTIL_HAS_ANY(nn::gfx::MemoryPool::GetFlags(pPool->GetNvnMemoryPool()), nn::gfx::NvnMemoryPoolFlags::CpuCached)) return;
    const u64 offset = block.GetElementOffset(block.GetCurrentCopy(), 0);
    const u64 first = nn::util::AlignDown(offset, kCacheLine);
    const u64 end = nn::util::AlignUp(offset + block.GetSize(), kCacheLine);
    nn::gfx::MemoryPool::FlushMappedRange(pPool->GetNvnMemoryPool(), static_cast<s64>(first), end - first);
}

}  // namespace

void ColorCopyPass::DrawLights(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    RenderPipeline& pipeline = *event.pPipeline;
    const u32 viewSlot = view.viewSlot;
    lightEvent.Signal(holder);
    DrawVolumeFog(event);
    DrawExposure(event);
    if (NN_UTIL_HAS_ANY(debugFlags, ColorCopyDebugFlag::DebugFog)) DrawLightPrepass(event);
    DrawLocalShadows(event);
    void* pSource = pDepthSources->pViews[viewSlot < pDepthSources->viewCount ? viewSlot : 0].pSource;
    DrawReprojection(*pSampledViews, holder, viewSlot, *static_cast<agl::DepthBufferDraw*>(pSource));
    DrawSky(event);
    if (!pDispatchSource->IsOn()) pVolumeFog->Draw(holder, view, VolumeFogComposite::Color);

    WetMask::Input wet;
    wet.pPipeline = &pipeline;
    wet.pView = &view;
    wet.pTexture = &pNoises->entries.get(NoiseTextureSet::Cellular).sampler;
    wet.hasSecondDraw = wetness > 0.0f;
    reinterpret_cast<WetMask*>(pTexturePart)->Draw(holder, viewSlot, wet);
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
    agl::BeginComputeList(compute, &holder, static_cast<u32>(listOptions & ColorCopyListOption::Compute), 0,
                          kAnySortKey);
    lightEvent.Wait(compute);
    agl::DrawHolder& fogHolder = NN_UTIL_HAS_ANY(listOptions, ColorCopyListOption::Fog) ? compute : holder;
    const u32 index = view.viewSlot < pTexturePart->viewCount ? view.viewSlot : 0u;
    DrawVolumeFogVolumes(*pVolumeFog, fogHolder, {event.pPipeline, &view, &pTexturePart->pViews[index].inputB});
    if ((view.viewFlags & RmViewRecord::ViewFlag_KeepTextures) == 0) {
        const bool isOn = pVolumeFog->enabled == 1;
        const void* pDefault = agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black3D);
        SetTexture(view, kTexture_FogA, isOn ? &pVolumeFog->textureA : pDefault);
        SetTexture(view, kTexture_FogB, isOn ? &pVolumeFog->textureB : pDefault);
        SetTexture(view, kTexture_FogC, isOn ? &pVolumeFog->textureC : pDefault);
        SetTexture(view, kTexture_FogD, isOn ? &pVolumeFog->textureD : pDefault);
    }
    fogEvent.Signal(fogHolder);
}

void ColorCopyPass::DrawExposure(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    agl::DrawHolder compute;
    const u32 kind = !NN_UTIL_HAS_ANY(listOptions, ColorCopyListOption::Compute) ? 0
        : NN_UTIL_HAS_ANY(listOptions, ColorCopyListOption::OtherQueue) ? 2u : 1u;
    agl::BeginComputeList(compute, &holder, kind, 0, kAnySortKey);
    shadowEvent.Wait(compute);
    DrawExposureSums(event, compute);
    endEvent.Signal(compute);
    agl::EndComputeList(compute);
}

void ColorCopyPass::DrawExposureSums(const ColorCopyEvent& event, agl::DrawHolder& compute) {
    constexpr u32 kItemSumC = 1u << 17;
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    RenderPipeline& pipeline = *event.pPipeline;
    const u32 viewSlot = view.viewSlot;
    agl::DepthBufferEx& depth = GetDepth(event);

    const RenderQueue* pQueue = view.pQueues;
    if (pQueue != nullptr && pQueue->recordCount > 0 && (pQueue->presentMask & kItemSumC) != 0 && (pTexturePart->flags & 1) != 0) {
        const TexturePart::View& textures = pTexturePart->pViews[viewSlot < pTexturePart->viewCount ? viewSlot : 0];
        const auto shown = [](const void* pTexture) { return static_cast<const agl::TextureData*>(pTexture); };
        const SceneShadingAnalyzer::InputC input = {{&depth.quarterRawDepth, shown(textures.pTextureA), shown(textures.pTextureB)}, &GetViewBlock(view)};
        SceneShadingAnalyzer& sum = *s_pEnvPlayer->pScene->pShadingAnalyzer;
        sum.SumC(UsesCompute(ColorCopyListOption::SumC) ? compute : holder, input);
    }
    {
        const agl::UniformBlock& viewBlock = GetViewBlock(view);
        const SceneShadingAnalyzer::InputB input = {&depth.linearDepth[1], &viewBlock, &GetEnvBlock(view)};
        pExposure->SumB(UsesCompute(ColorCopyListOption::SumB) ? compute : holder, input);
    }
    lightEvent.Wait(compute);

    agl::DrawHolder& lightHolder = UsesCompute(ColorCopyListOption::SumA) ? compute : holder;
    const void* pLight = GetLightTexture(pipeline);
    {
        const agl::UniformBlock& viewBlock = GetViewBlock(view);
        const void* pSunLight = NN_UTIL_HAS_ANY(captureFlags, ColorCopyCaptureFlag::OwnLight) ? pLight : agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::White2D);
        const SceneShadingAnalyzer::InputA input = {&depth.linearDepth[1],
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
    constexpr usize kTargetTexture = 8;   // after the target's table of virtual functions
    constexpr u32 kColor0 = 1;
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    auto& receiver = *static_cast<ReceiverWithMode*>(pFogPipeline->shadowModule.pLightReceiver);
    receiver.flags = 1;
    agl::DepthBufferEx& depth = GetDepth(event);
    agl::RenderTargetDepth& depthTarget = receiver.resolutionMode == ShadowPrepassResolution::Half ? depth.reducedDepthTarget : depth.depthTarget;
    const agl::record::ShownTexture& shown = AsShown(&depthTarget.texture);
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
    const bool hasOwn = NN_UTIL_HAS_ANY(pLocalShadows->flags, LocalShadowsFlag::OwnTexture);
    SetTexture(view, kTexture_LocalShadow, hasOwn ? pLocalShadows->texture : static_cast<const void*>(agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::White2D)));
    const LocalShadowView& camera = pLocalShadowViews[viewSlot < localShadowViewCount ? viewSlot : 0];
    shadows.Draw(holder, view, *event.pPipeline, {static_cast<const LightCamera*>(camera.pCamera), camera.pProjection},
                 !NN_UTIL_HAS_ANY(debugFlags, ColorCopyDebugFlag::DebugFog));
    FlushBlock(reinterpret_cast<const agl::UniformBlock&>(pLights->elementBlock));
}

void ColorCopyPass::DrawSecondPhase(const ColorCopyEvent& event) {
    RmViewRecord& view = *event.pView;
    if (event.phase == Phase_Lights) {
        agl::DrawHolder& holder = *event.pHolder;
        RenderPipeline& pipeline = *event.pPipeline;
        const u8 viewSlot = view.viewSlot;
        RenderPassConfig& config = *pipeline.pPassConfig;
        const SecondLocalShadowView& camera = pSecondLocalShadowViews[viewSlot < secondLocalShadowViewCount ? viewSlot : 0u];
        pSecondLocalShadows->Draw(holder, view, pipeline, {static_cast<const LightCamera*>(camera.pCamera), camera.pProjection}, false);
        FlushBlock(reinterpret_cast<const agl::UniformBlock&>(pSecondLights->elementBlock));
        pFogSource->DrawHalfDepth(holder, viewSlot, view, config);
        pFogSource->DrawReducePrepass(holder, viewSlot, view, config);
        return;
    }
    if (event.phase != Phase_Shadows) return;
    // (the system's default of the water surface's simulation)
    if (const void* pDefault = agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black2D)) SetTexture(view, kTexture_Surfaces, pDefault);
}

void ColorCopyPass::DrawSky(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    /// A view's camera (its first part)
    const agl::ViewCamera& camera = *view.pCameras;
    BeginView(holder, view);
    if (NN_UTIL_HAS_ALL(pSky->flags, Sky::Flags_Drawn)) {
        SkyCamera skyCamera;
        skyCamera.nearDistance = camera.frustum.nearZ;
        skyCamera.farDistance = camera.frustum.farZ;
        skyCamera.pProjection = &camera.frustum.projection;
        skyCamera.pView = &camera.frustum.view;
        gsys::DrawSky(*pSky, holder, view.viewSlot, skyCamera, 1.0f, false);
    } else if (pSkyModel != nullptr) {
        DrawSkyModel(*static_cast<const SkyModelDraw*>(pSkyModelDraw), holder, camera.frustum, *static_cast<const SkyModel*>(pSkyModel), 0);
    }
    scene::EndView(holder, view);
}

/// The value of the settings, of the first of the chain that has its own
f32 ColorCopyPass::GetShadowValue() const {
    const SettingsNode* pNode = pSettings->pNode;
    for (;;) {
        if ((pNode->flags & 1) != 0 || pNode->pParent == nullptr || pNode->pLink == nullptr || pNode->pLink->id != pNode->linkId ||
            pNode->pLink->pTarget == nullptr) {
            return pNode->value;
        }
        const void* pNext = agl::utl::ParameterObjHeader::Of(pNode->pLink->pTarget)
                                .Cast(engine::MakeTypeObject(engine::pSettingsType, engine::pSettingsTypeVtable));
        if (pNext == nullptr) return pNode->value;
        pNode = static_cast<const SettingsNode*>(pNext);
    }
}

void ColorCopyPass::DrawLighting(const ColorCopyEvent& event) {
    constexpr usize kTexture7 = 0x1e68 - 0x1850;
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    RenderPipeline& pipeline = *event.pPipeline;
    const u32 viewSlot = view.viewSlot;
    RenderPassConfigEntry& entry = pipeline.pPassConfig->GetEntry(viewSlot);
    agl::DepthBufferEx& depth = entry.depthBuffer;
    const bool isDebug = NN_UTIL_HAS_ANY(debugFlags, ColorCopyDebugFlag::DebugFog);

    DeferredLighting::Input input;
    if (NN_UTIL_HAS_ANY(pScreenSpaceShadow->flags, ScreenSpaceShadowFlag::Enabled)) {
        input.pTexture5 = &pScreenSpaceShadow->sampler;
        input.valueA = pScreenSpaceShadow->nearDistance;
        input.valueB = GetShadowValue();
    }
    if (pSsao != nullptr && pSsao->isOn == 1) input.pTexture6 = &pSsao->GetView(viewSlot).sampler;
    if (NN_UTIL_HAS_ANY(entry.flags8, DepthSizeFlag::EdgeAdjust)) input.pTexture7 = AsSampler(depth.quarterLinearDepth + kTexture7);
    if (isDebug && pLightSwitch->isOff != 1) input.pLight = AsSampler(GetShadowTexture(pipeline, viewSlot));
    if (isDebug && NN_UTIL_HAS_ANY(captureFlags, ColorCopyCaptureFlag::OwnLights)) {
        input.pReflection = AsSampler(GetLightTexture(pipeline));
        input.pReflectionB = AsSampler(pLocalShadows->reflection);
    }
    input.pTexture0 = &depth.linearDepth[1];
    input.pTexture1 = &depth.reducedLinearDepth[1];
    input.pUniform0 = &GetViewBlock(view);
    input.pUniform1 = &GetEnvBlock(view);
    input.pStorage0 = static_cast<const agl::UniformBlock*>(view.pBlocks538[0]);
    input.pStorage1 = static_cast<const agl::UniformBlock*>(view.pBlocks538[1]);
    input.pColor = &AsShown(static_cast<u8*>(GetDirectionTexture(*pipeline.shadowModule.pLightReceiver, viewSlot)));
    const bool isBlurred = NN_UTIL_HAS_ANY(pLocalShadows->flags, LocalShadowsFlag::Blur);
    pLighting->flags = (pLighting->flags & ~DeferredLightingFlag::Blur) | (isBlurred ? DeferredLightingFlag::Blur
                                                                           : DeferredLightingFlag::None);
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
    ShowMeanwhile(view, kTexture_Surfaces, &pMiddle->texture);
    ShowMeanwhile(view, kTexture_PartOutput, &textures.output);
    ShowMeanwhile(view, kTexture_PartB, &textures.inputB);
    view.WriteTextureTable(kPass);
}

void ColorCopyPass::DrawFog(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    RenderPassConfig& config = *event.pPipeline->pPassConfig;
    pDispatchSource->DrawWaterDepth(holder, viewSlot, view, config);
    if (pDispatchSource->IsOn()) {
        SetTexture(view, kTexture_FogDepth, &pDispatchSource->GetView(viewSlot).samplerB);
    } else if (const void* pDefault = agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black2D)) {
        SetTexture(view, kTexture_FogDepth, pDefault);
    }
    if (pViewTextures != nullptr) {
        reinterpret_cast<SkinShading*>(pViewTextures)->Draw(holder, view, config);
        SetTexture(view, kTexture_Skin, pViewTextures->pViews[viewSlot < pViewTextures->viewCount ? viewSlot : 0].sampler);
    }
    pDispatchSource->DrawHalfDepth(holder, viewSlot, view, config);
    fogEvent.Wait(holder);
    SetShadingRatePalettes(holder);
    pDispatchSource->DrawReducePrepass(holder, viewSlot, view, config);
    pDispatchSource->DrawWaterFog(holder, viewSlot, view, config);
    if (!pDispatchSource->IsOn()) return;
    if (const void* pDefault = agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black3D)) {
        SetTexture(view, kTexture_FogA, pDefault);
        SetTexture(view, kTexture_FogB, pDefault);
    }
}

void ColorCopyPass::DrawShadingRates(const ColorCopyEvent& event) {
    constexpr u32 kSurfaceBit = 4;
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    const agl::record::ShownTexture& shown = AsShown(&GetDepth(event).rawDepth);
    AllocateShadingRateImage(*pOptional, holder, shown.GetWidth(), shown.GetHeight(), viewSlot);
    const void* pDefault = agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black2D);
    const void* pTextureB = pDefault;
    const void* pTextureD = pDefault;
    if (pDispatchSource->IsOn()) {
        const SceneDispatchSource::View& textures = pDispatchSource->GetView(viewSlot);
        pTextureB = &textures.samplerB;
        if (textures.pTextureC != nullptr) pTextureD = &textures.samplerD;
    }
    DrawShadingRateImage(*pOptional, holder, view, *event.pPipeline->pPassConfig, pTextureB, pTextureD, (pMiddle->flags >> kSurfaceBit & 1) != 0);
    FinishShadingRateImage(*pOptional, holder, viewSlot);
    BindShadingRates(*pOptional, holder, viewSlot, true);
}

void ColorCopyPass::DrawCubeExposure(const ColorCopyEvent& event, agl::DrawHolder& compute) {
    constexpr u32 kMode_Graphics = 0;
    constexpr u32 kMode_Compute = 1;
    agl::DrawHolder& holder = *event.pHolder;
    agl::DrawHolder& target = NN_UTIL_HAS_ANY(listOptions, ColorCopyListOption::CubeExposure) ? compute : holder;
    const auto setMode = [&](u32 mode) {
        if (target.jobKind != 0) return;
        nn::gfx::CommandBuffer(holder.GetCommands()).SetRecordingMode(mode);
        holder.recordingMode = static_cast<u8>(mode);
    };
    setMode(kMode_Compute);
    event1328.Wait(target);
    SceneShadingAnalyzer::InputB input;
    const auto& cube = *static_cast<const agl::env::CubeProbeCopy*>(pCubeMaps);
    if ((cube.flags & agl::env::CubeCopyFlag::kEnabled) != 0) {
        input.pDepth = AsSampler(const_cast<void*>(static_cast<const void*>(cube.pTexture)));
    } else if (const agl::env::CubeManager* pManager = event.pPipeline->pProbes) {
        const agl::PrimitiveTextures& textures = *agl::s_pPrimitiveTextures;
        const bool isSecond = (pManager->pool.mode & agl::env::CubeUnitPool::Mode_Array) != 0;
        input.pDepth = isSecond ? textures.Get(agl::PrimitiveTexture::BlackCubeArray) : textures.Get(agl::PrimitiveTexture::BlackCube);
    }
    input.pViewBlock = &GetViewBlock(*event.pView);
    input.pEnvBlock = &GetEnvBlock(*event.pView);
    pExposure->AddCube(target, input);
    setMode(kMode_Graphics);
}

}  // namespace gsys
