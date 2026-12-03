#include <cfloat>
#include <cstring>

#include "agl/agl_ComputeList.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "gsys/gsys_SunShadow.h"
#include "nvn/nvn_Procs.h"

// The scene's passes at the points of the 3D layer's step 1, but those of Phase_Lights (pass_scene_pipeline)

namespace gsys {

namespace {

constexpr u32 kRenderBufferEnd = 0x28 / 8;
constexpr u32 kL2Cache = 0x100;
constexpr u32 kTargetBarrier = 0x12;
constexpr u32 kShaderBarrier = 0x11;
constexpr s32 kAnySortKey = -1;

constexpr s32 kTexture_FogB = 2;
constexpr s32 kTexture_FogA = 11;
constexpr s32 kTexture_Fluid = 17;
constexpr s32 kTexture_Sampled = 18;

template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

/// The system's own textures (the first part)
struct SystemTextures {
    u8 reserved00[0x18] = {};
    const void* pFluid = nullptr;   // +0x18: texture samplers
    u8 reserved20[8] = {};
    const void* pFog = nullptr;     // +0x28
};
static_assert(NN_OFFSETOF(SystemTextures, pFluid) == 0x18);
static_assert(NN_OFFSETOF(SystemTextures, pFog) == 0x28);

const SystemTextures& GetSystemTextures() { return GetObject<SystemTextures>(engine::GetAddresses().pSystemTextures); }
void* GetVfxManager() { return &GetObject<u8>(engine::GetAddresses().pVfxManager); }

/// The receiver of the sun shadow's light direction, with the fields after it
struct ReceiverWithMode : LightDirectionReceiver {
    u8 reserved250[0x18] = {};
    s32 depthKind = 0;   // +0x268: 1: the reduced depth is read
};
static_assert(sizeof(LightDirectionReceiver) == 0x250);

s32 GetDepthKind(const RenderPipeline& pipeline) {
    return static_cast<const ReceiverWithMode*>(pipeline.shadowModule.pLightReceiver)->depthKind;
}

const agl::record::ShownTexture& AsShown(const u8* pSampler) {
    return *reinterpret_cast<const agl::record::ShownTexture*>(pSampler);
}

void Barrier(agl::DrawHolder& holder, u32 bits) {
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? bits | kL2Cache : bits);
}

void SetTexture(RmViewRecord& view, s32 slot, const void* pTexture) {
    if ((view.viewFlags & RmViewRecord::ViewFlag_KeepTextures) != 0) return;
    auto& table = reinterpret_cast<agl::SystemTextureTable&>(view);
    table.pSamplers[slot] = static_cast<agl::TextureSamplerData*>(const_cast<void*>(pTexture));
    table.slots[slot].flags &= static_cast<u8>(~agl::SystemTextureTable::Slot::Flag_Fallback);
}

void BeginView(agl::DrawHolder& holder, const RmViewRecord& view) {
    agl::record::BeginView(holder, reinterpret_cast<const agl::record::ViewTargets&>(view));
}

void EndView(agl::DrawHolder& holder, const RmViewRecord& view) {
    auto* pTarget = const_cast<RmViewViewport*>(view.pViewport);
    if (pTarget == nullptr) return;
    void* pCode = engine::GetVirtual(pTarget, kRenderBufferEnd);
    if (pCode == engine::GetAddresses().pRenderBufferEnd) {
        agl::record::PopTarget(holder);
    } else {
        engine::GetCalls().render_buffer_end(pCode, pTarget, &holder);
    }
}

/// The key of a pass over one of the view's queues, as the game makes it
PassCallKey MakeKey(const char* pName, RenderQueue& queue, u32 itemMask, u32 passByte, s32 tableIndex, u64 passFlags) {
    constexpr usize kVtableHeader = 0x10;
    const engine::Addresses& addresses = engine::GetAddresses();
    PassCallKey call;
    RenderPassKey& key = call.key;
    key.itemMask = itemMask;
    key.passByte = passByte;
    key.unk0c = RenderPassKey::NoUnk0c;
    key.tableIndex = tableIndex;
    key.passFlags = passFlags;
    key.channelMask = 0xffffffffu;
    key.unk28 = 1;
    key.slotOverride = -1;
    key.passKind = -1;
    for (f32& value : key.blendColor) value = 1.0f;
    // (jobs are found by the key's bytes, and the empty delegate is part of them: the game's class)
    void* pNoDraw[4] = {static_cast<u8*>(addresses.pNoShapeDraw) + kVtableHeader};
    static_assert(sizeof(pNoDraw) == sizeof(key.perShapeDraw));
    std::memcpy(static_cast<void*>(&key.perShapeDraw), pNoDraw, sizeof(pNoDraw));
    key.pName = pName;
    key.scissor[0] = key.scissor[1] = FLT_MAX;
    key.scissor[2] = key.scissor[3] = -FLT_MAX;
    key.viewport.vtable = reinterpret_cast<decltype(key.viewport.vtable)>(static_cast<u8*>(addresses.pViewportVtable) + kVtableHeader);
    key.viewport.bounds = {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX, GetObject<s32>(addresses.pViewportMode), 0.0f, 1.0f};
    call.pQueue = &queue;
    call.range = 0xffffffff00000000ull;   // from 0, the whole queue
    return call;
}

}  // namespace

