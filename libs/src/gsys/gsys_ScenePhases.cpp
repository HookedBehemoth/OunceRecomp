#include "agl/agl_ComputeList.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_GameLayer3D.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_FluidSim.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_SurfaceVfx.h"
#include "gsys/gsys_Water.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_MapFrame.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_Snapshot.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_CommandBuffer.h"

// The scene's passes at the points of the 3D layer's step 1 (pass_scene_pipeline; Phase_Lights: gsys_SceneLights.cpp)

namespace gsys {

using namespace scene;

bool ColorCopyPass::DrawScenePhase(const ColorCopyEvent& event) {
    if (event.kind == ColorCopyEvent::Kind_View) {
        DrawPhase(event);
    } else if (event.kind == ColorCopyEvent::Kind_Second) {
        DrawSecondPhase(event);
    }
    return true;
}

void ColorCopyPass::DrawPhase(const ColorCopyEvent& event) {
    switch (event.phase) {
        case Phase_Start: return DrawStart(event);
        case Phase_SunOcclusion: return pSunOcclusion->Clear(*event.pHolder);
        case Phase_Shadows: return DrawShadows(event);
        case Phase_Lights: return DrawLights(event);
        case Phase_AfterOpaque: return DrawAfterOpaque(event);
        default: return;
    }
}

void ColorCopyPass::DrawStart(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    pMapFrame->Update(holder);
    pTexturePart->DrawDepthProbes(holder, viewSlot, view);
    depthProbesEvent.Signal(holder);

    const agl::UniformBlock* pBlock = view.pBlocks538[1];
    if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) != 0) {
        pLast->Draw(holder, *event.pPipeline, view);
    }
    view.pBlocks538[1] = pBlock != nullptr ? pBlock : agl::GetRenderManager().pDefaultBlock;

    pWater->DrawEffects(holder, viewSlot, view);
    waterEvent.Signal(holder);
    DrawFluidEffects(reinterpret_cast<EnvFluid&>(*pFluid), holder, view);
    fluidEvent.Signal(holder);
    {
        agl::DrawHolder compute;
        agl::BeginComputeList(compute, &holder, static_cast<u32>(listOptions & ColorCopyListOption::Compute), 0,
                              kAnySortKey);
        depthProbesEvent.Wait(compute);
        DrawStartCompute(event, compute);
    }
    if (NN_UTIL_HAS_ANY(debugFlags, ColorCopyDebugFlag::DebugFog)) pFogPipeline->shadowModule.pLightReceiver->flags = 0;
}

void ColorCopyPass::DrawStartCompute(const ColorCopyEvent& event, agl::DrawHolder& compute) {
    constexpr u8 kVfxOn = 3;
    constexpr u32 kVfxFirst = 2;
    constexpr u32 kVfxSecond = 1;
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const bool hasVfx = (view.vfxFlags & kVfxOn) == kVfxOn && (view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) != 0;
    if (!hasVfx) {
        vfxEvent.Signal(compute);
        waterEvent.Wait(compute);
        pWater->Update(compute, view);
        DrawCubeExposure(event, compute);
        Cull(holder, compute, view);
        DrawFluid(holder, compute, view);
        SetFluidTexture(view);
        return;
    }
    agl::DrawHolder& vfxHolder = UsesCompute(ColorCopyListOption::Vfx) ? compute : holder;
    RenderPassConfig& config = *event.pPipeline->pPassConfig;
    s_pVfxManager->DispatchCompute(vfxHolder, view, config, kVfxFirst);
    vfxEvent.Signal(compute);
    waterEvent.Wait(compute);
    pWater->Update(compute, view);
    DrawCubeExposure(event, compute);

    Cull(holder, compute, view);
    DrawFluid(holder, compute, view);
    SetFluidTexture(view);
    agl::DrawHolder& lastHolder = UsesCompute(ColorCopyListOption::Vfx) ? compute : holder;
    s_pVfxManager->DispatchCompute(lastHolder, view, config, kVfxSecond);
}

void ColorCopyPass::Cull(agl::DrawHolder& holder, agl::DrawHolder& compute, RmViewRecord& view) {
    TexturePart::View& textures = pTexturePart->pViews[view.viewSlot < pTexturePart->viewCount ? view.viewSlot : 0u];
    GpuCull::Input input;
    input.pTextureA = &textures.input;
    input.pTextureB = &textures.inputB;
    input.pView = &view;
    pCull->Dispatch(NN_UTIL_HAS_ANY(listOptions, ColorCopyListOption::Cull) ? compute : holder, input);
}

void ColorCopyPass::SetFluidTexture(RmViewRecord& view) const {
    if (pFluid->isOn == 1) {
        SetTexture(view, kTexture_Fluid, pFluid->pViews[view.viewSlot < pFluid->viewCount ? view.viewSlot : 0u].texture);
    } else if (const void* pDefault = agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black2D)) {
        SetTexture(view, kTexture_Fluid, pDefault);
    }
}

