
#include "nn/util/util_Math.h"
#include "tera/tera_Height.h"

namespace tera {
namespace {

constexpr u32 kViewMeshResolution[5] = {4, 8, 16, 32, 64};

void RangesTail(DrawView* view, const f32 ratios[32]) {
    for (s32 i = 0; i < view->stages.size(); i++) {
        LodRanges* ranges = GroundStage::GetStageRanges(view->stages[i]);
        LodRangesScale(ranges, ratios, view->stage_range_scale);
    }
    view->SelectViewMeshes();
    view->flags = view->flags | DrawViewFlag::RangesSet;
}

}  // namespace

void DrawView::SelectViewMeshes() {
    const u32 res = params.resolution;
    SelectMeshes(meshes, res <= 4 ? kViewMeshResolution[res] : 16u);
    StoreResolution(res);
}

void LodRatios(f32 out[32], f32 m, f32 h) {
    // Level k's range ends at h^k and starts m of the way from level k+1's start to its own end.
    f32 end[16];
    end[0] = 1.0f;
    for (s32 k = 1; k < 16; k++) end[k] = h * end[k - 1];
    out[30] = 0.0f;
    out[31] = end[15];
    f32 start = end[14] * m;
    out[28] = start;
    out[29] = end[14];
    for (s32 k = 13; k >= 1; k--) {
        start = nn::util::math::fma(end[k] - start, m, start);
        out[2 * k] = start;
        out[2 * k + 1] = end[k];
    }
    out[0] = nn::util::math::fma(1.0f - start, m, start);
    out[1] = 1.0f;
}

void LodRangesScale(LodRanges* ranges, const f32 ratios[32], f32 f) {
    const f32 s = f * ranges->base;
    for (s32 i = 0; i < 16; i++) {
        ranges->levels[i].start = s * ratios[2 * i];
        ranges->levels[i].end = s * ratios[2 * i + 1];
    }
}

void ViewRangesUpdate(DrawView* view, u32 arg) {
    if (!(arg & 1)) {
        view->flags = view->flags | DrawViewFlag::RangesDirty;
        return;
    }
    f32 ratios[32];
    LodRatios(ratios, view->lod_split, 0.5f);
    LodRangesScale(&view->ranges, ratios, 1.0f);
    RangesTail(view, ratios);
}

void ViewSetSize(DrawView* view, const Scene* scene, f32 size) {
    const f32 base = 2.0f * (scene->root_size * scene->world_scale);
    view->ranges.base = base;
    if (size > 0.0f) {
        view->ranges.leaf_size = size;
        for (s32 i = 0; i < view->stages.size(); i++) {
            LodRanges* ranges = GroundStage::GetStageRanges(view->stages[i]);
            ranges->base = base;
            ranges->leaf_size = size;
        }
    } else {
        for (s32 i = 0; i < view->stages.size(); i++) GroundStage::GetStageRanges(view->stages[i])->base = base;
    }
    f32 ratios[32];
    LodRatios(ratios, view->lod_split, 0.5f);
    LodRangesScale(&view->ranges, ratios, 1.0f);
    RangesTail(view, ratios);
}

}  // namespace tera
