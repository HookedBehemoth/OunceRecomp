#include <cstring>

#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

namespace {

constexpr char ShadowAlphaParam[] = "p_shadow_alpha";
/// PassMaterialSet::summary bit 5 or passFlagsAny bits 0..6: the unit links to the setup
constexpr u32 SummaryLinkBit = 1u << 5;
constexpr u16 PassFlagsLinkMask = 0x7fu;
/// The setup's member the unit links to (meaning unknown)
constexpr u64 SetupLinkOffset = 8;

void MarkViewCaches(PassMaterialSet& set) {
    set.RebuildViewCaches();
}

void MarkFarShape(PassShape& shape) {
    shape.flags = static_cast<u16>((shape.flags & ShapeKindKeep) | ShapeKindFar);
    if (shape.pUnit == nullptr) return;
    if (PassMaterialSet* pSet = shape.pUnit->pMaterialSet) MarkViewCaches(*pSet);
}

}  // namespace

/// The runs a shape's item takes in a view's run buffer: LOD 0's submesh count (every LOD has the same submeshes) or
/// the most of any LOD, halved rounding up when the shape has one LOD or none
u32 GetShapeRunCount(const nn::g3d::ResShape& shape) {
    s32 most = 0;
    if (shape.flags & nn::g3d::ResShape::Flag_SubMeshBoundaryConsistent) {
        most = shape.pMeshArray[0].submeshCount;
    } else {
        for (u32 l = 0; l < shape.meshCount; ++l) {
            const s32 c = shape.pMeshArray[l].submeshCount;
            if (c > most) most = c;
        }
    }
    if (shape.meshCount <= 1) most = static_cast<s32>((static_cast<u32>(most) + 1) >> 1);
    return static_cast<u32>(most);
}

namespace {

/// The LOD count from which the distance is scaled down
constexpr s32 ScaledLodCount = 3;
/// The offset's scale, the distance's extra scale past ScaledLodCount
constexpr f32 ManyLodsScale = 0.3f;
constexpr f32 ManyLodsOffsetScale = 0.5f;
constexpr f32 NearOffsetScale = 0.2f;
constexpr f32 MiddleOffsetScale = 0.35f;

f32 GetManyLodsOffsetScale(const ModelManager& manager, const ModelInfo& info) {
    if (manager.lodOffsetByEnv == 1) {
        if (info.envLodMode == EnvLodMode::Near) return NearOffsetScale;
        if (info.envLodMode == EnvLodMode::Middle) return MiddleOffsetScale;
    }
    return ManyLodsOffsetScale;
}

/// The LOD distance by the model's size
f32 CalcLodDistance(const ModelManager& manager, const ModelInfo& info, s32 lodCount) {
    f32 scale = 1.0f;
    f32 offset = manager.lodOffset;
    if (info.flags & ModelInfoFlag::CubeMapLod) --lodCount;
    if (lodCount >= ScaledLodCount) scale = manager.lodScale;
    if (lodCount > ScaledLodCount) {
        scale *= ManyLodsScale;
        offset *= GetManyLodsOffsetScale(manager, info);
    }
    const f32 radius = manager.lodFar < info.displayRadius ? manager.lodFar : info.displayRadius;
    const f32 size = info.halfDiagonal * info.halfDiagonal * manager.lodAreaScale + radius * manager.lodRadiusScale;
    const f32 nearest = info.halfDiagonal + offset;
    const f32 distance = size * scale;
    return distance > nearest ? distance : nearest;
}

/// The LOD distance on the ramp from the model's radius to its display radius
f32 CalcLodRampDistance(const ModelManager& manager, const ModelInfo& info) {
    const f32 start = info.halfDiagonal + manager.lodFar;
    const f32 end = info.displayRadius < manager.lodRampLimit ? info.displayRadius : manager.lodRampLimit;
    if (end - start < 0.0f) return end * manager.lodRamp;
    return start + (end - start) * manager.lodRamp;
}

/// The skin counts from which the kind changes, the LOD count up to which many-bone models drop their deviations
constexpr s32 SkinnedCount = 2;
constexpr s32 SkinnedManyCount = 5;
constexpr s32 NoDeviationLodCount = 3;

s32 GetMaxSkinCount(const SetupUnit& unit) {
    s32 most = 0;
    for (s32 k = 0; k < unit.GetShapeItemCount(); ++k) {
        const s32 count = unit.pShapeEntries[k].GetResource()->pUserPtr->pFile->pVertex->vertexSkinCount;
        if (count > most) most = count;
    }
    return most;
}

/// ModelLodBlock::viewParamMask: a slot's bit
constexpr s32 ViewParamMaskShift = 4;

void MarkRebuild(PassMaterialSet& set, s32 m) {
    set.flags |= MaterialSetRebuildFlag;
    set.pMaterials[m].flags |= MaterialFlag::Rebuild;
}

void SetMaterialState(PassMaterialSet& set, s32 m, u32 mask, bool on) {
    u32& state = set.pMaterials[m].state;
    if (on == ((state & mask) != 0)) return;
    state = on ? (state | mask) : (state & ~mask);
    MarkRebuild(set, m);
}

/// The state bits the shading's options set (model_instance_setup)
constexpr u32 SetupStateBits[] = {2, 3, 20};
/// MaterialSetEntry::passFlags bits the setup clears: 0..6
constexpr s32 PassRequestBits = 7;
/// The variant flag every material gets in every view
constexpr u32 SetupVariantFlag = ViewEntryFlag::TranslucentBit;

/// The setup's value for the unit's +0x2dc
constexpr f32 SetupUnk2dc = 0.1f;

}  // namespace