void ColorCopyPass::DrawFluid(agl::DrawHolder& holder, agl::DrawHolder& compute, RmViewRecord& view) {
    Fluid& fluid = *pFluid;
    const bool isPending = NN_UTIL_HAS_ANY(fluid.flags, ColorCopyFluidFlag::Pending);
    if (!NN_UTIL_HAS_ANY(fluid.flags, ColorCopyFluidFlag::Own)) {
        if (!isPending || (fluid.isOn & 1) == 0) return;
        fluid.flags = fluid.flags & ~(ColorCopyFluidFlag::Own | ColorCopyFluidFlag::Pending);
        SimulateFluid(reinterpret_cast<EnvFluid&>(fluid), holder, view);
        return;
    }
    agl::DrawHolder& target = NN_UTIL_HAS_ANY(listOptions, ColorCopyListOption::Fluid) ? compute : holder;
    fluidEvent.Wait(target);
    if (fluid.isOn != 1 || !isPending) return;
    fluid.flags = fluid.flags & ~ColorCopyFluidFlag::Pending;
    SimulateFluid(reinterpret_cast<EnvFluid&>(fluid), target, view);
}

void ColorCopyPass::DrawShadows(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    shadowEvent.Signal(holder);
    if (event.pPipeline->pDeferredOptions->zPrePass == 1 && (view.flags54dc & RmViewRecord::Flag54dc_ZPrePass) != 0) {
        DrawShadowCompute(event);
    }
    reinterpret_cast<WaterVolumeObject*>(pMiddle)->Draw(holder, view.viewSlot, view, *event.pPipeline->pPassConfig);
    surfaceEvent.Wait(holder);
}

void ColorCopyPass::DrawShadowCompute(const ColorCopyEvent& event) {
    constexpr u64 kQuarterDepth = 1u << 27;
    constexpr usize kReducedB = 0xf8;     // the second of the textures at reducedTextureB
    constexpr usize kQuarter = 0xf8;
    agl::DrawHolder& holder = *event.pHolder;
    const u32 viewSlot = event.pView->viewSlot;
    agl::DepthBufferEx& depth = event.pPipeline->pPassConfig->GetEntry(viewSlot).depthBuffer;
    const bool shadowInCompute = UsesCompute(ColorCopyListOption::ScreenSpaceShadow);
    const bool ssaoInCompute = UsesCompute(ColorCopyListOption::Ssao);

    agl::DrawHolder compute;
    agl::BeginComputeList(compute, &holder, shadowInCompute || ssaoInCompute ? 1u : 0u, 0, kAnySortKey);
    shadowEvent.Wait(compute);

    agl::TextureSamplerData* pTexture = GetPrepassResolution(*event.pPipeline) == ShadowPrepassResolution::Half ? &depth.reducedRawDepth : &depth.rawDepth;
    const agl::record::ShownTexture& shown = AsShown(pTexture);
    pScreenSpaceShadow->AllocateTexture(holder, shown.GetWidth(), shown.GetHeight());
    pScreenSpaceShadow->Dispatch(shadowInCompute ? compute : holder, pTexture);

    if (pSsao != nullptr) {
        agl::DrawHolder& ssaoHolder = ssaoInCompute ? compute : holder;
        agl::TextureSamplerData* pReduced = &depth.reducedLinearDepth[1];
        const agl::record::ShownTexture& reduced = AsShown(pReduced);
        pSsao->AllocateTexture(holder, reduced.GetWidth(), reduced.GetHeight(), viewSlot);
        pSsao->AllocateWork(holder, reduced.GetWidth(), reduced.GetHeight(), viewSlot);
        agl::TextureSamplerData* pSource = (switches & kQuarterDepth) != 0 ? &depth.quarterLinearDepth[1] : pReduced;
        pSsao->Dispatch(ssaoHolder, AsShown(pSource), viewSlot);
        ssaoEvent.Signal(ssaoHolder);
    }
    agl::EndComputeList(compute);
}

void ColorCopyPass::FreeViewTextures(u32 viewSlot) {
    if (pViewTextures != nullptr) {
        agl::record::FreeTexture(pViewTextures->pViews[viewSlot < pViewTextures->viewCount ? viewSlot : 0].pTexture);
    }
    if (pOptional != nullptr && (pOptional->isOn & 1) == 0) {
        agl::record::FreeTexture(pOptional->pViews[viewSlot < pOptional->viewCount ? viewSlot : 0].pTexture);
    }
}

