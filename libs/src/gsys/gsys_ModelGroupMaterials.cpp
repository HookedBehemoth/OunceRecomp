// What an actor writes to the models of its group: their materials' parameters and states, their passes, their shape
// blocks' rows
#include "gsys/gsys_ModelGroup.h"

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_EnvPalette.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_ShapeCull.h"
#include "gsys/gsys_ViewCreate.h"
#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "nn/util/util_Vector.h"
#include "settings/WarpParam.h"
#include "settings/WarpUnitParam.h"

namespace gsys {

namespace {

/// PassMaterialSet::summary bit 5 or passFlagsAny bits 0..6: the unit links to the model manager
constexpr u32 SummaryLinkBit = 1u << 5;
constexpr u16 PassFlagsLinkMask = 0x7fu;

ModelInfo& GetInfo(const ModelUnit& unit) { return *unit.pParams->pInfo; }

ModelInfoRecord& GetInfoRecord(ModelInfo& info, s32 material) {
    return info.pRecords[static_cast<u32>(material) < info.recordCount ? material : 0];
}

void SetPassFlag(PassMaterialSet& set, s32 material, u16 flag, bool isOn) {
    MaterialSetEntry& entry = set.pMaterials[material];
    if (((entry.passFlags & flag) != 0) == isOn) return;
    entry.passFlags = static_cast<u16>(isOn ? entry.passFlags | flag : entry.passFlags & ~flag);
    MarkMaterialChanged(set, material);
}

/// The passes built again when a material asked for it
void RebuildPasses(ModelUnit& unit) {
    PassMaterialSet& set = *unit.pMaterialSet;
    set.queuesUsed = 0;
    if ((set.flags & MaterialSetRebuildFlag) == 0) return;
    BuildShapePassBits(&set, &unit);
    set.flags &= ~MaterialSetRebuildFlag;
    set.RebuildViewCaches();
}

ModelManagerLink* GetLink(ModelManager& manager) {
    constexpr s32 LinkOffset = 8;
    return reinterpret_cast<ModelManagerLink*>(reinterpret_cast<u8*>(&manager) + LinkOffset);
}

void MarkFarShape(ShapeListItem& item) {
    item.keyHigh = (item.keyHigh & ShapeKindKeep) | ShapeKindFar;
    if (item.pModel != nullptr && item.pModel->pMaterialSet != nullptr) item.pModel->pMaterialSet->RebuildViewCaches();
}

void WriteUnitRow(ModelUnit& unit, s32 row, const nn::util::Float4& value) {
    nn::g3d::ShapeUnit shapes;
    shapes.countIsDefault = false;
    shapes.countOverride = unit.GetShapeCount();
    shapes.ring = unit.ring;
    shapes.pItems = unit.pShapeEntries;
    shapes.pDirty = reinterpret_cast<u64*>(unit.pShapeRecords);
    nn::g3d::WriteShapeUnitRow(shapes, ReadShapeMembers(), row, value);
    unit.ring = shapes.ring;
}

}  // namespace

void FinishModelInstanceSetup(ModelManager& manager, ModelUnit& unit) {
    RebuildPasses(unit);
    const PassMaterialSet& set = *unit.pMaterialSet;
    const bool isLinked = (set.summary & SummaryLinkBit) != 0 || (set.passFlagsAny & PassFlagsLinkMask) != 0;
    unit.pManager = isLinked ? GetLink(manager) : nullptr;
    const bool isAllFar = (GetInfo(unit).flags & ModelInfoFlag::FarActor) != 0;
    const ModelUnit* pModel = CastModelUnit(&unit);
    if (pModel == nullptr) return;
    const s32 count = pModel->GetShapeCount();
    for (s32 i = 0; i < count; ++i) {
        ShapeListItem* pItem = pModel->ppShapes[i];
        if (pItem == nullptr) continue;
        if (isAllFar || pItem->pMaterial->orderKind == MaterialResource::kFar ||
            (GetMaterialOptionBool(pItem->pMaterial, FarMaterialOption) & 1) != 0) {
            MarkFarShape(*pItem);
        }
    }
}

void SetModelLocalShadowLight(ModelUnit& unit, const LocalShadowLight& light) {
    constexpr s32 kUnkType13 = 13;
    ModelInfo& info = GetInfo(unit);
    info.localShadowLight = light.slot;
    const s32 count = unit.GetMaterialCount();
    for (s32 i = 0; i < count; ++i) {
        PassMaterialSet& set = *unit.pMaterialSet;
        const u32 viewFlags = set.pViews[i * set.viewCount].flags;
        const u32 state = set.pMaterials[i].state;
        SetMaterialState(set, i, MaterialState::Cast0, false);
        const u32 cast = viewFlags & ViewEntryFlag::CastMask;
        if ((state & MaterialState::Cast0) == 0 && cast == 0) continue;
        SetModelVariantFlag(set, i, ViewEntryFlag::ParamCast, 0, AllViews);
        if ((viewFlags & (1u << ViewEntryFlag::FarCast)) != 0) {
            SetModelVariantFlag(set, i, ViewEntryFlag::FarCast, 0, AllViews);
            SetModelVariantFlag(set, i, ViewEntryFlag::TranslucentBit, 0, AllViews);
            SetMaterialState(set, i, MaterialState::CubeMap, false);
        }
        SetPassFlag(set, i, MaterialPassFlag::NoCast, true);
        SetPassFlag(set, i, MaterialPassFlag::Occluder, false);
        ModelInfoRecord& record = GetInfoRecord(info, i);
        record.flags = static_cast<u16>((record.flags & ~ModelInfoRecord::CastField) | cast << ModelInfoRecord::CastShift);
    }
    info.flags = (info.flags & ~ModelInfoFlag::EnvRecord13) | (light.type == kUnkType13 ? ModelInfoFlag::EnvRecord13 : 0);
    FinishModelInstanceSetup(*s_pEnvPlayer->pModelManager, unit);
}

void ClearModelLocalShadowLight(ModelUnit& unit) {
    ModelInfo& info = GetInfo(unit);
    info.localShadowLight = LocalShadowManager::NoLight;
    const s32 count = unit.GetMaterialCount();
    for (s32 i = 0; i < count; ++i) {
        PassMaterialSet& set = *unit.pMaterialSet;
        SetPassFlag(set, i, MaterialPassFlag::NoCast, false);
        const ModelInfoRecord& record = GetInfoRecord(info, i);
        for (s32 flag : {ViewEntryFlag::ParamCast, ViewEntryFlag::FarCast}) {
            if ((record.flags >> (ModelInfoRecord::CastShift + flag) & 1) != 0) SetModelVariantFlag(set, i, flag, 1, AllViews);
        }
    }
    FinishModelInstanceSetup(*s_pEnvPlayer->pModelManager, unit);
}

void SetModelTranslucent(ModelManager& manager, ModelUnit& unit, bool isOn) {
    const ModelInfo& info = GetInfo(unit);
    bool isAnySet = false;
    const s32 count = unit.GetMaterialCount();
    for (s32 i = 0; i < count; ++i) {
        PassMaterialSet& set = *unit.pMaterialSet;
        constexpr u32 SpecialPasses = MaterialFlag::InnerMaterial | MaterialFlag::WaterVolume | MaterialFlag::WaterVolumeSurface |
                                      MaterialFlag::IndirectAfterOpa | MaterialFlag::InnerMaterialProbe;
        const MaterialSetEntry& entry = set.pMaterials[i];
        if ((info.pRecords[static_cast<u32>(i) < info.recordCount ? i : 0].flags & (2u << ModelInfoRecord::CastShift | ModelInfoRecord::SmallViewOnly)) != 0 ||
            (entry.state & MaterialState::SkipCascades) != 0 || (entry.flags & SpecialPasses) != 0 ||
            ((entry.state | set.pViews[i * set.viewCount].flags) & 1u << ViewEntryFlag::FarCast) != 0) {
            continue;
        }
        SetModelVariantFlag(set, i, ViewEntryFlag::TranslucentBit, !isOn, AllViews);
        SetPassFlag(set, i, MaterialPassFlag::Translucent, isOn);
        isAnySet = true;
    }
    if (!isAnySet) return;
    RebuildPasses(unit);
    unit.pManager = GetLink(manager);
}

// ---- The group -------------------------------------------------------------------------------------------------------

void ModelGroup::PrepareSphere() {
    for (s32 i = 0; i < preparedCount; ++i) PrepareUnitPoints(*ppPrepared[i]->pUnit);
}

nn::util::Float4 ModelGroup::GetSphere() const {
    if (pSphere != nullptr) return *pSphere;
    nn::util::Float4 sphere = {};
    bool isFirst = true;
    for (s32 i = 0; i < preparedCount; ++i) {
        const ModelUnit& unit = *ppPrepared[i]->pUnit;
        if (unit.viewMask == 0) continue;
        const nn::util::Float4& other = *reinterpret_cast<const nn::util::Float4*>(unit.pSphere);
        if (isFirst) {
            sphere = other;
            isFirst = false;
            continue;
        }
        nn::util::Float3 along = {sphere.x - other.x, sphere.y - other.y, sphere.z - other.z};
        const f32 distance = nn::util::VectorNormalize(&along, along);
        if (distance < nn::util::math::fabs(sphere.w - other.w)) {   // one holds the other
            if (sphere.w < other.w) sphere = other;
            continue;
        }
        const auto middle = [&](f32 a, f32 b, f32 d) { return ((a + sphere.w * d) + (b - other.w * d)) * 0.5f; };
        sphere = {middle(sphere.x, other.x, along.x), middle(sphere.y, other.y, along.y), middle(sphere.z, other.z, along.z),
                  (distance + sphere.w + other.w) * 0.5f};
    }
    return sphere;
}

void ModelGroup::SetMaterialParams(const char* pName, f32 value) {
    ForEachHead([&](ModelUnit& unit) { unit.SetMaterialParams(pName, value); });
}

void ModelGroup::SetMaterialParams(const char* pName, const nn::util::Float4& value) {
    ForEachHead([&](ModelUnit& unit) { unit.SetMaterialParams(pName, value); });
}

void ModelGroup::SetMaterialColors(const char* pName, const nn::util::Float4& value) {
    ForEachHead([&](ModelUnit& unit) {
        const s32 count = unit.GetMaterialCount();
        for (s32 i = 0; i < count; ++i) {
            const s32 param = unit.FindMaterialParam(i, &pName);
            if (param != NoMaterialParam) unit.SetMaterialParamColor(i, param, value);
        }
    });
}

void ModelGroup::SetStunRatio(f32 ratio) {
    static constexpr const char* pName = "p_stun_ratio";
    ForEachHead([&](ModelUnit& unit) {
        ModelInfo& info = GetInfo(unit);
        const s32 count = unit.GetMaterialCount();
        for (s32 i = 0; i < count; ++i) {
            const f32 value = GetInfoRecord(info, i).stunRatio * ratio;
            const s32 param = unit.FindMaterialParam(i, &pName);
            if (param != NoMaterialParam) unit.SetMaterialParamFloat(i, param, value);
        }
    });
}

void ModelGroup::SetWarp(const game::gfx::WarpParam& param, s32 kind, f32 ratio) {
    if (headCount < 1) return;
    const game::gfx::WarpUnitParam& look = *param.WarpUnitParam().Get(kind);
    const f32 intensity = CalcParameterCurve(look.IsOverrideIntensityCurve() ? look.IntensityCurve() : param.IntensityCurve(), ratio);
    const f32 dissolve = CalcParameterCurve(look.IsOverrideDissolveCurve() ? look.DissolveCurve() : param.DissolveCurve(), ratio);
    ForEachHead([&](ModelUnit& unit) {
        unit.SetMaterialParams("p_warp_emission_color0", look.Color0());
        unit.SetMaterialParams("p_warp_emission_intensity", intensity);
        unit.SetMaterialParams("p_warp_dissolve_ratio", dissolve);
    });
}

void ModelGroup::SetFadeState(bool isOn) {
    ForEachHead([&](ModelUnit& unit) {
        const s32 count = unit.GetMaterialCount();
        for (s32 i = 0; i < count; ++i) gsys::SetMaterialState(*unit.pMaterialSet, i, MaterialState::Fade, isOn);
    });
}

void ModelGroup::SetMaterialState24(bool isOn) {
    constexpr u8 RefusesState24 = 1u << 4;   // MaterialResource::flags209
    ForEachHead([&](ModelUnit& unit) {
        const ModelUnit& model = *CastModelUnit(&unit);
        const s32 count = unit.GetMaterialCount();
        for (s32 i = 0; i < count; ++i) {
            const bool on = isOn && (model.GetMaterialResource(i).flags209 & RefusesState24) == 0;
            gsys::SetMaterialState(*model.pMaterialSet, i, 1u << MaterialState::Summary40Bit, on);
        }
    });
}

void ModelGroup::SetVariantFlag(u32 flag, bool isOn) {
    const u32 count = GetUpdatedNodeCount();
    for (u32 i = 0; i < count; ++i) {
        PassMaterialSet& set = *pNodes[i].pUnit->pMaterialSet;
        for (s32 k = 0; k < set.materialCount; ++k) SetModelVariantFlag(set, k, flag, isOn, AllViews);
    }
}

void ModelGroup::SetMaterialGroupId(u16 groupId) {
    const u32 count = GetUpdatedNodeCount();
    for (u32 i = 0; i < count; ++i) {
        PassMaterialSet& set = *pNodes[i].pUnit->pMaterialSet;
        for (s32 k = 0; k < set.materialCount; ++k) set.pMaterials[k].groupId = groupId;
    }
}

void ModelGroup::SetFade(bool isFading, f32 alpha) {
    ForEachHead([&](ModelUnit& unit) {
        const s32 count = unit.GetMaterialCount();
        for (s32 i = 0; i < count; ++i) SetModelMaterialFade(unit, i, isFading, alpha);
    });
}

void ModelGroup::SetTranslucent(ModelManager& manager, bool isOn) {
    ForEachHead([&](ModelUnit& unit) { SetModelTranslucent(manager, unit, isOn); });
}

void ModelGroup::SetForcedLod(u8 lod) {
    ForEachHead([&](ModelUnit& unit) { GetInfo(unit).forcedLod = lod; });
}

void ModelGroup::RaiseStartLod(s32 lod) {
    ForEachHead([&](ModelUnit& unit) {
        ModelInfo& info = GetInfo(unit);
        if ((info.raiseStart & 1) == 0) info.raiseStart = 1;
        info.raisedStartLod = lod;
    });
}

void ModelGroup::SetTimeLights(bool isOn) {
    constexpr f32 LodScale = 1.0f;
    const s32 count = headCount;
    for (s32 i = 0; i < count; ++i) {
        ModelGroupNode& head = *ppHeads[i];
        ModelInfo* pInfo = head.pUnit->pParams != nullptr ? head.pUnit->pParams->pInfo : nullptr;
        if (pInfo == nullptr || (pInfo->flags & ModelInfoFlag::LightTimeTable) == 0) continue;
        pInfo->flags = isOn ? pInfo->flags & ~ModelInfoFlag::LightTimeTableOff : pInfo->flags | ModelInfoFlag::LightTimeTableOff;
        for (ModelCullCallback* pCallback : head.callbacks) pCallback->OnCull(LodScale, *head.pUnit, isOn ? ~0u : 0u);
    }
}

void ModelGroup::AddToCastersC() {
    ForEachHead([&](ModelUnit& unit) {
        ModelInfo* pInfo = unit.pParams != nullptr ? unit.pParams->pInfo : nullptr;
        if (pInfo != nullptr && (pInfo->flags & ModelInfoFlag::Unk30) == 0) pInfo->flags8c |= ModelInfoCastFlag::CastersByModeC;
    });
}

void ModelGroup::SetInFirstView(bool isOn) {
    constexpr u32 FirstView = 1u << 0;
    const u32 count = GetUpdatedNodeCount();
    for (u32 i = 0; i < count; ++i) {
        u32& mask = pNodes[i].pUnit->viewMask;
        mask = isOn ? mask | FirstView : mask & ~FirstView;
    }
}

void ModelGroup::SetLocalShadowLight(const LocalShadowLight& light) {
    ForEachHead([&](ModelUnit& unit) { SetModelLocalShadowLight(unit, light); });
}

void ModelGroup::ClearLocalShadowLight() {
    ForEachHead([&](ModelUnit& unit) { ClearModelLocalShadowLight(unit); });
}

void ModelGroup::SetSmallViewList(ModelManager& manager, s32 subIndex, bool isIn, bool isOnly) {
    ForEachHead([&](ModelUnit& unit) {
        ModelInfo& info = GetInfo(unit);
        const s32 count = unit.GetMaterialCount();
        for (s32 i = 0; i < count; ++i) {
            PassMaterialSet& set = *unit.pMaterialSet;
            SetPassFlag(set, i, MaterialPassFlag::SmallViewList, isIn);
            if (isOnly) {
                SetModelVariantFlag(set, i, ViewEntryFlag::TranslucentBit, !isIn, AllViews);
                if ((set.pMaterials[i].passFlags & MaterialPassFlag::NoCast) == 0) {
                    SetModelVariantFlag(set, i, ViewEntryFlag::ParamCast, !isIn, AllViews);
                }
            }
            ModelInfoRecord& record = GetInfoRecord(info, i);
            record.flags = static_cast<u16>(isIn && isOnly ? record.flags | ModelInfoRecord::SmallViewOnly
                                                           : record.flags & ~ModelInfoRecord::SmallViewOnly);
        }
        FinishModelInstanceSetup(manager, unit);
        info.shapeListSubIndex = subIndex;
    });
}

void ModelGroup::WriteScale() {
    const f32 (&s)[3] = scales[0];
    ForEachHead([&](ModelUnit& unit) {
        if (ModelUnit* pModel = CastModelUnit(&unit)) {
            WriteUnitRow(*pModel, nn::g3d::Row_Scale, {s[0], s[1], s[2], nn::util::Max({s[0], s[1], s[2]})});
        }
    });
}

void ModelGroup::WritePosition(const nn::util::Float3& position) {
    ForEachHead([&](ModelUnit& unit) {
        if (ModelUnit* pModel = CastModelUnit(&unit)) {
            WriteUnitRow(*pModel, nn::g3d::Row_Params, {position.x, position.y, position.z, 0.0f});
        }
    });
}

void ModelGroup::WritePictureProjection(const nn::util::MatrixRowMajor4x4f& viewProjection) {
    using nn::util::math::fma;
    const auto& m = viewProjection.m;
    const auto halve = [&](s32 row, f32 scale) {   // clip space to texture coordinates
        return nn::util::Float4{fma(m[3][0], 0.5f, m[row][0] * scale), fma(m[3][1], 0.5f, m[row][1] * scale),
                                fma(m[3][2], 0.5f, m[row][2] * scale), fma(m[3][3], 0.5f, m[row][3] * scale)};
    };
    const nn::util::Float4 rows[] = {halve(0, 0.5f), halve(1, -0.5f), {m[2][0], m[2][1], m[2][2], m[2][3]}, {m[3][0], m[3][1], m[3][2], m[3][3]}};
    ForEachHead([&](ModelUnit& unit) {
        ModelUnit& model = *CastModelUnit(&unit);
        for (s32 i = 0; i < 4; ++i) WriteUnitRow(model, nn::g3d::Row_BoundsMin + i, rows[i]);
    });
}

void ModelGroup::WriteBounds(const sead::BoundBox3f& box) {
    ForEachHead([&](ModelUnit& unit) {
        ModelUnit* pModel = CastModelUnit(&unit);
        if (pModel == nullptr) return;
        WriteUnitRow(*pModel, nn::g3d::Row_BoundsMin, {box.min.x, box.min.y, box.min.z, 0.0f});
        WriteUnitRow(*pModel, nn::g3d::Row_BoundsMax, {box.max.x, box.max.y, box.max.z, 0.0f});
        WriteUnitRow(*pModel, nn::g3d::Row_Unk4, {});
    });
}

}  // namespace gsys
