#include "gsys/gsys_ReducedTarget.h"

#include <algorithm>

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

using Entry = RenderPassConfigEntry;
using engine::TexturePlace;

/// What the config's listener is told
struct ReducedTargetEvent {
    enum Kind : u32 { Kind_ReducedBegin = 1, Kind_ReducedEnd, Kind_QuarterBegin, Kind_QuarterEnd };

    agl::DrawHolder* pHolder = nullptr;
    RenderPassConfig* pConfig = nullptr;
    u32 viewSlot = 0;                     // +0x10
    u32 kind = 0;                         // +0x14: Kind_*
    agl::RenderBuffer* pBuffer = nullptr;   // +0x18
    agl::Viewport* pViewport = nullptr;   // +0x20
};
static_assert(NN_OFFSETOF(ReducedTargetEvent, kind) == 0x14);
static_assert(NN_OFFSETOF(ReducedTargetEvent, pViewport) == 0x20);

agl::RenderBuffer& GetReducedBuffer(Entry& entry) { return reinterpret_cast<agl::RenderBuffer&>(entry.reducedBuffer); }
agl::TextureSamplerData& GetReducedSampler(Entry& entry) { return reinterpret_cast<agl::TextureSamplerData&>(entry.reducedTexture); }
agl::DynamicTexture& GetTexture(void* pTexture) { return *static_cast<agl::DynamicTexture*>(pTexture); }

bool HasQuarter(const RenderPassConfig& config, const Entry& entry) {
    constexpr u32 kBoth = RenderPassConfig::Flag_ReducedPasses | RenderPassConfig::Flag_ReducedQuat;
    return (config.flags & kBoth) == kBoth && (entry.flags6 & Entry::Flag6_ReducedPass1f) != 0;
}

bool HasReduced(const RenderPassConfig& config, const Entry& entry) {
    return (config.flags & RenderPassConfig::Flag_ReducedPasses) != 0 && (entry.flags6 & Entry::Flag6_ReducedPass1e) != 0;
}

void Tell(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, ReducedTargetEvent::Kind kind, agl::RenderBuffer& buffer,
          agl::Viewport& viewport) {
    if ((config.listenerMask >> kind & 1u) == 0) return;
    const ReducedTargetEvent event = {&holder, &config, viewSlot, kind, &buffer, &viewport};
    engine::GetCalls().delegate_invoke(engine::GetVirtual(config.listener, 0), config.listener, &event);
}

agl::DynamicTextureDesc MakeDesc(const RenderPassConfig& config, const agl::RenderBuffer& buffer, const char* pName) {
    const f32* pArea = buffer.GetPhysicalArea();
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = config.reducedChannelByte;
    desc.width = static_cast<u32>(pArea[2] - pArea[0]);
    desc.height = static_cast<u32>(pArea[3] - pArea[1]);
    return desc;
}

void SetUpTargets(const RenderPassConfig& config, agl::DrawHolder& holder, agl::RenderBuffer& buffer, agl::Viewport& viewport, bool isCleared) {
    constexpr u32 kColor0 = 1u << 0;
    agl::RenderBufferClearValues values;
    for (f32(&color)[4] : values.colors) std::copy_n(config.reducedClearColor, 4, color);
    values.depth = 1.0f;
    agl::record::SetViewport(holder, viewport, buffer);
    agl::record::SetUpTargets(holder, buffer, viewport, kColor0, isCleared ? kColor0 : 0u, values);
}

void WaitForColor(agl::DrawHolder& holder, const agl::record::ShownTexture& texture) {
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(texture), {nvn::BarrierBits_OrderFragments});
}

}  // namespace

bool BeginReducedTarget(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, bool hasQuarter) {
    Entry& entry = config.GetEntry(viewSlot);
    const bool isForQuarter = hasQuarter && HasQuarter(config, entry);
    if (!isForQuarter && !HasReduced(config, entry)) return false;

    agl::RenderBuffer& buffer = GetReducedBuffer(entry);
    agl::DynamicTextureDesc desc = MakeDesc(config, buffer, "gsys::RenderBuffer::color(ReducedBuffer)");
    desc.mipLevels = isForQuarter && (config.flags & RenderPassConfig::Flag_QuarterIsLevel) != 0 ? 2 : 1;
    agl::record::FreeTexture(entry.pReducedTexture);
    agl::DynamicTexture& made = agl::record::AllocateTexture(holder, desc, TexturePlace::ReducedColor);
    entry.pReducedTexture = &made;
    auto& target = reinterpret_cast<agl::TargetData&>(entry.reducedTarget);
    target.Show(made, target.level, target.layer);
    GetReducedSampler(entry).Show(made);
    buffer.SetRenderTargetDepth(&agl::DepthBufferDraw::Get(entry.depthBuffer).levels[1].GetDepthTarget());
    SetUpTargets(config, holder, buffer, entry.reducedViewport, (config.flags1c & RenderPassConfig::Flag1c_KeepReduced) == 0);
    Tell(config, holder, viewSlot, ReducedTargetEvent::Kind_ReducedBegin, buffer, entry.reducedViewport);
    return true;
}

