#include "gsys/gsys_Reprojection.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_LocalTargets.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

using SampledViews = ColorCopyPass::SampledViews;
using engine::TexturePlace;

constexpr u32 kDepthBit = 1u << 8;   // of a buffer's targets to clear

agl::DynamicTextureDesc MakeDesc(const char* pName, const SampledViews::View& view, agl::TextureFormat format) {
    constexpr u32 kTextureOption = 4;   // (meaning U)
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = view.width;
    desc.height = view.height;
    desc.unk30 = kTextureOption;
    return desc;
}

void AllocateMoved(agl::DrawHolder& holder, const SampledViews::View& view, SampledViews::Entry& entry) {
    agl::DynamicTexture& texture =
        agl::record::AllocateTexture(holder, MakeDesc("Reprojection", view, entry.source.format), TexturePlace::Reprojection);
    entry.pMoved = &texture;
    agl::record::SetSamplerTexture(&entry.moved, agl::record::GetShown(texture));
}

agl::record::Size GetSize(const agl::DynamicTextureShape& shape) {
    const u32 least = shape.type == agl::DynamicTextureShape::Type_1dArray ? shape.height : 1u;
    return {static_cast<f32>(nn::util::Max<u32>(shape.width, 1)), static_cast<f32>(nn::util::Max<u32>(shape.height, least))};
}

void WaitForTargets(agl::DrawHolder& holder) {
    constexpr u32 kTargetsThenTextures = nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands)
        .Barrier(takesL2 ? kTargetsThenTextures | nn::gfx::BarrierBit_InvalidateL2Cache : kTargetsThenTextures);
}

}  // namespace

void DrawReprojection(SampledViews& views, agl::DrawHolder& holder, u32 viewSlot, agl::DepthBufferDraw& depth) {
    SampledViews::View& view = views.pViews[viewSlot < views.viewCount ? viewSlot : 0];
    if (view.entryCount == 0) return;
    agl::record::LocalBuffer buffer;
    agl::record::LocalColorTarget targets[agl::RenderBuffer::ColorTargetCount];
    agl::record::LocalDepthTarget depthTarget;
    const s32 count = static_cast<s32>(nn::util::Min<u32>(view.entryCount, agl::RenderBuffer::ColorTargetCount));
    u32 cleared = kDepthBit;
    for (s32 i = 0; i < count; ++i) {
        SampledViews::Entry& entry = view.pEntry[i];
        AllocateMoved(holder, view, entry);
        targets[i].SetTexture(entry.pMoved);
        buffer.buffer.SetRenderTargetColor(i, &targets[i].Get());
        cleared |= 1u << i;
    }
    void* pDepth = &agl::record::AllocateTexture(holder, MakeDesc("DepthBuffer", view, agl::TextureFormat::D32_Float), TexturePlace::ReprojectionDepth);
    depthTarget.SetTexture(pDepth);
    buffer.SetSize(agl::record::GetSize(depthTarget.Get()));
    buffer.buffer.SetRenderTargetDepth(&depthTarget.Get());

    agl::RenderBufferClearValues values;
    values.depth = 1.0f;
    for (s32 i = 0; i < count; ++i) {
        SampledViews::Entry& entry = view.pEntry[i];
        buffer.buffer.SetRenderTargetColor(0, &targets[i].Get());
        buffer.Begin(holder, 0, cleared, values);
        if ((entry.flags & SampledViews::Entry::Flag_HasLast) != 0) {
            depth.DrawByCells(holder, entry.texture);
        }
        agl::record::PopTarget(holder);
    }
    WaitForTargets(holder);
    agl::record::FreeTexture(pDepth);
}

void ColorCopyPass::SampledViews::DrawFirst(agl::DrawHolder& holder, u32 viewSlot, agl::TextureSamplerData& texture) {
    if ((flags18 & Flag18_On) == 0) return;
    Entry& entry = *pViews[viewSlot < viewCount ? viewSlot : 0].pEntry;
    agl::record::LocalColorTarget target;
    agl::record::SetTargetTexture(target.Get(), entry.source);
    agl::record::LocalBuffer buffer;
    buffer.buffer.SetRenderTargetColor(0, &target.Get());
    buffer.SetSize(agl::record::GetSize(target.Get()));
    agl::TextureSamplerData* pSource = &texture;
    if ((flags19 & Flag19_Plain) != 0) {
        struct Textures {
            u8 reserved00[0x18] = {};
            agl::TextureSamplerData* pPlain = nullptr;   // +0x18
        };
        pSource = static_cast<const Textures*>(hr_pPrimitiveTextures)->pPlain;
    }

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    agl::record::Apply(state, holder);
    agl::record::SetViewport(buffer.viewport, holder, buffer.buffer);
    agl::record::BeginTargets(buffer.buffer, holder, 0);
    const agl::record::Size size = agl::record::GetSize(target.Get());
    const agl::record::Size sourceSize = GetSize(pSource->shape);
    const f32 scale[2] = {size.width / sourceSize.width, size.height / sourceSize.height};
    agl::record::TextureDraw draw;
    draw.pSampler = pSource;
    draw.pViewport = &buffer.viewport;
    draw.pScale = scale;
    draw.pPosition = engine::pBlitUnkB;   // 0, 0
    agl::record::DrawPlainTexture(holder, draw);
    agl::record::PopTarget(holder);
    WaitForTargets(holder);
}

}  // namespace gsys
