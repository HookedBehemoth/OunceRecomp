#include "gsys/gsys_Reprojection.h"

#include "agl/agl_LocalTargets.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

using SampledViews = ColorCopyPass::SampledViews;
using engine::TexturePlace;

constexpr u32 kDepthBit = 1u << 8;   // of a buffer's targets to clear

agl::DynamicTextureDesc MakeDesc(const char* pName, const SampledViews::View& view, u32 format) {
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

void WaitForTargets(agl::DrawHolder& holder) {
    constexpr u32 kTargetsThenTextures = 0x12;
    constexpr u32 kL2Cache = 0x100;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? kTargetsThenTextures | kL2Cache : kTargetsThenTextures);
}

}  // namespace

void DrawReprojection(SampledViews& views, agl::DrawHolder& holder, u32 viewSlot, agl::DepthBufferDraw& depth) {
    constexpr u32 kDepthFormat = 0x5c;
    SampledViews::View& view = views.pViews[viewSlot < views.viewCount ? viewSlot : 0];
    if (view.entryCount == 0) return;
    agl::record::LocalBuffer buffer;
    agl::record::LocalColorTarget targets[agl::RenderBuffer::ColorTargetCount];
    agl::record::LocalDepthTarget depthTarget;
    const s32 count = static_cast<s32>(std::min<u32>(view.entryCount, agl::RenderBuffer::ColorTargetCount));
    u32 cleared = kDepthBit;
    for (s32 i = 0; i < count; ++i) {
        SampledViews::Entry& entry = view.pEntry[i];
        AllocateMoved(holder, view, entry);
        targets[i].SetTexture(entry.pMoved);
        buffer.buffer.SetRenderTargetColor(i, &targets[i].Get());
        cleared |= 1u << i;
    }
    void* pDepth = &agl::record::AllocateTexture(holder, MakeDesc("DepthBuffer", view, kDepthFormat), TexturePlace::ReprojectionDepth);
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
            depth.DrawByCells(holder, reinterpret_cast<agl::TextureSampler&>(entry.texture));
        }
        agl::record::PopTarget(holder);
    }
    WaitForTargets(holder);
    agl::record::FreeTexture(pDepth);
}

}  // namespace gsys
