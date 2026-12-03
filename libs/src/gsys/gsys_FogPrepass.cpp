#include <algorithm>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_FluidFog.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VfxDraw.h"

// The depths the fog's passes read (the water's, and the reduced one with the water in it), and the fog around the water

namespace gsys {

namespace {

constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
constexpr u32 kItem_OpaqueWater = 1u << 8;
constexpr u32 kItem_TranslucentWater = 1u << 10;
constexpr u32 kItem_Indirect = 1u << 20;
constexpr u32 kPassByte = 1;
constexpr u64 kPassFlags = 0x800001;
constexpr u32 kQueue_Opaque = 0;
constexpr u32 kQueue_Translucent = 1;

void DrawItems(agl::DrawHolder& holder, RmViewRecord& view, const char* pName, u32 queue, u32 items, u32 viewIndex) {
    PassCallKey key = scene::MakeKey(pName, view.pQueues[queue], items, kPassByte, 0, kPassFlags, viewIndex);
    DrawPassKey(view, holder, key);
}

}  // namespace

void SceneDispatchSource::DrawWaterDepth(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view, RenderPassConfig& config) const {
    constexpr u32 kFormat_Depth = 0x5c;
    constexpr u32 kTarget_Depth = 1u << 8;
    constexpr u32 kAllChannels = 0xf;
    if (!IsOn()) return;
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    if ((entry.flags6 & RenderPassConfigEntry::Flag6_HalfColor) == 0) return;

    View& fogView = GetView(viewSlot);
    auto& depth = reinterpret_cast<agl::RenderTarget&>(entry.depthBuffer.textureC);
    const agl::DynamicTextureShape& shape = agl::record::GetShown(depth).shape;
    agl::DynamicTextureDesc desc;
    desc.pName = " Depth For FogPrePass ";
    desc.format = kFormat_Depth;
    desc.width = std::max<u32>(shape.width, 1);
    desc.height = shape.type == agl::DynamicTextureShape::Type_1dArray ? shape.height : std::max<u32>(shape.height, 1);
    desc.unk30 = kTextureOption;
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::FogWaterDepth);
    fogView.pTextureB = &texture;
    reinterpret_cast<agl::TextureSamplerData&>(fogView.samplerC).Show(texture);

    agl::record::LocalDepthTarget target;
    target.SetTexture(&texture);
    agl::record::LocalBuffer local;
    local.SetSize(agl::record::GetSize(target.Get()));
    local.buffer.SetRenderTargetDepth(&target.Get());
    agl::record::SetViewport(holder, local.viewport, local.buffer);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 1;
    state.colorMask &= ~kAllChannels;
    state.flags &= ~1u;
    agl::record::Apply(holder, state);
    agl::RenderBufferClearValues values;
    values.depth = 1.0f;
    agl::record::SetUpTargets(holder, local.buffer, local.viewport, kTarget_Depth, kTarget_Depth, values);
    DrawItems(holder, view, "FogPrePass::OpaWaterDepth", kQueue_Opaque, kItem_OpaqueWater, 0);
    DrawItems(holder, view, "FogPrePass::XluWaterDepth", kQueue_Translucent, kItem_TranslucentWater, 0);
    agl::record::PopTarget(holder);
}

void SceneDispatchSource::DrawHalfDepth(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view, RenderPassConfig& config) const {
    constexpr u32 kDepthThenTextures = 0x92;
    constexpr u32 kDrawnThenRead = 0x12;
    constexpr u32 kViewIndex = 1;
    if (!IsOn()) return;
    View& fogView = GetView(viewSlot);
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    const auto& reduced = reinterpret_cast<const agl::RenderBuffer&>(entry.reducedBuffer);
    const auto& reducedDepth = reinterpret_cast<const agl::RegisteredTextureData&>(entry.depthBuffer.reducedLinearDepth);
    const f32* pArea = reduced.GetPhysicalArea();

    agl::DynamicTextureDesc desc;
    desc.pName = "FogPrePass::HalfDepth";
    desc.format = reducedDepth.format;
    desc.width = static_cast<u32>(pArea[2] - pArea[0]);
    desc.height = static_cast<u32>(pArea[3] - pArea[1]);
    desc.unk30 = kTextureOption;
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::FogHalfDepth);
    fogView.pTextureE = &texture;
    auto& buffer = reinterpret_cast<agl::RenderBuffer&>(fogView.buffer);
    buffer.SetRenderTargetColor(0, nullptr);
    agl::record::SetTargetTexture(reinterpret_cast<agl::RenderTarget&>(fogView.depthTarget), agl::record::GetShown(texture));
    reinterpret_cast<agl::TextureSamplerData&>(fogView.samplerE).Show(texture);
    buffer.SetPhysicalArea(pArea[0], pArea[1], pArea[2], pArea[3]);
    buffer.SetVirtualSize(reduced.GetVirtualWidth(), reduced.GetVirtualHeight());

    agl::record::LocalBuffer local;   // (its viewport alone)
    local.SetSize({buffer.GetVirtualWidth(), buffer.GetVirtualHeight()});
    agl::record::SetViewport(holder, local.viewport, buffer);
    const bool hasMemory = texture.memory.pPool != nullptr;
    agl::record::BeginTargets(holder, buffer, 0);
    // (the game has no barriers here: its copies run in order)
    CopyTexture(holder, reinterpret_cast<const agl::DynamicTexture&>(reducedDepth), texture, 0, 0, kDrawnThenRead);
    agl::record::PopTarget(holder);
    if (hasMemory) scene::Barrier(holder, kDepthThenTextures);

    agl::record::BeginTargets(holder, buffer, 0);
    DrawItems(holder, view, "FogPrePass::HalfDepthOpaWater", kQueue_Opaque, kItem_OpaqueWater, kViewIndex);
    DrawItems(holder, view, "FogPrePass::HalfDepthXluWater", kQueue_Translucent, kItem_TranslucentWater, kViewIndex);
    if (view.pQueues != nullptr) {
        const auto hasItems = [&](u32 queue) {
            return view.pQueues[queue].recordCount > 0 && (view.pQueues[queue].presentMask & kItem_Indirect) != 0;
        };
        if (hasItems(kQueue_Opaque) || hasItems(kQueue_Translucent)) {
            DrawItems(holder, view, "Model(IndirectOpaAfterOpa)", kQueue_Opaque, kItem_Indirect, kViewIndex);
            DrawItems(holder, view, "Model(IndirectXluAfterOpa)", kQueue_Translucent, kItem_Indirect, kViewIndex);
        }
    }
    agl::record::PopTarget(holder);
    if (hasMemory) scene::Barrier(holder, kDepthThenTextures);
}