void ColorCopyPass::DrawPhase(const ColorCopyEvent& event) {
    switch (event.phase) {
        case Phase_Start: return DrawStart(event);
        case Phase_SunOcclusion: return pSunOcclusion->Clear(*event.pHolder);
        case Phase_Shadows: return DrawShadows(event);
        case Phase_AfterOpaque: return DrawAfterOpaque(event);
        default: return;
    }
}

void ColorCopyPass::DrawStart(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    calls.map_frame_hook(pMapFrame, &holder);
    const void* pProbeInput[2] = {event.pPipeline, &view};
    calls.pass_depth_probes(pTexturePart, &holder, viewSlot, pProbeInput);
    depthProbesEvent.Signal(holder);

    const void* pBlock = view.pBlocks538[1];
    if ((view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) != 0) {
        calls.pass_snapshot(pLast, &holder, event.pPipeline, &view);
    }
    view.pBlocks538[1] = pBlock != nullptr ? pBlock : agl::GetRenderManager().pDefaultBlock;

    calls.water_surface_vfx_draw(pWater, &holder, viewSlot, &view);
    waterEvent.Signal(holder);
    calls.fluid_view_draw(pFluid, &holder, &view);
    fluidEvent.Signal(holder);
    {
        agl::DrawHolder compute;
        agl::BeginComputeList(compute, &holder, listOptions & ListOption_Compute, 0, kAnySortKey);
        depthProbesEvent.Wait(compute);
        DrawStartCompute(event, compute);
    }
    constexpr u32 kDebugFog = 1u << 27;
    if ((debugFlags & kDebugFog) != 0) pFogPipeline->shadowModule.pLightReceiver->flags = 0;
}

void ColorCopyPass::DrawStartCompute(const ColorCopyEvent& event, agl::DrawHolder& compute) {
    constexpr u8 kVfxOn = 3;
    constexpr u32 kVfxFirst = 2;
    constexpr u32 kVfxSecond = 1;
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const bool hasVfx = (view.vfxFlags & kVfxOn) == kVfxOn && (view.flags54dc & RmViewRecord::Flag54dc_StaticDepthShadow) != 0;
    if (!hasVfx) {
        vfxEvent.Signal(compute);
        waterEvent.Wait(compute);
        calls.water_surface_sim_gate(pWater, &compute, &view);
        calls.pass_env_cube_compute(this, &holder, &compute, event.pPipeline, &view);
        calls.scene_cull_gate(this, &holder, &compute, &view);
        calls.fluid_sim_gate(this, &holder, &compute, &view);
        return;
    }
    agl::DrawHolder& vfxHolder = UsesCompute(ListOption_Vfx) ? compute : holder;
    RenderPassConfig& config = *event.pPipeline->pPassConfig;
    calls.gsys_vfx_compute(GetVfxManager(), &vfxHolder, &view, &config, kVfxFirst);
    vfxEvent.Signal(compute);
    waterEvent.Wait(compute);
    calls.water_surface_sim_gate(pWater, &compute, &view);
    calls.pass_env_cube_compute(this, &holder, &compute, event.pPipeline, &view);

    TexturePart::View& textures = pTexturePart->pViews[view.viewSlot < pTexturePart->viewCount ? view.viewSlot : 0u];
    GpuCull::Input input;
    input.pTextureA = reinterpret_cast<agl::TextureSampler*>(textures.input);
    input.pTextureB = reinterpret_cast<agl::TextureSampler*>(textures.inputB);
    input.pView = &view;
    pCull->Dispatch((listOptions & ListOption_Cull) != 0 ? compute : holder, input);

    DrawFluid(holder, compute, view);
    if (pFluid->isOn == 1) {
        SetTexture(view, kTexture_Fluid, pFluid->pViews[view.viewSlot < pFluid->viewCount ? view.viewSlot : 0u].texture);
    } else if (const void* pDefault = GetSystemTextures().pFluid) {
        SetTexture(view, kTexture_Fluid, pDefault);
    }
    agl::DrawHolder& lastHolder = UsesCompute(ListOption_Vfx) ? compute : holder;
    calls.gsys_vfx_compute(GetVfxManager(), &lastHolder, &view, &config, kVfxSecond);
}

