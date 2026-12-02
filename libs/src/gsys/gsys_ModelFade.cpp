#include "gsys/gsys_ModelUnit.h"

namespace gsys {

namespace {

constexpr u32 FadeVariantFlag = ViewEntryFlag::TranslucentBit;

void MarkRebuild(PassMaterialSet& set, s32 material) {
    set.flags |= MaterialSetRebuildFlag;
    set.pMaterials[material].flags |= MaterialFlag::Rebuild;
}

}  // namespace

void SetModelViewAlpha(PassMaterialSet& set, PassUnit& unit, f32 value, s32 material, s32 view) {
    const s32 firstMaterial = material == AllMaterials ? 0 : material;
    const s32 endMaterial = material == AllMaterials ? set.materialCount : material + 1;
    const s32 firstView = view == AllViews ? 0 : view;
    const s32 endView = view == AllViews ? set.viewCount : view + 1;
    for (s32 m = firstMaterial; m < endMaterial; ++m) {
        for (s32 v = firstView; v < endView; ++v) {
            if (unit.SetViewParam(m, v, value)) MarkRebuild(set, m);
        }
    }
}

void SetModelMaterialFade(PassUnit& unit, s32 material, u32 fade, f32 value) {
    PassMaterialSet& set = *unit.pMaterialSet;
    MaterialSetEntry& entry = set.pMaterials[material];
    // a material with a pass of its own (but the indirect one) fades only where it is translucent
    constexpr u32 SpecialPasses = MaterialFlag::InnerMaterial | MaterialFlag::WaterVolume | MaterialFlag::WaterVolumeSurface |
                                  MaterialFlag::InnerMaterialProbe;
    const bool translucent = (set.pViews[material * set.viewCount].flags >> FadeVariantFlag) & 1u;
    if (!translucent && (entry.flags & SpecialPasses)) return;

    const f32 alpha = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
    if (entry.flags & MaterialFlag::IndirectAfterOpa) SetModelVariantFlag(set, material, FadeVariantFlag, alpha != 1.0f, AllViews);
    SetModelViewAlpha(set, unit, alpha, material, AllViews);

    const bool on = fade & 1u;
    if (on == ((entry.state & MaterialState::Fade) != 0)) return;
    entry.state = on ? (entry.state | MaterialState::Fade) : (entry.state & ~MaterialState::Fade);
    MarkRebuild(set, material);
}

}  // namespace gsys
