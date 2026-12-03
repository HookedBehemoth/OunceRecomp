#include "gsys/gsys_BeforeWater.h"

#include <algorithm>
#include <cmath>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SurfaceVfx.h"
#include "gsys/gsys_VfxDraw.h"
#include "gsys/gsys_XluZPrePass.h"

namespace gsys {

namespace {

constexpr s32 kTexture_WaterSim = 13;
constexpr s32 kTexture_HalfColor = 18;

/// The depths in a view's pass configuration
struct EntryDepths {
    u8 reserved0000[0x2e0] = {};
    agl::RegisteredTextureData full;     // +0x02e0
    u8 reserved03a0[0xdb0 - 0x3a0] = {};
    u8 fullFormat = 0;                   // +0x0db0: agl's
    u8 reserved0db1[0x14f8 - 0xdb1] = {};
    u8 halfTarget[0x108] = {};           // +0x14f8: a depth target
};
static_assert(NN_OFFSETOF(EntryDepths, full) == 0x2e0);
static_assert(NN_OFFSETOF(EntryDepths, fullFormat) == 0xdb0);
static_assert(NN_OFFSETOF(EntryDepths, halfTarget) == 0x14f8);

/// The half color has its own size, or the picture's
struct Size {
    bool isHalf = false;
};

agl::RenderBuffer& GetBuffer(RenderPassConfigEntry& entry) { return reinterpret_cast<agl::RenderBuffer&>(entry.halfColorBuffer); }

void SetViewport(agl::DrawHolder& holder, agl::RenderBuffer& buffer) {
    agl::record::LocalBuffer local;   // (its viewport alone)
    local.SetSize({buffer.GetVirtualWidth(), buffer.GetVirtualHeight()});
    agl::record::SetViewport(holder, local.viewport, buffer);
}

/// f_80277e30: without a look at whether there are emitters
void DrawEffects(agl::DrawHolder& holder, const RmViewRecord& viewRecord, RenderPassConfig& config, s32 coreTextureId, u32 method, Size size) {
    const auto& view = reinterpret_cast<const VfxDrawView&>(viewRecord);
    auto* pManager = static_cast<VfxManager*>(scene::GetVfxManager());
    if (!view.IsVfxEnabled() || pManager == nullptr) return;
    const engine::Calls& calls = engine::GetCalls();
    const VfxViewRecord& entry = reinterpret_cast<const VfxViewSet&>(config).GetRecord(view.index);
    const u32 set = size.isHalf ? 1u : 0u;
    const bool hasSets = (pManager->flags & VfxManager::Flag_AltTargets) != 0;
    const VfxRenderTarget& depth = hasSets ? entry.altTargets[set].target : entry.defaultTarget;
    const s32 core = static_cast<s32>(calls.worker_index());
    pManager->pSystem->SetCoreSlot(core, nn::gfx::DescriptorSlot(static_cast<u64>(coreTextureId)));
    pManager->pSystem->SetCoreTexture(core, nn::gfx::DescriptorSlot(static_cast<u64>(depth.textureSlot)));

    nn::vfx::CameraBlock block{};
    view.pCameras[0].CopyToCameraBlock(block);
    const auto& m = block.view;
    for (s32 i = 0; i < 3; i++) block.eye[i] = std::fma(-m[2][i], m[2][3], -std::fma(m[1][3], m[1][i], m[0][i] * m[0][3]));
    const nn::util::Float2 area = entry.viewportSlots[set].viewport.GetSize();
    block.width = area.x;
    block.height = area.y;
    block.pGfxContext = &holder;
    block.viewIndex = view.index;
    block.method = method;
    block.variation = 1;
    block.texture = view.textureTables[0].GetCurrentTexture();
    block.targetD0 = -1;
    block.targetD4 = -1;
    block.pGroups = view.pGroups;
    const bool includesLast = (view.flags & VfxDrawView::Flag_IncludeLastGroup) != 0;
    calls.draw_method_dispatch(pManager, &holder, view.pGroups->groups, view.pGroups->count, 1u << method, &block, includesLast ? 1u : 0u);
}

/// The translucent models' depth, where the options ask for it
void DrawModels(const BeforeWaterEvent& event, Size size) {
    constexpr u32 kItems = 1u << 15 | 1u << 31;
    RmViewRecord& view = *event.pView;
    const RenderPipeline& pipeline = *event.pPipeline;
    if (pipeline.pOptions->xluZPrePass != 1) return;
    const u32 set = view.viewSlot;
    const ModelView& models = pipeline.pQueueSets[set < pipeline.queueSetCount ? set : 0u];
    const auto& groups = reinterpret_cast<const XluZPrePassGroups&>(models.materialGroups);
    const auto hasItems = [](const RenderQueue& queue) { return queue.recordCount >= 1 && (queue.presentMask & kItems) != 0; };
    if (!hasItems(*groups.list.pFirst) && !hasItems(*groups.list.pSecond)) return;
    DrawXluZPrePass(groups, *event.pHolder, view, kItems, false, view.pInlineArg,
                    size.isHalf ? XluZPrePassCamera::Second : XluZPrePassCamera::First);
}

void DrawHalfColorEffects(ColorCopyPass& pass, const BeforeWaterEvent& event, RenderPassConfigEntry& entry) {
    constexpr s32 kTable = 0x1f;
    constexpr u32 kBarrier = 0x12;
    constexpr u32 kMethods[] = {VfxDrawMethod_SceneTranslucent, VfxDrawMethod_FogPrePass, VfxDrawMethod_AfterDof};
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    RenderPassConfig& config = *event.pPipeline->pPassConfig;
    agl::RenderBuffer& buffer = GetBuffer(entry);
    auto& depths = reinterpret_cast<EntryDepths&>(entry);
    const f32* pArea = buffer.GetPhysicalArea();
    const f32 oldArea[4] = {pArea[0], pArea[1], pArea[2], pArea[3]};
    const agl::record::Size oldSize{buffer.GetVirtualWidth(), buffer.GetVirtualHeight()};
    const u32 colorWidth = std::max<u32>(buffer.GetRenderTargetColor(0)->GetWidth(), 1);
    const Size size{colorWidth == static_cast<u32>(static_cast<s32>(oldArea[2] - oldArea[0]))};

    agl::record::LocalDepthTarget depthTarget;
    void* pDepth = nullptr;
    if (size.isHalf) {
        buffer.SetRenderTargetDepth(reinterpret_cast<agl::RenderTargetDepth*>(depths.halfTarget));
    } else {
        const auto& picture = reinterpret_cast<const agl::RenderBuffer&>(entry.targetViewport);
        const f32* pPicture = picture.GetPhysicalArea();
        buffer.SetPhysicalArea(pPicture[0], pPicture[1], pPicture[2], pPicture[3]);
        buffer.SetVirtualSize(picture.GetVirtualWidth(), picture.GetVirtualHeight());
        constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
        agl::DynamicTextureDesc desc;
        desc.pName = "Ext::BeforeWater::FullDepthCopy";
        desc.format = depths.fullFormat;
        desc.width = static_cast<u32>(static_cast<s32>(pPicture[2] - pPicture[0]));
        desc.height = static_cast<u32>(static_cast<s32>(pPicture[3] - pPicture[1]));
        desc.unk30 = kTextureOption;
        agl::DynamicTexture& depth = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::BeforeWaterDepth);
        pDepth = &depth;
        depthTarget.SetTexture(&depth);
        buffer.SetRenderTargetDepth(&depthTarget.Get());
        agl::record::BeginTargets(holder, buffer, 0);
        CopyTexture(holder, reinterpret_cast<const agl::DynamicTexture&>(depths.full), depth, 0, 0);
        agl::record::PopTarget(holder);
        agl::record::BarrierStages stages;
        stages.flags = 10;
        agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(depth), stages);
    }