void ColorCopyPass::DrawFluid(agl::DrawHolder& holder, agl::DrawHolder& compute, RmViewRecord& view) {
    Fluid& fluid = *pFluid;
    const bool isPending = (fluid.flags & Fluid::Flag_Pending) != 0;
    if ((fluid.flags & Fluid::Flag_Own) == 0) {
        if (!isPending || (fluid.isOn & 1) == 0) return;
        fluid.flags &= ~(Fluid::Flag_Own | Fluid::Flag_Pending);
        engine::GetCalls().pass_fluid_sim(&fluid, &holder, &view);
        return;
    }
    agl::DrawHolder& target = (listOptions & ListOption_Fluid) != 0 ? compute : holder;
    fluidEvent.Wait(target);
    if (fluid.isOn != 1 || !isPending) return;
    fluid.flags &= ~Fluid::Flag_Pending;
    engine::GetCalls().pass_fluid_sim(&fluid, &target, &view);
}

void ColorCopyPass::DrawShadows(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    shadowEvent.Signal(holder);
    if (event.pPipeline->pDeferredOptions->zPrePass == 1 && (view.flags54dc & RmViewRecord::Flag54dc_ZPrePass) != 0) {
        DrawShadowCompute(event);
    }
    constexpr usize kTextureB = 0x518;
    RenderPassConfig& config = *event.pPipeline->pPassConfig;
    agl::DepthBufferEx& depth = config.GetEntry(view.viewSlot).depthBuffer;
    static_assert(NN_OFFSETOF(agl::DepthBufferEx, textureB) + 0xf8 == kTextureB);
    const void* pInput[3] = {&view, reinterpret_cast<u8*>(&depth) + kTextureB, &config};
    engine::GetCalls().pass_closest_surface(pMiddle, &holder, view.viewSlot, pInput);
    surfaceEvent.Wait(holder);
}

void ColorCopyPass::DrawShadowCompute(const ColorCopyEvent& event) {
    constexpr s32 kReducedDepth = 1;
    constexpr u64 kQuarterDepth = 1u << 27;
    constexpr usize kReducedB = 0xf8;     // the second of the textures at reducedTextureB
    constexpr usize kQuarter = 0xf8;
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    const u32 viewSlot = event.pView->viewSlot;
    agl::DepthBufferEx& depth = event.pPipeline->pPassConfig->GetEntry(viewSlot).depthBuffer;
    const bool shadowInCompute = UsesCompute(ListOption_ScreenSpaceShadow);
    const bool ssaoInCompute = UsesCompute(ListOption_Ssao);

    agl::DrawHolder compute;
    agl::BeginComputeList(compute, &holder, shadowInCompute || ssaoInCompute ? 1u : 0u, 0, kAnySortKey);
    shadowEvent.Wait(compute);

    u8* pTexture = GetDepthKind(*event.pPipeline) == kReducedDepth ? depth.reducedLinearDepth : depth.linearDepth;
    const agl::record::ShownTexture& shown = AsShown(pTexture);
    calls.pass_screen_space_shadow(pScreenSpaceShadow, &holder, shown.GetWidth(), shown.GetHeight());
    calls.screen_space_shadow_dispatch(pScreenSpaceShadow, shadowInCompute ? &compute : &holder, pTexture);

    if (pSsao != nullptr) {
        agl::DrawHolder& ssaoHolder = ssaoInCompute ? compute : holder;
        u8* pReduced = depth.reducedTextureB + kReducedB;
        const agl::record::ShownTexture& reduced = AsShown(pReduced);
        calls.pass_ssao(pSsao, &holder, reduced.GetWidth(), reduced.GetHeight(), viewSlot);
        calls.pass_ssao_work(pSsao, &holder, reduced.GetWidth(), reduced.GetHeight(), viewSlot);
        u8* pSource = (switches & kQuarterDepth) != 0 ? depth.unk1850 + kQuarter : pReduced;
        calls.pass_ssao_chain(pSsao, &ssaoHolder, pSource, viewSlot);
        ssaoEvent.Signal(ssaoHolder);
    }
    calls.frame_list_end_submit(&compute);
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
    constexpr u32 kRateCount = 0x10;
    if (pOptional == nullptr || pOptional->hasShadingRates != 1) return;
    const auto& procs = nvn::GetProcs();
    procs.CommandBufferBindShadingRateImage(holder.pCommands, nullptr, 0);
    for (s32 i = 0; i < pOptional->rateCount; ++i) {
        procs.CommandBufferShadingRateImagePalette(holder.pCommands, static_cast<u32>(i), 0, nullptr);
    }
    for (s32 i = 0; i < pOptional->rateCount; ++i) {
        procs.CommandBufferShadingRateImagePalette(holder.pCommands, static_cast<u32>(i), kRateCount, &pOptional->pRates[i]);
    }
}

