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

void MarkMaterialRecords(SetupMaterialSet& set) {
    // (I: a do-while; the caller tests the count first)
    for (u32 i = 0; i < set.recordCount; ++i) set.pRecords[i].flags |= SetupMaterialRecord::Dirty;
}

/// The runs a shape's item takes in a view's run buffer: LOD 0's submesh count (Lod0RunsOnly) or the most of any
/// LOD, halved rounding up when the shape has one LOD or none
u32 GetShapeRunCount(const ShapeFile& shape) {
    s32 most = 0;
    if (shape.flags & ShapeFileFlag::Lod0RunsOnly) {
        most = shape.pLods[0].submeshCount;
    } else {
        for (u32 l = 0; l < shape.lodCount; ++l) {
            const s32 c = shape.pLods[l].submeshCount;
            if (c > most) most = c;
        }
    }
    if (shape.lodCount <= 1) most = static_cast<s32>((static_cast<u32>(most) + 1) >> 1);
    return static_cast<u32>(most);
}

/// The setup's value for the unit's +0x2dc
constexpr f32 SetupUnk2dc = 0.1f;

}  // namespace

void FinishModelUnitItems(SetupUnit& unit, const ModelInitRecord& record, SetupAllocContext* pCtx) {
    if (record.pInstancing) unit.CreateInstancing(record.pInstancing, pCtx);

    const u32 count = unit.shapeCount;   // (read once)
    const bool viewLists = record.viewLists != 0;
    s32 lodLimit = 1;
    if (count != 0) {
        bool queries = false;
        for (u32 k = 0; k < count; ++k) {
            SetupShapeItem* pItem = unit.ppItems[k];
            if (pItem == nullptr) pItem = unit.CreateShapeItem(static_cast<s32>(k), pCtx->pAllocator);
            const ShapeFile& shape = *unit.pShapeEntries[k].pShape;
            const u8 limit = shape.pResource->lodLimit;
            if (limit > lodLimit) lodLimit = limit;
            if (pItem == nullptr) continue;
            pItem->lodLimitBits = static_cast<u16>((pItem->lodLimitBits & ~SetupShapeItem::LodLimitField) |
                                                   (static_cast<u32>(limit) << SetupShapeItem::LodLimitShift));
            SetupUnit* pOwner = pItem->pModel;
            if (pOwner && pOwner->pMaterialSet && pOwner->pMaterialSet->recordCount != 0) {
                MarkMaterialRecords(*pOwner->pMaterialSet);
            }
            if (shape.lodCount != 0 && pItem->GetSubmeshCount(0) >= 2) {
                unit.unitFlags |= SetupUnitFlag::SubmeshPaths;
                pItem->pathFlags |= ItemPathFlag::SubmeshesA;
                if (viewLists) pItem->pathFlags |= ItemPathFlag::ViewList;
            }
            if (pItem->pOcclusionQuery) queries = true;
            if (record.unk1b == 1) pItem->pathFlags |= ItemPathFlag::Record1b;
        }
        if (queries) unit.queryFlags |= SetupQueryFlag::OcclusionQuery;
    }
    unit.SetLodLimit(static_cast<u32>(lodLimit));
    if (!(unit.unitFlags & SetupUnitFlag::SubmeshPaths) || !viewLists) return;

    // the per-view lists and run buffers
    unit.queryFlags |= SetupQueryFlag::ViewLists;
    for (u32 k = 0; k < count; ++k) {
        if (SetupShapeItem* pItem = unit.ppItems[k]) AllocShapeItemViewLists(*pItem, pCtx->pAllocator);
    }
    for (s32 v = 0; v < unit.GetViewCount(); ++v) {
        u8* pRuns = unit.AllocViewRunBuffer(pCtx->pAllocator);
        const s32 items = unit.GetShapeItemCount();   // (once per view)
        for (s32 k = 0; k < items; ++k) {
            SetupShapeItem* pItem = unit.ppItems[k];
            if (pItem == nullptr) continue;
            if (pItem->pViewLists) pItem->pViewLists[v].pRuns = pRuns;
            const u32 runs = GetShapeRunCount(*unit.pShapeEntries[k].pShape);
            pRuns += static_cast<u64>(runs) * SubmeshRunSize + SubmeshRunSize;
        }
    }
}

void SetupModelOccluderFlags(u32 indexBound, SetupUnit& model, SetupUnit& unit, ModelInfo& info, bool recordBit9Set) {
    const s32 count = unit.GetShapeItemCount();   // (read once)
    const u32 minIndices = indexBound * 3;        // (wraps as the engine's)
    for (s32 k = 0; k < count; ++k) {
        SetupShapeItem* pItem = unit.ppItems[k];
        if (pItem == nullptr) continue;
        pItem->pathFlags &= ~ItemPathFlag::OccluderSubmeshes;
        const ShapeFile& shape = *unit.pShapeEntries[k].pShape;
        if (shape.skinned) continue;
        SetupShapeItem* pOther = model.GetShapeItemB(k);
        if (pOther == nullptr || pOther->GetSubmeshCount(0) < 2) continue;
        // (both options read before the record)
        const MaterialResource* pSource = unit.GetMaterial(pItem->materialIndex)->pHolder->pOptionSource;
        const u32 inner = GetMaterialOptionBool(pSource, InnerMaterialOption);
        const u32 probe = GetMaterialOptionBool(pSource, InnerMaterialProbeOption);
        const u16 m = pItem->materialIndex;
        ModelInfoRecord& rec = info.pRecords[info.recordCount > m ? m : 0];
        if (!(rec.flags & ModelInfoRecord::OccluderAllowed)) continue;
        if ((inner | probe) & 1u) continue;
        if (minIndices > shape.pLods[0].indexCount) continue;
        pItem->pathFlags |= ItemPathFlag::OccluderSubmeshes;
        rec.flags |= ModelInfoRecord::Occluder;
    }

    u16 flags = unit.unitFlags;
    const bool off = !recordBit9Set;
    if (((flags & SetupUnitFlag::CellOffsetOff) != 0) != off) {
        flags = static_cast<u16>((flags & ~SetupUnitFlag::CellOffsetOff) | (off ? SetupUnitFlag::CellOffsetOff : 0));
        unit.unitFlags = flags;
        unit.state |= SetupUnitState::CellOffsetChanged;
    }
    unit.unk2dc = SetupUnk2dc;
    if (recordBit9Set) unit.unitFlags = static_cast<u16>(flags | SetupUnitFlag::SubmeshPaths);
}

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