    SetViewport(holder, buffer);
    reinterpret_cast<agl::SystemTextureTable&>(view).Write(kTable);
    agl::record::BeginTargets(holder, buffer, 0);
    const ColorCopyPass::SampledViews& sampled = *pass.pSampledViews;
    const u32 sampledIndex = view.viewSlot < sampled.viewCount ? view.viewSlot : 0u;
    const s32 coreTextureId = static_cast<s32>(sampled.pViews[sampledIndex].pEntry->texture.textureId);
    for (const u32 method : kMethods) DrawEffects(holder, view, config, coreTextureId, method, size);
    DrawModels(event, size);
    agl::record::PopTarget(holder);
    buffer.SetRenderTargetDepth(nullptr);
    if (!size.isHalf) {
        buffer.SetPhysicalArea(oldArea[0], oldArea[1], oldArea[2], oldArea[3]);
        buffer.SetVirtualSize(oldSize.width, oldSize.height);
        agl::record::FreeTexture(pDepth);
    }
    if (agl::record::GetShown(*buffer.GetRenderTargetColor(0)).memory.pPool != nullptr) scene::Barrier(holder, kBarrier);
    scene::SetTexture(view, kTexture_HalfColor, entry.halfColor);
}

/// The view's items of one kind, into the bound targets
void DrawItems(agl::DrawHolder& holder, RmViewRecord& view, const char* pName, u32 item) {
    constexpr s32 kTable = 0xf;
    constexpr u64 kPassFlags = 1u << 23;
    PassCallKey key = scene::MakeKey(pName, *view.pQueues, item, 0, kTable, kPassFlags);
    engine::GetCalls().pass_key_draw(&view, &holder, &key);
}

