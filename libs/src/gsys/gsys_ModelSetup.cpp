#include <cstring>

#include "gsys/gsys_ModelUnit.h"

namespace gsys {

namespace {

constexpr char ShadowAlphaParam[] = "p_shadow_alpha";
/// PassMaterialSet::summary bit 5 or passFlagsAny bits 0..6: the unit links to the setup
constexpr u32 SummaryLinkBit = 1u << 5;
constexpr u16 PassFlagsLinkMask = 0x7fu;
/// The setup's member the unit links to (meaning unknown)
constexpr u64 SetupLinkOffset = 8;

void MarkViewCaches(PassMaterialSet& set) {
    for (u32 v = 0; v < set.viewCount; ++v) set.pViewCaches[ViewCacheStride * v + ViewCacheRebuildOffset] |= 1u;
}

void MarkFarShape(PassShape& shape) {
    shape.flags = static_cast<u16>((shape.flags & ShapeKindKeep) | ShapeKindFar);
    if (shape.pUnit == nullptr) return;
    if (PassMaterialSet* pSet = shape.pUnit->pMaterialSet) MarkViewCaches(*pSet);
}

}  // namespace

void SetupModelCascadeMasks(PassUnit& unit, ModelUnit& model, bool cascadeMasks, const ShadowQuality& q,
                            const f32 box[6]) {
    if (!cascadeMasks) return;
    BuildModelCascadeMask(q, unit, box);
    u32 infoFlags = unit.pInfo->flags;
    if (!(infoFlags & UnitInfoFlag::PassFlag0)) return;
    PassMaterialSet& set = *unit.pMaterialSet;
    if (set.materialCount != 0) {
        for (u32 m = 0; m < set.materialCount; ++m) {
            MaterialSetEntry& e = set.pMaterials[m];
            if (e.passFlags & 1u) continue;
            e.passFlags = static_cast<u16>(e.passFlags | 1u);
            set.flags |= MaterialSetRebuildFlag;
            e.flags |= MaterialFlag::Rebuild;
        }
        infoFlags = unit.pInfo->flags;
    }
    if (!(infoFlags & UnitInfoFlag::ShadowAlpha)) return;
    const s32 count = unit.GetMaterialCount();
    for (s32 m = 0; m < count; ++m) SetModelMaterialFade(unit, m, 0, 0.0f);
    SetModelUnitMaterialParamByName(model, count, 0.0f, ShadowAlphaParam);
}

void FinishModelInstanceSetup(const u8* pSetup, PassUnit& unit) {
    PassMaterialSet& set = *unit.pMaterialSet;
    set.unk18 = 0;
    if (set.flags & MaterialSetRebuildFlag) {
        BuildModelShapePassBits(set, unit);
        set.flags = static_cast<u8>(set.flags & ~MaterialSetRebuildFlag);
        MarkViewCaches(set);
    }
    const PassMaterialSet& s = *unit.pMaterialSet;
    const bool link = (s.summary & SummaryLinkBit) || (s.passFlagsAny & PassFlagsLinkMask);
    unit.pSetupLink = link ? pSetup + SetupLinkOffset : nullptr;
    const u32 infoFlags = unit.pInfo->flags;

    PassUnit* pModel = unit.AsModelUnit();
    if (pModel == nullptr) return;
    const s32 count = pModel->GetShapeCount();
    const bool allFar = (infoFlags & UnitInfoFlag::FarActor) != 0;
    for (s32 k = 0; k < count; ++k) {
        PassShape* pShape = pModel->GetShape(k);
        if (pShape == nullptr) continue;
        const MaterialResource* pRes = pShape->pMaterialResource;
        if (allFar) {
            // (I: the engine asks for the option even when every item is far, its answer unused)
            (void)GetMaterialOptionBool(pRes, FarMaterialOption);
            MarkFarShape(*pShape);
        } else {
            const u8 kind = pRes->unk15b;   // (read before the option)
            if ((GetMaterialOptionBool(pRes, FarMaterialOption) & 1u) || kind == MaterialResource::kFar) {
                MarkFarShape(*pShape);
            }
        }
    }
}

}  // namespace gsys