void ColorCopyPass::SetFogTextures(RmViewRecord& view) {
    if (!pDispatchSource->IsOn()) return;
    const void* pDefault = GetSystemTextures().pFog;
    const bool isOn = pVolumeFog->isOn == 1;
    if (const void* pTexture = isOn ? pVolumeFog->textureA : pDefault) SetTexture(view, kTexture_FogA, pTexture);
    if (const void* pTexture = (pVolumeFog->isOn & 1) != 0 ? pVolumeFog->textureB : pDefault) SetTexture(view, kTexture_FogB, pTexture);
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
    gsys::EndView(holder, view);

    SetFogTextures(view);
    if (pDispatch != nullptr) {
        Barrier(holder, kShaderBarrier);
        pDispatch->Dispatch(holder, config);
    }
    auto& targets = reinterpret_cast<const agl::record::ViewTargets&>(view);
    const agl::record::ShownTexture& target = agl::record::GetShown(*targets.pBuffer->GetRenderTargetColor(0));
    if (target.memory.pPool != nullptr) Barrier(holder, kTargetBarrier);
    BeginView(holder, view);
    pDispatchSource->Draw(holder, viewSlot, view);
    gsys::EndView(holder, view);

    engine::GetCalls().sampled_view_draw(pSampledViews, &holder, viewSlot, config.GetEntry(viewSlot).blurTextureA);
    if ((view.viewFlags & RmViewRecord::ViewFlag_KeepTextures) == 0) {
        const u32 index = viewSlot < pSampledViews->viewCount ? viewSlot : 0;
        SetTexture(view, kTexture_Sampled, pSampledViews->pViews[index].pEntry->texture);
    }
    DrawIndirectModels(event);
}

void ColorCopyPass::DrawIndirectModels(const ColorCopyEvent& event) {
    constexpr u32 kItem = 1u << 20;
    constexpr s32 kPass = 0x1d;
    constexpr u64 kFlags = 0x800000;
    constexpr u64 kFlags_Visualize = 8;
    constexpr u32 kByte_Visualize = 10;
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    if (view.pQueues == nullptr) return;
    RenderQueue& opaque = view.pQueues[0];
    RenderQueue& translucent = view.pQueues[1];
    const auto hasItems = [](const RenderQueue& queue) { return queue.recordCount > 0 && (queue.presentMask & kItem) != 0; };
    if (!hasItems(opaque) && !hasItems(translucent)) return;

    BeginView(holder, view);
    reinterpret_cast<agl::SystemTextureTable&>(view).Write(kPass);
    PassCallKey opaqueKey = MakeKey("Model(IndirectOpaAfterOpa)", opaque, kItem, 0, kPass, kFlags);
    calls.pass_key_draw(&view, &holder, &opaqueKey);
    PassCallKey translucentKey = MakeKey("Model(IndirectXluAfterOpa)", translucent, kItem, 0, kPass, kFlags);
    calls.pass_key_draw(&view, &holder, &translucentKey);

    if (ViewWorkEnd* pDebug = event.pPipeline->pObject32f0) {
        const auto isPicked = [&] {
            const u32 index = view.viewSlot < pDebug->debugViewCount ? view.viewSlot : 0u;
            return (reinterpret_cast<const u8&>(pDebug->pDebugViews[index]) & 1) != 0;
        };
        if ((pDebug->flags & ViewWorkEnd::Flag_NoFrameOverride) != 0 || isPicked()) {
            PassCallKey key = MakeKey("Model(Visualize/IndirectOpaAfterOpa)", opaque, kItem, kByte_Visualize, kPass, kFlags_Visualize);
            calls.pass_key_draw(&view, &holder, &key);
            key = MakeKey("Model(Visualize/IndirectXluAfterOpa)", translucent, kItem, kByte_Visualize, kPass, kFlags_Visualize);
            calls.pass_key_draw(&view, &holder, &key);
            if (isPicked()) {
                calls.pass_pick_debug(pDebug, &holder, &view, &opaque, kItem, 0);
                calls.pass_pick_debug(pDebug, &holder, &view, &translucent, kItem, 1);
            }
        }
    }
    gsys::EndView(holder, view);
}

}  // namespace gsys