/// Whole rates for every viewport, then the ones of the part
void ColorCopyPass::SetShadingRates(agl::DrawHolder& holder) {
    if (pOptional == nullptr || pOptional->hasShadingRates != 1) return;
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    cmd.BindShadingRateImage(nullptr, 0);
    for (s32 i = 0; i < pOptional->rateCount; ++i) {
        cmd.ShadingRateImagePalette(static_cast<u32>(i), 0, nullptr);
    }
    SetShadingRatePalettes(holder);
}

void ColorCopyPass::SetShadingRatePalettes(agl::DrawHolder& holder) {
    constexpr u32 kRateCount = 0x10;
    if (pOptional == nullptr || pOptional->hasShadingRates != 1) return;
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    for (s32 i = 0; i < pOptional->rateCount; ++i) {
        cmd.ShadingRateImagePalette(static_cast<u32>(i), kRateCount, &pOptional->pRates[i]);
    }
}

void ColorCopyPass::SetFogTextures(RmViewRecord& view) {
    if (!pDispatchSource->IsOn()) return;
    const void* pDefault = agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black3D);
    const bool isOn = pVolumeFog->enabled == 1;
    if (const void* pTexture = isOn ? &pVolumeFog->textureA : pDefault) SetTexture(view, kTexture_FogA, pTexture);
    if (const void* pTexture = (pVolumeFog->enabled & 1) != 0 ? &pVolumeFog->textureB : pDefault) SetTexture(view, kTexture_FogB, pTexture);
}

void ColorCopyPass::DrawAfterOpaque(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    RenderPassConfig& config = *event.pPipeline->pPassConfig;
    const u32 viewSlot = view.viewSlot;
    FreeViewTextures(viewSlot);
    SetShadingRates(holder);
    BeginView(holder, view);
    pStars->Draw(holder, view);
    scene::EndView(holder, view);

    SetFogTextures(view);
    if (pDispatch != nullptr) {
        Barrier(holder, kShaderBarrier);
        pDispatch->Dispatch(holder, config);
    }
    const agl::record::ShownTexture& target = agl::record::GetShown(*view.pViewport->GetRenderTargetColor(0));
    if (target.memory.pPool != nullptr) Barrier(holder, kTargetBarrier);
    BeginView(holder, view);
    pDispatchSource->Draw(holder, viewSlot, view);
    scene::EndView(holder, view);

    pSampledViews->DrawFirst(holder, viewSlot, config.GetEntry(viewSlot).blurTextureA);
    if ((view.viewFlags & RmViewRecord::ViewFlag_KeepTextures) == 0) {
        const u32 index = viewSlot < pSampledViews->viewCount ? viewSlot : 0;
        SetTexture(view, kTexture_Sampled, &pSampledViews->pViews[index].pEntry->texture);
    }
    DrawIndirectModels(event);
}

void ColorCopyPass::DrawIndirectModels(const ColorCopyEvent& event) {
    constexpr u32 kItem = 1u << 20;
    constexpr s32 kPass = 0x1d;
    constexpr PassWord kFlags = PassWord::JobMaskQueue;
    constexpr PassWord kVisualizeWord = PassWord::NoDepthWrite;
    constexpr u32 kByte_Visualize = 10;
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    if (view.pQueues == nullptr) return;
    RenderQueue& opaque = view.pQueues[0];
    RenderQueue& translucent = view.pQueues[1];
    const auto hasItems = [](const RenderQueue& queue) { return queue.recordCount > 0 && (queue.presentMask & kItem) != 0; };
    if (!hasItems(opaque) && !hasItems(translucent)) return;

    BeginView(holder, view);
    view.WriteTextureTable(kPass);
    PassCallKey opaqueKey = MakeKey("Model(IndirectOpaAfterOpa)", opaque, kItem, 0, kPass, kFlags);
    DrawPassKey(view, holder, opaqueKey);
    PassCallKey translucentKey = MakeKey("Model(IndirectXluAfterOpa)", translucent, kItem, 0, kPass, kFlags);
    DrawPassKey(view, holder, translucentKey);

    if (ViewWorkEnd* pDebug = event.pPipeline->pObject32f0) {
        const bool isPicked = pDebug->IsPicked(view);
        if (NN_UTIL_HAS_ANY(pDebug->flags, ViewWorkEndFlag::Visualize) || isPicked) {
            PassCallKey key = MakeKey("Model(Visualize/IndirectOpaAfterOpa)", opaque, kItem, kByte_Visualize, kPass, kVisualizeWord);
            DrawPassKey(view, holder, key);
            key = MakeKey("Model(Visualize/IndirectXluAfterOpa)", translucent, kItem, kByte_Visualize, kPass, kVisualizeWord);
            DrawPassKey(view, holder, key);
            if (isPicked) {
                pDebug->DrawPicked(holder, view, opaque, kItem, false);
                pDebug->DrawPicked(holder, view, translucent, kItem, true);
            }
        }
    }
    scene::EndView(holder, view);
}

}  // namespace gsys
