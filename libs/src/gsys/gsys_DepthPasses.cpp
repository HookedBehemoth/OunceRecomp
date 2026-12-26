#include "gsys/gsys_DepthPasses.h"

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_LocalTargets.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ViewSteps.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

using agl::DepthBufferDraw;
using agl::DepthLevel;

DepthBufferDraw& GetDepth(RenderPassConfigEntry& entry) { return DepthBufferDraw::Get(entry.depthBuffer); }

void WaitForDepth(agl::DrawHolder& holder) {
    constexpr u32 kDepthThenTextures = 0x12;
    constexpr u32 kL2Cache = 0x100;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(takesL2 ? kDepthThenTextures | kL2Cache : kDepthThenTextures);
}

RenderTargetFormat& GetFormat(RenderPassConfigEntry& entry) { return *entry.pFormat; }

void DrawFull(RenderPassConfig& config, agl::DrawHolder& holder, RenderPassConfigEntry& entry) {
    const bool adjusts =
        NN_UTIL_HAS_ANY(entry.flags4, DepthSizeAskFlag::EdgeAdjust) && NN_UTIL_HAS_ANY(entry.flags8, DepthSizeFlag::LinearHalf);
    DepthBufferDraw& depth = GetDepth(entry);
    depth.levels[0].kinds[DepthLevel::Linear].format = config.linearDepthFormat;
    depth.AllocateLinear(holder, 0);
    entry.flags8 = entry.flags8 | DepthSizeFlag::LinearFull;
    GetFormat(entry).drawn.buffer.SetRenderTargetColor(RenderTargetFormat::LinearDepthTarget, &depth.levels[0].GetColorTarget());
    if (adjusts) {
        depth.AllocateAdjust(holder);
        entry.flags8 = entry.flags8 | DepthSizeFlag::Adjust;
    }
    depth.DrawLinear(holder, DepthBufferDraw::Draw_Linear);
}

/// The full size's linear depth allocated in the format and made the format's linear depth target; drawn as the
/// flags ask (Draw_Clear: cleared first), or (drawFlags 0) cleared to 1.0 alone (f_836c42b0, f_836c4360)
void PrepareFullLinear(RenderPassConfig& config, agl::DrawHolder& holder, RenderPassConfigEntry& entry, u32 drawFlags) {
    DepthBufferDraw& depth = GetDepth(entry);
    depth.levels[0].kinds[DepthLevel::Linear].format = config.linearDepthFormat;
    depth.AllocateLinear(holder, 0);
    entry.flags8 = entry.flags8 | DepthSizeFlag::LinearFull;
    agl::RenderTargetColor& target = depth.levels[0].GetColorTarget();
    GetFormat(entry).drawn.buffer.SetRenderTargetColor(RenderTargetFormat::LinearDepthTarget, &target);
    if (drawFlags != 0) {
        depth.Draw(holder, 0, drawFlags);
        return;
    }
    constexpr u32 kColor0 = 1u << 0;
    agl::record::LocalBuffer targets;
    targets.buffer.SetRenderTargetColor(0, &target);
    targets.SetSize(agl::record::GetSize(target));
    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) {
        for (f32& channel : color) channel = 1.0f;
    }
    values.depth = 1.0f;
    targets.Begin(holder, kColor0, kColor0, values);
    agl::record::PopTarget(targets.buffer, holder);
}

void DrawBothReduced(RenderPassConfig& config, agl::DrawHolder& holder, RenderPassConfigEntry& entry, u32 viewSlot) {
    const auto asked = [&] { return static_cast<DepthSizeFlag>(entry.flags4); };
    const bool usesSecondSampler = NN_UTIL_HAS_ANY(config.flags, RenderPassConfigFlag::HalfSecondSampler);
    DrawReducedDepth(config, holder, viewSlot, asked(), usesSecondSampler, false, false);
    if (!NN_UTIL_HAS_ANY(entry.flags4, DepthSizeAskFlag::RawQuarter)) return;
    DrawReducedDepth(config, holder, viewSlot, asked(), usesSecondSampler, true, false);
}

}  // namespace

