#include "gsys/gsys_DepthPasses.h"

#include "agl/agl_DepthBufferDraw.h"
#include "gsys/gsys_ViewSteps.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

using agl::DepthBufferDraw;
using agl::DepthLevel;

DepthBufferDraw& GetDepth(RenderPassConfigEntry& entry) { return DepthBufferDraw::Get(entry.depthBuffer); }

void WaitForDepth(agl::DrawHolder& holder) {
    constexpr u32 kDepthThenTextures = 0x12;
    constexpr u32 kL2Cache = 0x100;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? kDepthThenTextures | kL2Cache : kDepthThenTextures);
}

RenderTargetFormat& GetFormat(RenderPassConfigEntry& entry) { return const_cast<RenderTargetFormat&>(*entry.pFormat); }

void DrawFull(RenderPassConfig& config, agl::DrawHolder& holder, RenderPassConfigEntry& entry) {
    const bool adjusts =
        (entry.flags4 & RenderPassConfigEntry::Flag4_HalfFirst) != 0 && (entry.flags8 & RenderPassConfigEntry::Flag8_ReducedTextureB) != 0;
    DepthBufferDraw& depth = GetDepth(entry);
    depth.levels[0].kinds[DepthLevel::Linear].format = config.linearDepthFormat;
    depth.AllocateLinear(holder, 0);
    entry.flags8 |= RenderPassConfigEntry::Flag8_Full;
    GetFormat(entry).drawn.buffer.SetRenderTargetColor(RenderTargetFormat::LinearDepthTarget, &depth.levels[0].GetColorTarget());
    if (adjusts) {
        depth.AllocateAdjust(holder);
        entry.flags8 |= RenderPassConfigEntry::Flag8_Adjust;
    }
    depth.DrawLinear(holder, DepthBufferDraw::Draw_Linear);
}

void DrawBothReduced(RenderPassConfig& config, agl::DrawHolder& holder, RenderPassConfigEntry& entry, u32 viewSlot) {
    const bool usesSecondSampler = (config.flags & RenderPassConfig::Flag_HalfSecondSampler) != 0;
    DrawReducedDepth(config, holder, viewSlot, entry.flags4, usesSecondSampler, false, false);
    if ((entry.flags4 & RenderPassConfigEntry::Flag4_RawQuarter) == 0) return;
    DrawReducedDepth(config, holder, viewSlot, entry.flags4, usesSecondSampler, true, false);
}

}  // namespace

void DrawReducedDepth(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, u32 mask, bool usesSecondSampler, bool isQuarter,
                      bool fromLinear) {
    const u32 linear = isQuarter ? RenderPassConfigEntry::Flag4_LinearQuarter : RenderPassConfigEntry::Flag4_LinearHalf;
    const u32 raw = isQuarter ? RenderPassConfigEntry::Flag4_RawQuarter : RenderPassConfigEntry::Flag4_RawHalf;
    if ((mask & (linear | raw)) == 0) return;
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    DepthBufferDraw& depth = GetDepth(entry);
    const u32 level = isQuarter ? 2 : 1;
    DepthLevel& size = depth.levels[level];
    u32 drawFlags = 0;
    if ((mask & linear) != 0) {
        if (size.kinds[DepthLevel::Linear].pTexture == nullptr) {
            depth.AllocateLinear(holder, level);
            entry.flags8 |= linear;
        }
        drawFlags |= DepthBufferDraw::Draw_Linear;
    }
    if ((mask & raw) == 0) {
        depth.ReleaseRaw(level);
    } else {
        if (size.kinds[DepthLevel::Raw].pTexture == nullptr) {
            depth.AllocateRaw(holder, level, (depth.levels[0].flags & DepthLevel::Flag_GridOption) != 0);
            entry.flags8 |= raw;
        }
        drawFlags |= DepthBufferDraw::Draw_Raw;
    }
    if (usesSecondSampler) drawFlags |= DepthBufferDraw::Draw_SamplerB;
    if (fromLinear) drawFlags |= DepthBufferDraw::Draw_FromLinear;
    depth.Draw(holder, level, drawFlags);
    if (!isQuarter) {
            GetFormat(entry).merged.buffer.SetRenderTargetColor(RenderTargetFormat::LinearDepthTarget, &size.GetColorTarget());
        }
}

void DrawLinearDepths(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot) {
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    if ((entry.flags & RenderPassConfigEntry::Flag_LinearDepth) == 0) return;
    if ((config.flags1c & RenderPassConfig::Flag1c_NoDepthBarrier) == 0) WaitForDepth(holder);

    const bool halfFirst = (entry.flags4 & RenderPassConfigEntry::Flag4_HalfFirst) != 0;
    constexpr u32 kPyramidFlags = DepthBufferDraw::Flag_PyramidHalf | DepthBufferDraw::Flag_PyramidAtHalf;
    DepthBufferDraw& depth = GetDepth(entry);
    depth.flags &= ~kPyramidFlags;
    if ((entry.flags4 & RenderPassConfigEntry::Flag4_RawHalf) != 0) depth.flags |= DepthBufferDraw::Flag_PyramidHalf;
    if ((entry.flags4 & (RenderPassConfigEntry::Flag4_RawHalf | RenderPassConfigEntry::Flag4_LinearHalf)) != 0) {
        depth.flags |= DepthBufferDraw::Flag_PyramidAtHalf;
    }
    if (halfFirst) DrawBothReduced(config, holder, entry, viewSlot);
    if ((entry.flags4 & RenderPassConfigEntry::Flag4_LinearFull) != 0) DrawFull(config, holder, entry);
    if (!halfFirst) DrawBothReduced(config, holder, entry, viewSlot);
}

void SunOcclusion::Clear(agl::DrawHolder& holder) const {
    for (u32 i = 0; i < viewCount; ++i) {
        const agl::ShaderProgram& program = *pPrograms->pVariations->pPrograms;
        agl::record::BindProgram(holder, program);
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(holder, pViews[i].occlusion, program.pStorageLocations[0].location, 0);
        nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, 1, 1, 1);
    }
}

}  // namespace gsys