void InitModelUnitFlags(SetupUnit& unit, const ModelInitRecord& record) {
    if (record.pSettings->flags2ac & ModelFileSettings::ModelFlag2ac) unit.unitFlags |= SetupUnitFlag::ModelFlag2ac;
    if (record.unk1b == 1) unit.unitFlags |= SetupUnitFlag::Record1b;
    if (record.copyCount != -1) {
        unit.ring = static_cast<u16>((unit.ring & ~0xcu) | (static_cast<u32>(record.copyCount) << 2));
    }
}

void FinishModelUnitItems(SetupUnit& unit, const ModelInitRecord& record, SetupAllocContext* pCtx) {
    if (record.pInstancing) unit.CreateInstancing(*record.pInstancing, pCtx);

    const u32 count = unit.shapeCount;   // (read once)
    const bool viewLists = record.viewLists != 0;
    s32 lodLimit = 1;
    if (count != 0) {
        bool queries = false;
        for (u32 k = 0; k < count; ++k) {
            SetupShapeItem* pItem = unit.ppItems[k];
            if (pItem == nullptr) pItem = unit.CreateShapeItem(static_cast<s32>(k), pCtx->pAllocator);
            const nn::g3d::ResShape& shape = *unit.pShapeEntries[k].GetResource();
            const u8 limit = shape.pUserPtr->lodLimit;
            if (limit > lodLimit) lodLimit = limit;
            if (pItem == nullptr) continue;
            pItem->lodLimitBits = static_cast<u16>((pItem->lodLimitBits & ~SetupShapeItem::LodLimitField) |
                                                   (static_cast<u32>(limit) << SetupShapeItem::LodLimitShift));
            SetupUnit* pOwner = pItem->pModel;
            if (pOwner && pOwner->pMaterialSet) MarkViewCaches(*pOwner->pMaterialSet);
            if (shape.meshCount != 0 && pItem->GetSubmeshCount(0) >= 2) {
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
        SubmeshRun* pRuns = unit.AllocViewRunBuffer(pCtx->pAllocator);
        const s32 items = unit.GetShapeItemCount();   // (once per view)
        for (s32 k = 0; k < items; ++k) {
            SetupShapeItem* pItem = unit.ppItems[k];
            if (pItem == nullptr) continue;
            if (pItem->pViewLists) pItem->pViewLists[v].pRuns = pRuns;
            const u32 runs = GetShapeRunCount(*unit.pShapeEntries[k].GetResource());
            pRuns += static_cast<u64>(runs) + 1;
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
        const nn::g3d::ResShape& shape = *unit.pShapeEntries[k].GetResource();
        if (shape.vertexSkinCount != 0) continue;
        SetupShapeItem* pOther = model.GetShapeItemB(k);
        if (pOther == nullptr || pOther->GetSubmeshCount(0) < 2) continue;
        // (both options read before the record)
        const MaterialResource* pSource = unit.GetMaterial(pItem->materialIndex)->pShading->pParams;
        const u32 inner = GetMaterialOptionBool(pSource, InnerMaterialOption);
        const u32 probe = GetMaterialOptionBool(pSource, InnerMaterialProbeOption);
        const u16 m = pItem->materialIndex;
        ModelInfoRecord& rec = info.pRecords[info.recordCount > m ? m : 0];
        if (!(rec.flags & ModelInfoRecord::OccluderAllowed)) continue;
        if ((inner | probe) & 1u) continue;
        if (minIndices > shape.pMeshArray[0].indexCount) continue;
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
    if (!(infoFlags & ModelInfoFlag::PassFlag0)) return;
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
    if (!(infoFlags & ModelInfoFlag::ShadowAlpha)) return;
    const s32 count = unit.GetMaterialCount();
    for (s32 m = 0; m < count; ++m) SetModelMaterialFade(unit, m, 0, 0.0f);
    SetModelUnitMaterialParamByName(model, count, 0.0f, ShadowAlphaParam);
}

void FinishModelInstanceSetup(const u8* pSetup, PassUnit& unit) {
    PassMaterialSet& set = *unit.pMaterialSet;
    set.queuesUsed = 0;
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
    const bool allFar = (infoFlags & ModelInfoFlag::FarActor) != 0;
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

// ---- The LOD tables ---------------------------------------------------------

void WriteModelLodTables(const ModelManager& manager, SetupUnit& unit) {
    ModelInfo& info = *unit.pParams->pInfo;
    if (!(info.flags & ModelInfoFlag::LodTables) || (info.flags & ModelInfoFlag::NoLodTables)) return;

    const f32 distance = (info.flags & ModelInfoFlag::LodRamp) ? CalcLodRampDistance(manager, info)
                                                               : CalcLodDistance(manager, info, unit.lodCount);
    info.lodDistance = distance;
    const f32 stepScale = distance == 1.0f ? 1.0f : 1.0f / (distance - 1.0f);
    for (s32 v = 0; v < unit.GetViewCount(); ++v) {
        LodTable& table = unit.pLodBlocks[v].lodTable;
        table.stepScale = stepScale;
        table.distance = distance;
        table.unk04 = 1.0f;
    }
}

// ---- User data and view parameters ------------------------------------------

const ModelUserData* ModelFile::FindUserData(const char* pName) const {
    const s32 index = pUserDataDic->FindIndex(pName, static_cast<u32>(std::strlen(pName)));
    return index == nn::util::ResDic::Npos ? nullptr : &pUserData[index];
}

void SetupModelUserData(SetupUnit& unit, ModelInfo& info) {
    if (info.kind != ModelLodKind::NoDeviation) {
        const s32 skinCount = GetMaxSkinCount(unit);
        if (skinCount >= SkinnedManyCount) {
            info.kind = ModelLodKind::SkinnedMany;
        } else if (skinCount >= SkinnedCount && info.kind == ModelLodKind::Kind0) {
            info.kind = ModelLodKind::Skinned;
        }
    }

    const ModelFile& file = *unit.pFile;
    if (file.pUserDataDic == nullptr) return;

    if (file.FindUserData("has_only_cube_map_lod")) info.flags |= ModelInfoFlag::CubeMapLod;

    if (const ModelUserData* pData = file.FindUserData("disable_deviation")) {
        if (pData->GetInt(0) != 0) {
            info.kind = ModelLodKind::NoDeviation;
        } else if (info.kind == ModelLodKind::SkinnedMany && unit.lodCount <= NoDeviationLodCount) {
            info.kind = ModelLodKind::NoDeviation;
        }
    }

    if (const ModelUserData* pData = file.FindUserData("lod_max_deviation")) {
        const s32 count = nn::util::Min(pData->count, static_cast<s32>(MaxDeviationLods));
        for (s32 k = 0; k < count; ++k) info.maxDeviation[k] = pData->GetFloat(k);
    }

    info.cubeMapLevel = static_cast<u8>(unit.lodCount - 1);
    if (const ModelUserData* pData = file.FindUserData("lod_cube_map_level")) {
        info.cubeMapLevel = static_cast<u8>(pData->GetInt(0));
    }

    if (const ModelUserData* pData = file.FindUserData("lod_force_skinning_low_scale")) {
        if (pData->GetInt(0) != 0 && info.kind == ModelLodKind::Kind0) info.kind = ModelLodKind::Skinned;
    }

    if (const ModelUserData* pData = file.FindUserData("lod_ignore_low_resolutions_for_handheld")) {
        if (pData->GetInt(0) != 0) {
            info.flags |= ModelInfoFlag::Handheld1080;
        } else {
            info.flags &= ~ModelInfoFlag::Handheld1080;
        }
    }

    if (const ModelUserData* pData = file.FindUserData("lod_force_level_ride")) {
        info.forceLevelRide = static_cast<u8>(pData->GetInt(0));
    }

    if (const ModelUserData* pData = file.FindUserData("lod_ignore_fovy_scale_timeline")) {
        if (pData->GetInt(0) != 0) info.flags |= ModelInfoFlag::FovyRule;
    }
}

void SetupMaterialState24(PassUnit& unit, u32 infoFlags) {
    const s32 count = unit.GetMaterialCount();
    for (s32 m = 0; m < count; ++m) {
        bool on = false;
        if (infoFlags & ModelInfoFlag::MaterialState24) {
            const Material& mat = unit.ppMaterials ? *unit.ppMaterials[m] : unit.pMaterials[m];
            on = !(mat.pShading->pParams->flags209 & (1u << 4));
        }
        SetMaterialState(*unit.pMaterialSet, m, 1u << MaterialState::Summary40Bit, on);
    }
}

void SetModelViewParam(SetupUnit& unit, s32 slot, u64 value, s32 view) {
    ModelLodBlock& block = unit.pLodBlocks[view];
    if (block.viewParams[slot] == value) return;
    const u32 bit = 1u << (slot + ViewParamMaskShift);
    block.viewParamMask = static_cast<u16>(value ? (block.viewParamMask | bit) : (block.viewParamMask & ~bit));
    block.viewParams[slot] = value;

    for (s32 k = 0; k < unit.GetShapeItemCount(); ++k) {
        SetupShapeItem* pItem = unit.GetShapeItem(k);
        if (pItem == nullptr) continue;
        const SetupUnit& owner = *pItem->pModel;
        pItem->viewParamMaskAny = 0;
        pItem->viewParamMask = owner.pLodBlocks[0].viewParamMask;
        const s32 views = owner.GetViewCount();
        if (views < 2) continue;
        for (s32 v = 0; v < views; ++v) pItem->viewParamMaskAny |= owner.pLodBlocks[v].viewParamMask;
    }
    unit.OnViewParamChanged(slot, value, view);
}

// ---- The setup's entry ------------------------------------------------------

void SyncMaterialStateOption(PassUnit& unit, u32 bit) {
    const u32 mask = 1u << (bit & 31u);
    const s32 count = unit.GetMaterialCount();
    for (s32 m = 0; m < count; ++m) {
        const bool on = (unit.GetMaterialStateOption(m, bit) & 1u) != 0;
        SetMaterialState(*unit.pMaterialSet, m, mask, on);
    }
}

bool BeginModelInstanceSetup(PassUnit& unit) {
    if (unit.SkipsInstanceSetup()) return false;
    SetModelActorInfo(unit);
    for (u32 bit : SetupStateBits) SyncMaterialStateOption(unit, bit);

    PassMaterialSet& set = *unit.pMaterialSet;
    const s32 count = unit.GetMaterialCount();
    for (s32 m = 0; m < count; ++m) {
        for (s32 v = 0; v < unit.GetViewCount(); ++v) {
            SetModelVariantFlag(set, m, ViewEntryFlag::ParamCast, unit.GetMaterialViewFlag(m, ViewEntryFlag::ParamCast, v), v);
        }
    }
    for (s32 m = 0; m < set.materialCount; ++m) SetModelVariantFlag(set, m, SetupVariantFlag, 1, AllViews);

    // the requests for passes are the options' to set again
    for (s32 bit = MaterialFlag::PassFirstBit; bit <= MaterialFlag::PassLastBit; ++bit) {
        for (s32 m = 0; m < set.materialCount; ++m) {
            MaterialSetEntry& e = set.pMaterials[m];
            if (!(e.flags & (1u << bit))) continue;
            e.flags &= ~(1u << bit);
            MarkRebuild(set, m);
        }
    }
    for (s32 bit = 0; bit < PassRequestBits; ++bit) {
        for (s32 m = 0; m < set.materialCount; ++m) {
            MaterialSetEntry& e = set.pMaterials[m];
            if (!(e.passFlags & (1u << bit))) continue;
            e.passFlags = static_cast<u16>(e.passFlags & ~(1u << bit));
            MarkRebuild(set, m);
        }
    }
    return true;
}

}  // namespace gsys