void DrawReducedDepth(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, DepthSizeFlag mask, bool usesSecondSampler, bool isQuarter,
                      bool fromLinear) {
    const DepthSizeFlag linear = isQuarter ? DepthSizeFlag::LinearQuarter : DepthSizeFlag::LinearHalf;
    const DepthSizeFlag raw = isQuarter ? DepthSizeFlag::RawQuarter : DepthSizeFlag::RawHalf;
    if (!NN_UTIL_HAS_ANY(mask, linear | raw)) return;
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    DepthBufferDraw& depth = GetDepth(entry);
    const u32 level = isQuarter ? 2 : 1;
    DepthLevel& size = depth.levels[level];
    u32 drawFlags = 0;
    if (NN_UTIL_HAS_ANY(mask, linear)) {
        if (size.kinds[DepthLevel::Linear].pTexture == nullptr) {
            depth.AllocateLinear(holder, level);
            entry.flags8 = entry.flags8 | linear;
        }
        drawFlags |= DepthBufferDraw::Draw_Linear;
    }
    if (!NN_UTIL_HAS_ANY(mask, raw)) {
        depth.ReleaseRaw(level);
    } else {
        if (size.kinds[DepthLevel::Raw].pTexture == nullptr) {
            depth.AllocateRaw(holder, level, (depth.levels[0].flags & DepthLevel::Flag_GridOption) != 0);
            entry.flags8 = entry.flags8 | raw;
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
    if (!NN_UTIL_HAS_ANY(entry.flags, RenderPassConfigEntryFlag::LinearDepth)) return;
    if (!NN_UTIL_HAS_ANY(config.flags1c, RenderPassConfigOption::NoDepthBarrier)) WaitForDepth(holder);

    const bool halfFirst = NN_UTIL_HAS_ANY(entry.flags4, DepthSizeAskFlag::EdgeAdjust);
    constexpr u32 kPyramidFlags = DepthBufferDraw::Flag_PyramidHalf | DepthBufferDraw::Flag_PyramidAtHalf;
    DepthBufferDraw& depth = GetDepth(entry);
    depth.flags &= ~kPyramidFlags;
    if (NN_UTIL_HAS_ANY(entry.flags4, DepthSizeAskFlag::RawHalf)) depth.flags |= DepthBufferDraw::Flag_PyramidHalf;
    if (NN_UTIL_HAS_ANY(entry.flags4, DepthSizeAskFlag::RawHalf | DepthSizeAskFlag::LinearHalf)) {
        depth.flags |= DepthBufferDraw::Flag_PyramidAtHalf;
    }
    if (halfFirst) DrawBothReduced(config, holder, entry, viewSlot);
    if (NN_UTIL_HAS_ANY(entry.flags4, DepthSizeAskFlag::LinearFull)) DrawFull(config, holder, entry);
    if (!halfFirst) DrawBothReduced(config, holder, entry, viewSlot);
}

namespace {

/// The view's texture table slots the linear depths are in
enum class LinearDepthSlot : s32 {
    Full = 20,
    Half = 21,
};

void SetDepthTexture(RmViewRecord& view, LinearDepthSlot slot, const agl::TextureSamplerData* pTexture) {
    view.SetTexture(nn::util::ToUnderlying(slot), pTexture);
}

}  // namespace

void DrawLinearDepthSteps(RenderPipelineDeferred& deferred, agl::DrawHolder& holder, LinearDepthPoint point,
                          RmViewRecord& view) {
    constexpr ViewTarget kSizeTargets = ViewTarget::LinearFull | ViewTarget::LinearHalf | ViewTarget::RawHalf | ViewTarget::RawQuarter;
    constexpr ViewTarget kHalfTargets = ViewTarget::LinearHalf | ViewTarget::LinearQuarter;
    // flags8 has a bit for each size made in the frame, those of flags4 that ask for it
    constexpr DepthSizeFlag kMadeHalf = DepthSizeFlag::LinearHalf;
    constexpr DepthSizeFlag kMadeQuarter = DepthSizeFlag::LinearQuarter;
    constexpr DepthSizeFlag kMadeRawHalf = DepthSizeFlag::RawHalf;
    constexpr DepthSizeFlag kHalfMask = DepthSizeFlag::LinearHalf | DepthSizeFlag::RawHalf;
    constexpr DepthSizeFlag kQuarterMask = DepthSizeFlag::LinearQuarter | DepthSizeFlag::RawQuarter;

    RenderPassConfig& config = *deferred.pPassConfig;
    const RenderPipeline& pipeline = GetPipelineOfDeferred(deferred);
    const bool fromLinear = NN_UTIL_HAS_ANY(pipeline.depthFlags, PipelineDepthFlag::ReducedFromLinear);
    RenderPassConfigEntry& entry = config.GetEntry(view.viewSlot);
    const DepthSizeFlag made = entry.flags8;
    const auto full = [&] { return &GetDepth(entry).levels[0].kinds[DepthLevel::Linear].samplers[0]; };
    const auto half = [&] { return &GetDepth(entry).levels[1].kinds[DepthLevel::Linear].samplers[0]; };
    const bool clears = NN_UTIL_HAS_ANY(pipeline.depthFlags, PipelineDepthFlag::ClearLinearDepth);
    const u32 clear = clears ? DepthBufferDraw::Draw_Clear : 0u;
    const u32 fullFlags = DepthBufferDraw::Draw_Linear | clear;

    switch (point) {
    case LinearDepthPoint::Early:
        PrepareFullLinear(config, holder, entry, 0);
        SetDepthTexture(view, LinearDepthSlot::Full, full());
        return;
    case LinearDepthPoint::Full:
        if (NN_UTIL_HAS_ANY(made, DepthSizeFlag::LinearFull)) return;
        PrepareFullLinear(config, holder, entry, fullFlags);
        SetDepthTexture(view, LinearDepthSlot::Full, full());
        return;
    case LinearDepthPoint::Sizes:
        if (!NN_UTIL_HAS_ANY(made, DepthSizeFlag::LinearFull)) {
            PrepareFullLinear(config, holder, entry, fullFlags);
            SetDepthTexture(view, LinearDepthSlot::Full, full());
        }
        if (!NN_UTIL_HAS_ANY(made, kMadeHalf)) {
            DrawReducedDepth(config, holder, view.viewSlot, kHalfMask, false, false, fromLinear);
            SetDepthTexture(view, LinearDepthSlot::Half, half());
        }
        if (NN_UTIL_HAS_ANY(made, kMadeQuarter)) return;
        DrawReducedDepth(config, holder, view.viewSlot, kQuarterMask, false, true, true);
        return;
    case LinearDepthPoint::RawHalf:
        if (NN_UTIL_HAS_ANY(made, kMadeRawHalf)) return;
        DrawReducedDepth(config, holder, view.viewSlot, DepthSizeFlag::RawHalf, false, false, fromLinear);
        return;
    case LinearDepthPoint::Rest:
    case LinearDepthPoint::All:
        break;
    default:
        return;
    }

    ViewTarget freed = kSizeTargets;
    if (point != LinearDepthPoint::All && NN_UTIL_HAS_ANY(made, DepthSizeFlag::LinearFull)) {
        freed = freed & ~ViewTarget::LinearFull;
        entry.flags4 = entry.flags4 & ~DepthSizeAskFlag::LinearFull;
    }
    if (point != LinearDepthPoint::All && NN_UTIL_HAS_ANY(made, kMadeHalf)) {
        freed = freed & ~kHalfTargets;
        entry.flags4 = entry.flags4 & ~DepthSizeAskFlag::LinearHalf;
    }
    config.FreeTargets(view.viewSlot, freed);
    DrawLinearDepths(config, holder, view.viewSlot);

    // (the game's function also makes text for a debug view here, which nothing reads)
    const DepthSizeFlag nowMade = entry.flags8;
    const agl::TextureSamplerData* pDepth = nullptr;
    if (NN_UTIL_HAS_ANY(nowMade, DepthSizeFlag::LinearFull)) {
        pDepth = full();
    } else if (NN_UTIL_HAS_ANY(nowMade, kMadeHalf)) {
        pDepth = half();
    }
    if (pDepth != nullptr) {
        SetDepthTexture(view, LinearDepthSlot::Full, pDepth);
        SetDepthTexture(view, LinearDepthSlot::Half, pDepth);
    }
    if (NN_UTIL_HAS_ANY(nowMade, kMadeHalf)) SetDepthTexture(view, LinearDepthSlot::Half, half());
}

void SunOcclusion::Clear(agl::DrawHolder& holder) const {
    for (u32 i = 0; i < viewCount; ++i) {
        const agl::ShaderProgram& program = *pPrograms->pVariations->pPrograms;
        agl::record::BindProgram(program, holder);
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(pViews[i].occlusion, holder, program.pStorageLocations[0].location, 0);
        nn::gfx::CommandBuffer(holder.pCommands).Dispatch(1, 1, 1);
    }
}

}  // namespace gsys
