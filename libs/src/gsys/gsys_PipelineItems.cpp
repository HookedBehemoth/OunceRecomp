#include "gsys/gsys_PipelineItems.h"

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_OcclusionQuery.h"
#include "agl/agl_RenderTarget.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_VfxDraw.h"
#include "gsys/gsys_XluZPrePass.h"

namespace gsys {

namespace {

constexpr u32 kJobFlag_TextureHandles = 1u << 7;
constexpr u8 kViewFlag_QueriesDrawn = 1u << 0;

/// JobContext::passByte: when the grid's dispatch is made
constexpr u8 kPassByte_Draw = 0;
constexpr u8 kPassByte_DepthOnly = 2;
constexpr u8 kPassByte_WithWater = 3;

agl::DrawHolder& HolderOf(const JobContext& ctx) { return *reinterpret_cast<agl::DrawHolder*>(ctx.job); }

RenderPassConfigEntry& GetEntry(RenderPassConfig& config, u32 view) { return config.GetEntry(view); }

bool HasWater(const RenderPassConfigEntry& entry) {
    constexpr u32 kSurfaceBits = 0x1f;
    const auto& water = *reinterpret_cast<const VfxWaterObject*>(entry.pFormat);
    return ((water.surfaceMaskA | water.surfaceMaskB) & kSurfaceBits) != 0;
}

void DispatchDepthGrid(RenderPipeline& pipeline, const JobContext& ctx) {
    RenderPassConfigEntry& entry = GetEntry(*pipeline.pPassConfig, ctx.viewSlot);
    const bool isDepthOnly = ctx.passByte == kPassByte_DepthOnly;
    const bool hasWater = HasWater(entry);
    const bool isNow = isDepthOnly || (hasWater ? ctx.passByte == kPassByte_WithWater : ctx.passByte == kPassByte_Draw);
    if (!isNow) return;
    agl::DrawHolder& holder = HolderOf(ctx);
    agl::DepthBufferDraw& depth = agl::DepthBufferDraw::Get(entry.depthBuffer);
    const bool readsTable = (ctx.flags & kJobFlag_TextureHandles) != 0;
    // A render job cannot dispatch: the list that calls it does
    if ((engine::GetCalls().job_keep_grid(holder.pCommands, &depth, !isDepthOnly ? 1u : 0u, readsTable ? 1u : 0u) & 1) != 0) return;
    depth.DispatchNearest(holder, !isDepthOnly, readsTable);
}

void DrawXluDepth(RenderPipeline& pipeline, RmViewRecord& view, const JobContext& ctx) {
    constexpr u32 kItems = 1u << 15;
    constexpr u32 kPresent = 3u << 15;
    if (pipeline.pOptions->xluZPrePass != 1) return;
    const u32 set = static_cast<u32>(static_cast<s32>(view.queueSet));
    const ModelView& models = pipeline.pQueueSets[set < pipeline.queueSetCount ? set : 0u];
    const auto& groups = reinterpret_cast<const XluZPrePassGroups&>(models.materialGroups);
    const auto hasItems = [](const RenderQueue& queue) { return queue.recordCount >= 1 && (queue.presentMask & kPresent) != 0; };
    if (!hasItems(*groups.list.pFirst) && !hasItems(*groups.list.pSecond)) return;
    DrawXluZPrePass(groups, HolderOf(ctx), view, kItems, (ctx.flags & kJobFlag_TextureHandles) != 0,
                    reinterpret_cast<PassInlineArg*>(ctx.unk178), XluZPrePassCamera::First);
}

}  // namespace

void ViewItemRenderer::DrawXluDecals(agl::DrawHolder& holder, u32 view, RenderPassConfig& config, const JobContext* pJob) const {
    constexpr usize kVirtual_Draw = 0x10 / 8;
    constexpr u32 kTexture_RawDepth = 0x13;
    constexpr u32 kTexture_LinearDepth = 0x14;
    constexpr u32 kTexture_HalfLinearDepth = 0x15;
    constexpr s32 kNoHandle = -1;
    if (pXluDecals == nullptr || pOptions->xluDecals != 1 || pOptions->decals != 1) return;
    const XluDecals& decals = *pXluDecals;
    if ((decals.flags & XluDecals::Flag_Off) != 0 || decals.count < 1) return;

    const bool readsLinear = (decals.flags & XluDecals::Flag_LinearDepth) != 0;
    const bool isHalf = pDecalRenderer->level == 1;
    auto& depth = agl::DepthBufferDraw::Get(GetEntry(config, view).depthBuffer);
    agl::DepthLevel& level = depth.levels[isHalf ? 1 : 0];
    const agl::RegisteredTextureData* pTexture =
        readsLinear ? &level.kinds[agl::DepthLevel::Linear].samplers[0]
                    : &depth.levels[0].kinds[agl::DepthLevel::Raw].samplers[agl::DepthLevel::Sampler_A];
    s32 handle = kNoHandle;
    u64 handles = 0;
    if (pJob != nullptr && (pJob->flags & kJobFlag_TextureHandles) != 0) {
        const u32 slot = !readsLinear ? kTexture_RawDepth : isHalf ? kTexture_HalfLinearDepth : kTexture_LinearDepth;
        pTexture = static_cast<const agl::RegisteredTextureData*>(pJob->pPass->pTextures[slot]);
        handle = static_cast<s8>(pJob->pPass->textureHandles[slot].handle);
        handles = pJob->tableItem;
    }

    if (pDecalRenderer->isOn != 1) return;
    DecalRenderer::Record& record = pDecalRenderer->pRecords[view < pDecalRenderer->recordCount ? view : 0u];
    for (s32 i = 0; i < decals.count; ++i) {
        if (pTexture != nullptr) record.depth.Show(*pTexture);
        void* pItem = decals.ppItems[i];
        if (pItem == nullptr) continue;
        engine::GetCalls().xlu_decal_draw(engine::GetVirtual(pItem, kVirtual_Draw), pItem, &holder, view, &level.GetDepthTarget(),
                                          &record.depth, pDecalRenderer->level, handle, handles);
    }
}

void DrawPipelineItem(RenderPipeline& pipeline, u32 kind, JobContext& ctx) {
    const u32 slot = ctx.viewSlot;
    if (kind == PipelineItem::DepthGrid) {
        DispatchDepthGrid(pipeline, ctx);
        return;
    }
    RmViewRecord& view = pipeline.pViews[slot < static_cast<u32>(pipeline.viewCount) ? slot : 0u];
    if (kind == PipelineItem::OcclusionQueries) {
        if ((view.viewFlags & kViewFlag_QueriesDrawn) != 0) return;
        static_cast<agl::OcclusionQuerySet*>(pipeline.pObject3b70)->DrawTests(HolderOf(ctx), view.viewSlot);
        view.viewFlags |= kViewFlag_QueriesDrawn;
    } else if (kind == PipelineItem::XluDepth) {
        pipeline.itemRenderer.DrawXluDecals(HolderOf(ctx), slot, *pipeline.pPassConfig, &ctx);
        DrawXluDepth(pipeline, view, ctx);
    }
}

}  // namespace gsys