/// The models of the navigation arrow, into two textures of their own
void DrawArrow(ColorCopyPass::TexturePairs& pairs, agl::DrawHolder& holder, RmViewRecord& view, const RenderPassConfigEntry& entry,
               u32 item) {
    constexpr u32 kDepthFormat = 0x5c;
    constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
    constexpr u32 kTargets = 1u << 0 | 1u << 8;   // the first color and the depth
    const f32* pArea = entry.scissor;
    const auto index = static_cast<s32>(view.viewSlot);
    ColorCopyPass::TexturePairs::Pair& pair = pairs.pPairs[index < pairs.count ? index : 0];
    agl::DynamicTextureDesc desc;
    desc.pName = "NavigationColor";
    desc.format = reinterpret_cast<const agl::TextureSamplerData&>(entry.blurTextureA).format;
    desc.width = static_cast<u32>(pArea[2] - pArea[0]);
    desc.height = static_cast<u32>(pArea[3] - pArea[1]);
    desc.unk30 = kTextureOption;
    agl::DynamicTexture& color = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::NavigationColor);
    pair.pTextures[0] = &color;
    desc.pName = "NavigationDepth";
    desc.format = kDepthFormat;
    agl::DynamicTexture& depth = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::NavigationDepth);
    pair.pTextures[1] = &depth;

    agl::record::LocalColorTarget colorTarget;
    agl::record::LocalDepthTarget depthTarget;
    colorTarget.SetTexture(&color);
    depthTarget.SetTexture(&depth);
    agl::record::LocalBuffer local;
    local.buffer.SetRenderTargetColor(0, &colorTarget.Get());
    local.buffer.SetRenderTargetDepth(&depthTarget.Get());
    local.SetSize({static_cast<f32>(std::max<u32>(colorTarget.Get().GetWidth(), 1)), static_cast<f32>(std::max<u32>(colorTarget.Get().GetHeight(), 1))});
    agl::RenderBufferClearValues values;
    values.depth = 1.0f;
    local.Begin(holder, kTargets, kTargets, values);
    DrawItems(holder, view, "Model(Arrow)", item);
    agl::record::PopTarget(holder);
    agl::record::BarrierStages stages;
    stages.flags = 2;
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(color), stages);
    stages.flags = 10;
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(depth), stages);
}

/// The goal's models over the picture and the arrow's into its textures (f_802780d0)
void DrawNavigation(ColorCopyPass::TexturePairs& pairs, agl::DrawHolder& holder, RmViewRecord& view, const RenderPassConfig& config) {
    constexpr u32 kItem_Arrow = 1u << 27;
    constexpr u32 kItem_Goal = 1u << 28;
    if (pairs.pPairs != nullptr && static_cast<s32>(view.viewSlot) < pairs.count) {
        ColorCopyPass::TexturePairs::Pair& old = pairs.pPairs[view.viewSlot];
        agl::record::FreeTexture(old.pTextures[0]);
        agl::record::FreeTexture(old.pTextures[1]);
    }
    const RenderQueue* pQueue = view.pQueues;
    if (pQueue == nullptr || pQueue->recordCount <= 0) return;
    if ((pQueue->presentMask & kItem_Goal) != 0) {
        scene::BeginView(holder, view);
        DrawItems(holder, view, "Model(Goal)", kItem_Goal);
        scene::EndView(holder, view);
    }
    if ((pQueue->presentMask & kItem_Arrow) != 0) DrawArrow(pairs, holder, view, config.GetEntry(view.viewSlot), kItem_Arrow);
}

