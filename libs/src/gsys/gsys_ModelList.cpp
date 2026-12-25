#include <bit>

#include "gsys/gsys_ModelActorInfo.h"
#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "nn/util/util_Vector.h"

namespace gsys {

namespace {

constexpr u32 CastVariant0 = 0;
constexpr u32 CastVariant1 = 1;
constexpr u16 PassFlagNoCast = 1u << 1;
constexpr u16 PassFlagCast = 1u << 2;

void ClearMaterialState(PassMaterialSet& set, s32 material, u32 state) {
    if (!(set.pMaterials[material].state & state)) return;
    set.pMaterials[material].state &= ~state;
    MarkMaterialChanged(set, material);
}

void WriteUnitRow(const ModelListUnit& unit, s32 row, const nn::util::Float4& value, const nn::g3d::ShapeMemberTable& table) {
    ModelUnit& model = *unit.pModel;
    nn::g3d::ShapeUnit shapes;
    shapes.countIsDefault = false;
    shapes.countOverride = unit.pSetup->GetShapeItemCount();
    shapes.ring = model.ring;
    shapes.pItems = model.pShapeEntries;
    shapes.pDirty = reinterpret_cast<u64*>(model.pShapeRecords);
    nn::g3d::WriteShapeUnitRow(shapes, table, row, value);
    model.ring = shapes.ring;
}

/// Runs f on the list's model units
template <typename F>
void ForEachModelUnit(const ModelList& list, F f) {
    for (s32 i = 0; i < list.count; ++i) {
        const ModelListUnit& unit = list.pUnits[i];
        if (unit.pSetup && unit.pSetup->AsModelUnit()) f(unit);
    }
}

void ApplyEnvRecordToMaterial(PassMaterialSet& set, s32 m, ModelInfo& info) {
    const u32 viewFlags = set.pViews[m * set.viewCount].flags;
    const u32 state = set.pMaterials[m].state;
    const u32 cast = viewFlags & ViewEntryFlag::CastMask;
    ClearMaterialState(set, m, MaterialState::Cast0);
    if (!(state & MaterialState::Cast0) && cast == 0) return;

    SetModelVariantFlag(set, m, CastVariant0, 0, AllViews);
    if (viewFlags & (1u << CastVariant1)) {
        SetModelVariantFlag(set, m, CastVariant1, 0, AllViews);
        SetModelVariantFlag(set, m, ViewEntryFlag::TranslucentBit, 0, AllViews);
        ClearMaterialState(set, m, MaterialState::CubeMap);
    }
    MaterialSetEntry& entry = set.pMaterials[m];
    if (!(entry.passFlags & PassFlagNoCast)) {
        entry.passFlags |= PassFlagNoCast;
        MarkMaterialChanged(set, m);
    }
    if (entry.passFlags & PassFlagCast) {
        entry.passFlags &= static_cast<u16>(~PassFlagCast);
        MarkMaterialChanged(set, m);
    }
    ModelInfoRecord& record = info.pRecords[static_cast<u32>(m) < info.recordCount ? m : 0];
    record.flags = static_cast<u16>((record.flags & ~ModelInfoRecord::CastField) | cast << ModelInfoRecord::CastShift);
}

}  // namespace

void ApplyEnvRecord(const ModelEnvRecord& record, PassUnit& unit, const u8* pSetup) {
    ModelInfo& info = *unit.pInfo;
    info.localShadowLight = record.localShadowLight;
    const s32 materials = unit.GetMaterialCount();
    for (s32 m = 0; m < materials; ++m) ApplyEnvRecordToMaterial(*unit.pMaterialSet, m, info);
    info.flags &= ~ModelInfoFlag::EnvRecord13;
    if (record.kind == ModelEnvRecord::Kind13) info.flags |= ModelInfoFlag::EnvRecord13;
    FinishModelInstanceSetup(pSetup, unit);
}

void ApplyEnvRecord(const ModelEnvRecord& record, ModelList& list, const u8* pSetup) {
    for (s32 i = 0; i < list.count; ++i) ApplyEnvRecord(record, *list.pUnits[i].pPass, pSetup);
}

void SetModelVariantFlagAll(PassMaterialSet& set, u32 flag, u32 value, s32 view) {
    for (s32 m = 0; m < set.materialCount; ++m) SetModelVariantFlag(set, m, flag, value & 1u, view);
}

void SetModelListSwitch(ModelList& list, const char* pName, u8 value) {
    for (s32 i = 0; i < list.count; ++i) {
        ModelUnit& unit = *list.pUnits[i].pModel;
        SetModelUnitMaterialParamByName(unit, unit.materialCount, (value & 1u) ? 1.0f : 0.0f, pName);
    }
}

void WriteShapeUserParam(const ModelListUnit& unit, s32 index, const u32 (&words)[4], const nn::g3d::ShapeMemberTable& table) {
    WriteUnitRow(unit, index, std::bit_cast<nn::util::Float4>(words), table);
}

void CalcModelPoint(const ModelList& list, f32 out[4]) {
    bool first = true;
    for (s32 i = 0; i < list.pointUnitCount; ++i) {
        const ModelUnit& unit = *list.pPointUnits[i].pModel;
        if (unit.viewMask == 0) continue;
        const f32* sphere = unit.pSphere;
        const f32 radius = out[3];
        const f32 otherRadius = sphere[3];
        if (first) {
            for (s32 k = 0; k < 4; ++k) out[k] = sphere[k];
            first = false;
            continue;
        }
        nn::util::Float3 direction{out[0] - sphere[0], out[1] - sphere[1], out[2] - sphere[2]};
        const f32 distance = nn::util::VectorNormalize(&direction, direction);
        if (distance < nn::util::math::fabs(radius - otherRadius)) {
            // one sphere holds the other
            if (radius < otherRadius) {
                for (s32 k = 0; k < 4; ++k) out[k] = sphere[k];
            }
            continue;
        }
        const f32 along[3] = {direction.x, direction.y, direction.z};
        for (s32 k = 0; k < 3; ++k) out[k] = ((out[k] + radius * along[k]) + (sphere[k] - otherRadius * along[k])) * 0.5f;
        out[3] = (distance + radius + otherRadius) * 0.5f;
    }
}

void WriteModelListScale(ModelList& list, const nn::g3d::ShapeMemberTable& table) {
    const f32 (&s)[3] = list.scale;
    ForEachModelUnit(list, [&](const ModelListUnit& unit) {
        WriteUnitRow(unit, nn::g3d::Row_Scale, {s[0], s[1], s[2], nn::util::Max({s[0], s[1], s[2]})}, table);
    });
}

void WriteModelListParams(ModelList& list, const f32 (&value)[3], f32 w, const nn::g3d::ShapeMemberTable& table) {
    ForEachModelUnit(list, [&](const ModelListUnit& unit) {
        WriteUnitRow(unit, nn::g3d::Row_Params, {value[0], value[1], value[2], w}, table);
    });
}

void WriteModelListBounds(ModelList& list, const f32 (&box)[6], const f32 (&row4)[3], const nn::g3d::ShapeMemberTable& table) {
    ForEachModelUnit(list, [&](const ModelListUnit& unit) {
        WriteUnitRow(unit, nn::g3d::Row_BoundsMin, {box[0], box[1], box[2], 0.0f}, table);
        WriteUnitRow(unit, nn::g3d::Row_BoundsMax, {box[3], box[4], box[5], 0.0f}, table);
        WriteUnitRow(unit, nn::g3d::Row_Unk4, {row4[0], row4[1], row4[2], 0.0f}, table);
    });
}

void PrepareUnitPoints(ModelUnit& unit) {
    if (unit.NeedsShapeSpheres()) unit.UpdateShapeSpheres();
}

void PrepareModelPoint(ModelList& list) {
    for (s32 i = 0; i < list.pointUnitCount; ++i) PrepareUnitPoints(*list.pPointUnits[i].pPrepare);
}

void SetModelActorInfo(PassUnit& unit) {
    ModelInfo& info = *unit.pInfo;
    info.flags &= ~ModelInfoFlag::ActorFlags;
    const ActorInfoRecord* pRecord = unit.pActorInfo;
    if (pRecord == nullptr) {
        if (info.pActorName[0] == '\0') return;
        pRecord = FindActorInfo(info.pActorName);
        if (pRecord == nullptr) return;
    }
    if (info.pActorName[0] == '\0') info.pActorName = pRecord->name;

    const ActorInfoValues* pValues = pRecord->pValues;
    info.displayRadius = pValues ? pValues->displayRadius : -1.0f;
    if (pValues) {
        f32 lengthSquared = 0.0f;
        for (s32 i = 0; i < 3; ++i) {
            const f32 half = (pValues->modelAabbMax[i] - pValues->modelAabbMin[i]) * 0.5f;
            lengthSquared += half * half;
        }
        if (lengthSquared > 0.0f) info.halfDiagonal = nn::util::math::sqrt(lengthSquared);
    }

    info.flags |= ModelInfoFlag::LodTables;
    if (const ActorInfoSwitches* pSwitches = pRecord->pSwitches) {
        if (pSwitches->isDisappearWithGlassTruth & 1u) {
            info.flags |= ModelInfoFlag::DisappearWithGlassTruth | ModelInfoFlag::MaterialState24;
        } else if (pSwitches->isAppearWithGlassTruth == 1) {
            info.flags |= ModelInfoFlag::AppearWithGlassTruth | ModelInfoFlag::MaterialState24;
        }
        if (pSwitches->isBakeCaster == 1) info.flags |= ModelInfoFlag::BakeCaster;
        if (pSwitches->isFarActor == 1) info.flags |= ModelInfoFlag::FarActor;
        if (pSwitches->isForceIndoor == 1) info.flags |= ModelInfoFlag::ForceIndoor;
        if (pSwitches->isForceOutdoor == 1) info.flags |= ModelInfoFlag::ForceOutdoor;
        if (pSwitches->isInvalidShapeLod == 1) info.flags |= ModelInfoFlag::InvalidShapeLod;
        if (pSwitches->isForceEnableStaticDepthShadow == 1) info.flags |= ModelInfoFlag::ForceDepthShadow;
    }
    info.flags |= ModelInfoFlag::HasActorSwitches;
}

}  // namespace gsys