void EndReducedTarget(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot) {
    Entry& entry = config.GetEntry(viewSlot);
    if (!HasReduced(config, entry) && !HasQuarter(config, entry)) return;
    agl::RenderBuffer& buffer = GetReducedBuffer(entry);
    agl::record::EndBuffer(holder, buffer);
    WaitForColor(holder, agl::record::GetShown(*buffer.GetRenderTargetColor(0)));
    Tell(config, holder, viewSlot, ReducedTargetEvent::Kind_ReducedEnd, buffer, entry.reducedViewport);
    agl::DepthBufferDraw::Get(entry.depthBuffer)
        .DrawSmallColor(holder, false, GetReducedSampler(entry), agl::record::GetShown(entry.blurTextureA),
                        (config.flags & RenderPassConfig::Flag_ReducedByDepth) != 0);
    buffer.SetRenderTargetDepth(nullptr);
    agl::record::FreeTexture(entry.pReducedTexture);
}

bool BeginQuarterTarget(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot) {
    constexpr u32 kSamplerDirty_Lod = 1u << 3;
    constexpr u32 kSamplerDirty_Filter = 1u << 2;
    Entry& entry = config.GetEntry(viewSlot);
    if (!HasQuarter(config, entry)) return false;

    u32 level = 0;
    agl::record::FreeTexture(entry.pQuarterTexture);
    if (GetTexture(entry.pReducedTexture).shape.levels >= 2) {
        level = 1;
        entry.pQuarterTexture = entry.pReducedTexture;
        entry.pReducedTexture = nullptr;
    } else {
        const agl::DynamicTextureDesc desc = MakeDesc(config, entry.quarterBuffer, "gsys::RenderBuffer::color(QuatReduceBuffer)");
        entry.pQuarterTexture = &agl::record::AllocateTexture(holder, desc, TexturePlace::ReducedQuarterColor);
    }
    agl::DynamicTexture& texture = GetTexture(entry.pQuarterTexture);
    agl::TextureSamplerData& sampler = entry.quarterSampler;
    sampler.desc.minLod = static_cast<f32>(level);
    sampler.desc.maxLod = static_cast<f32>(level);
    sampler.desc.lodBias = 0.0f;
    sampler.desc.mipFilter = 1;
    sampler.dirty |= kSamplerDirty_Lod | kSamplerDirty_Filter;
    sampler.Show(texture);
    entry.quarterTarget.Show(texture, level, 0);
    entry.quarterBuffer.SetRenderTargetDepth(&agl::DepthBufferDraw::Get(entry.depthBuffer).levels[2].GetDepthTarget());
    SetUpTargets(config, holder, entry.quarterBuffer, entry.quarterViewport, true);
    Tell(config, holder, viewSlot, ReducedTargetEvent::Kind_QuarterBegin, entry.quarterBuffer, entry.quarterViewport);
    return true;
}

void EndQuarterTarget(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot) {
    Entry& entry = config.GetEntry(viewSlot);
    if (!HasQuarter(config, entry)) return;
    Tell(config, holder, viewSlot, ReducedTargetEvent::Kind_QuarterEnd, entry.quarterBuffer, entry.quarterViewport);
    agl::record::PopTarget(holder);
    WaitForColor(holder, entry.quarterTarget.texture);
    agl::DepthBufferDraw::Get(entry.depthBuffer)
        .DrawSmallColor(holder, true, entry.quarterSampler, GetTexture(entry.pReducedTexture),
                        (config.flags & RenderPassConfig::Flag_ReducedByDepth) != 0);
    entry.quarterBuffer.SetRenderTargetDepth(nullptr);
    if (GetTexture(entry.pQuarterTexture).shape.levels == 1) agl::record::FreeTexture(entry.pQuarterTexture);
}

}  // namespace gsys