/// The half color's effects after the water
void DrawHalfColorEffectsAfterWater(const BeforeWaterEvent& event, RenderPassConfigEntry& entry) {
    constexpr u32 kBarrier = 0x12;
    constexpr u32 kVariation = 1;
    constexpr u32 kMethods[] = {VfxDrawMethod_SceneTranslucent, VfxDrawMethod_FogPrePass, VfxDrawMethod_AfterDof};
    agl::DrawHolder& holder = *event.pHolder;
    agl::RenderBuffer& buffer = GetBuffer(entry);
    buffer.SetRenderTargetDepth(reinterpret_cast<agl::RenderTargetDepth*>(reinterpret_cast<EntryDepths&>(entry).halfTarget));
    SetViewport(holder, buffer);
    agl::record::BeginTargets(holder, buffer, 0);
    auto* pManager = static_cast<VfxManager*>(scene::GetVfxManager());
    for (const u32 method : kMethods) {
        VfxManager::DrawSceneMethod(reinterpret_cast<const VfxDrawView&>(*event.pView), reinterpret_cast<VfxGfxContext*>(&holder),
                                    reinterpret_cast<const VfxViewSet&>(*event.pPipeline->pPassConfig), method, kVariation, nullptr,
                                    VfxViewKind::Methods11And12, pManager, pManager);
    }
    agl::record::PopTarget(holder);
    buffer.SetRenderTargetDepth(nullptr);
    if (agl::record::GetShown(*buffer.GetRenderTargetColor(0)).memory.pPool != nullptr) scene::Barrier(holder, kBarrier);
}

/// The last effects, and the fog of type 3 with its textures given back
void DrawLastEffects(ColorCopyPass& pass, const BeforeWaterEvent& event) {
    constexpr u32 kMethod = 31;
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    RenderPassConfig& config = *event.pPipeline->pPassConfig;
    scene::BeginView(holder, view);
    auto* pManager = static_cast<VfxManager*>(scene::GetVfxManager());
    VfxManager::DrawSceneMethod(reinterpret_cast<const VfxDrawView&>(view), reinterpret_cast<VfxGfxContext*>(&holder),
                                reinterpret_cast<const VfxViewSet&>(config), kMethod, 0, nullptr, VfxViewKind::None, pManager, pManager);
    engine::GetCalls().pass_fog_type3(pass.pFogSource, &holder, view.viewSlot, &view, &config);
    scene::EndView(holder, view);
    SceneDispatchSource::View& textures = pass.pFogSource->GetView(view.viewSlot);
    agl::record::FreeTexture(textures.pTextureD);
    agl::record::FreeTexture(textures.pTextureC);
    agl::record::FreeTexture(textures.pTextureE);
    pass.pFogSource->flags = 0;
}

void DrawAfterWater(ColorCopyPass& pass, const BeforeWaterEvent& event) {
    if (event.step == BeforeWaterEvent::Step_Free) {
        DrawLastEffects(pass, event);
    } else if (event.step == BeforeWaterEvent::Step_Draw) {
        RenderPassConfigEntry& entry = event.pPipeline->pPassConfig->GetEntry(event.pView->viewSlot);
        if ((entry.flags6 & RenderPassConfigEntry::Flag6_HalfColor) != 0) DrawHalfColorEffectsAfterWater(event, entry);
    }
}

}  // namespace

void DrawBeforeWater(ColorCopyPass& pass, const BeforeWaterEvent& event) {
    if (event.phase == 1) DrawAfterWater(pass, event);
    if (event.phase != 0) return;
    RmViewRecord& view = *event.pView;
    RenderPassConfig& config = *event.pPipeline->pPassConfig;
    const u32 viewSlot = view.viewSlot;
    if (event.step == BeforeWaterEvent::Step_Free) {
        constexpr u32 kTargets = 1u << 17;
        DrawNavigation(*pass.pPairs, *event.pHolder, view, config);
        engine::GetCalls().view_targets_free(&config, viewSlot, kTargets);
        return;
    }
    if (event.step != BeforeWaterEvent::Step_Draw) return;
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    if ((entry.flags6 & RenderPassConfigEntry::Flag6_HalfColor) != 0) DrawHalfColorEffects(pass, event, entry);

    const WaterSim& water = *pass.pWater;
    if (!(water.secondsLeft <= 0.0f)) {
        scene::SetTexture(view, kTexture_WaterSim, pass.pWater->GetView(viewSlot).sampler);
    } else if (const void* pDefault = scene::GetSystemTextures().pFluid) {
        scene::SetTexture(view, kTexture_WaterSim, pDefault);
    }
}

}  // namespace gsys