void SceneDispatchSource::DrawWaterFog(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view, RenderPassConfig& config) const {
    constexpr u32 kFormat = 0x2c;
    constexpr u32 kBothColors = 3;
    if (!IsOn()) return;
    View& fogView = GetView(viewSlot);
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    const auto& reduced = reinterpret_cast<const agl::RenderBuffer&>(entry.reducedBuffer);
    const auto& reducedDepth = reinterpret_cast<const agl::RegisteredTextureData&>(entry.depthBuffer.reducedLinearDepth);
    const f32* pArea = reduced.GetPhysicalArea();
    const u32 width = static_cast<u32>(pArea[2] - pArea[0]);
    const u32 height = static_cast<u32>(pArea[3] - pArea[1]);
    VfxManager& effects = *static_cast<VfxManager*>(scene::GetVfxManager());
    const auto drawEffects = [&](u32 method) {
        effects.DrawByMethod(reinterpret_cast<const VfxFogSet&>(*this), reinterpret_cast<VfxGfxContext*>(&holder), viewSlot, method,
                             reinterpret_cast<const VfxDrawView&>(view), reinterpret_cast<const VfxViewSet&>(config), width, height);
    };
    EnvFluid* pFluid = hasFluid == 1 ? scene::GetObject<EnvPlayer>(engine::GetAddresses().pWorld).pScene->pFluid : nullptr;
    if (pFluid != nullptr) DrawFluidDepth(*pFluid, holder, view, width, height);

    agl::DynamicTextureDesc desc;
    desc.format = kFormat;
    desc.width = width;
    desc.height = height;
    desc.unk30 = kTextureOption;
    desc.pName = "FogPrePass AfterWater";
    agl::DynamicTexture& after = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::FogAfterWater);
    desc.pName = "FogPrePass BeforeWataer";
    agl::DynamicTexture& before = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::FogBeforeWater);
    fogView.pTextureA = &before;
    agl::record::SetTargetTexture(reinterpret_cast<agl::RenderTarget&>(fogView.waterTargetA), agl::record::GetShown(before));
    reinterpret_cast<agl::TextureSamplerData&>(fogView.sampler).Show(before);
    fogView.pTextureD = &after;
    agl::record::SetTargetTexture(reinterpret_cast<agl::RenderTarget&>(fogView.waterTargetD), agl::record::GetShown(after));
    reinterpret_cast<agl::TextureSamplerData&>(fogView.samplerB).Show(after);
    auto& depthTarget = reinterpret_cast<agl::RenderTarget&>(fogView.waterDepthTarget);
    agl::record::SetTargetTexture(depthTarget, reducedDepth);
    auto& buffer = reinterpret_cast<agl::RenderBuffer&>(fogView.waterBuffer);
    buffer.SetPhysicalArea(pArea[0], pArea[1], pArea[2], pArea[3]);
    buffer.SetVirtualSize(reduced.GetVirtualWidth(), reduced.GetVirtualHeight());

    agl::record::LocalBuffer local;   // (its viewport alone)
    local.SetSize({buffer.GetVirtualWidth(), buffer.GetVirtualHeight()});
    agl::record::SetViewport(holder, local.viewport, buffer);
    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) std::copy_n(clearColor, 4, color);
    values.depth = 1.0f;
    agl::record::SetUpTargets(holder, buffer, local.viewport, kBothColors, kBothColors, values);
    drawEffects(VfxDrawMethod_SkyCloud);
    if (pFluid != nullptr) {
        // With the half depth there is, the fluid is drawn against it
        const auto* pHalfDepth = static_cast<const agl::DynamicTexture*>(fogView.pTextureE);
        if (pHalfDepth != nullptr) {
            agl::record::PopTarget(holder);
            agl::record::SetTargetTexture(depthTarget, agl::record::GetShown(*pHalfDepth));
            agl::record::SetUpTargets(holder, buffer, local.viewport, 0, 0, values);
        }
        DrawFluidFog(*pFluid, holder, view);
        FreeFluidDepth(*pFluid, view.viewSlot);
        if (pHalfDepth != nullptr) {
            agl::record::PopTarget(holder);
            agl::record::SetTargetTexture(depthTarget, reducedDepth);
            agl::record::SetUpTargets(holder, buffer, local.viewport, 0, 0, values);
        }
    }
    drawEffects(VfxDrawMethod_MidFogHalf);
    agl::record::PopTarget(holder);
    if (before.memory.pPool != nullptr) scene::Barrier(holder, scene::kTargetBarrier);
    if (after.memory.pPool != nullptr) scene::Barrier(holder, scene::kTargetBarrier);
}

}  // namespace gsys
