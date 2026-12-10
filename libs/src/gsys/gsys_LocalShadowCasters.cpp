
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/util/util_Math.h"

// model_mgr_shadow_lists_submit and the casters' lists it fills (model_lds_casters_add_a / _b,
// model_scene_b08_shapes_add); cull_cpu_shapes inlines the same code as its region F.

namespace gsys {

namespace {

constexpr u32 kAllPasses = 0xffffffffu;   // a list record's pass mask

/// The smaller of two floats, NaN when either is (the box tests' vector minimum)
f32 MinOrNan(f32 a, f32 b) {
    if (nn::util::math::isnan(a)) return a;
    if (nn::util::math::isnan(b)) return b;
    return b < a ? b : a;
}

/// The larger of two floats, NaN when either is (the plane tests' vector maximum)
f32 MaxOrNan(f32 a, f32 b) {
    if (nn::util::math::isnan(a)) return a;
    if (nn::util::math::isnan(b)) return b;
    return b > a ? b : a;
}

/// The box's distance past the plane (nx, ny, nz, d) at the corner nearest the plane's back: per axis the maximum
/// where the normal is negative, else the minimum
f32 PlaneBoxDistance(const nn::util::Float4& plane, const sead::BoundBox3f& box) {
    const f32 x = plane.x < 0.0f ? box.max.x : box.min.x;
    const f32 y = plane.y < 0.0f ? box.max.y : box.min.y;
    const f32 z = plane.z < 0.0f ? box.max.z : box.min.z;
    return plane.w + (plane.x * x + y * plane.y + z * plane.z);
}

/// Whether the light's world box is out of the cull camera: off its box on an axis, or past one of its six planes
/// (a NaN in a test passes it)
bool IsOutOfCullCamera(const LocalShadowCullCamera& camera, const sead::BoundBox3f& box) {
    const f32 belowMax = MinOrNan(MinOrNan(camera.box.max.x - box.min.x, camera.box.max.y - box.min.y),
                                  MinOrNan(camera.box.max.z - box.min.z, 0.0f));
    if (belowMax < 0.0f) return true;
    const f32 aboveMin = MinOrNan(MinOrNan(box.max.x - camera.box.min.x, box.max.y - camera.box.min.y),
                                  MinOrNan(box.max.z - camera.box.min.z, 0.0f));
    if (aboveMin < 0.0f) return true;
    const f32 sides = MaxOrNan(MaxOrNan(PlaneBoxDistance(camera.sidePlanes[0], box), PlaneBoxDistance(camera.sidePlanes[1], box)),
                               MaxOrNan(PlaneBoxDistance(camera.sidePlanes[2], box), PlaneBoxDistance(camera.sidePlanes[3], box)));
    if (sides > 0.0f) return true;
    const f32 extra = MaxOrNan(PlaneBoxDistance(camera.extraPlanes[0], box), PlaneBoxDistance(camera.extraPlanes[1], box));
    return extra > 0.0f;
}

/// The light's sign bits from the model's sign value (with kSignToLight; else both cleared). Returns false when the
/// value is 0 or NaN (both cleared)
bool UpdateLightSignBits(LocalShadowLight& light, const ModelShadowParams& params) {
    if ((params.flags & ModelShadowFlag::kSignToLight) == 0) {
        light.flags &= ~LocalLightFlag::kPositiveSign;
        light.flags &= ~LocalLightFlag::kNegativeSign;
        return true;
    }
    if (params.signValue > 0.0f) {
        light.flags |= LocalLightFlag::kPositiveSign;
        light.flags &= ~LocalLightFlag::kNegativeSign;
        return true;
    }
    if (params.signValue < 0.0f) {
        light.flags &= ~LocalLightFlag::kPositiveSign;
        light.flags |= LocalLightFlag::kNegativeSign;
        return true;
    }
    light.flags &= ~LocalLightFlag::kPositiveSign;
    light.flags &= ~LocalLightFlag::kNegativeSign;
    return false;
}

/// A record's state: the shape's own material's class, its group bit and the LOD nibble
u16 CasterRecordState(const ShapeListItem& shape, u32 lodBits) {
    const u32 stateClass = shape.pModel->pMaterialSet->pMaterials[shape.materialIndex].stateClass & RecordState::kClassMask;
    const u32 group = (static_cast<u32>(shape.flags) >> 2) & 1u;
    return static_cast<u16>(stateClass | group << RecordState::kGroupBit | lodBits);
}

/// A record taken from the pool (an index at or past the capacity takes record 0), set up for the shape
ShapeListRecord& TakeRecord(RecordPool& pool, u32 index, const ShapeListItem* pShape) {
    ShapeListRecord& record = pool.pRecords[index < pool.capacity ? index : 0u];
    record.pItem = pShape;
    record.mask = kAllPasses;
    record.subIndex = 0;
    record.sortKey = 0;
    return record;
}

/// The record appended to the queue's records
void AppendRecord(RenderQueue& queue, ShapeListRecord* pRecord) {
    const s32 i = queue.recordCount;
    queue.recordCount = i + 1;
    queue.ppRecords[i] = pRecord;
}

}  // namespace

u32 LocalShadowManager::AddLightCasters(const CasterModel& model, ModelShadowParams& params) {
    const s32 lightIndex = params.lightIndex;
    if (lightIndex == -1) return 0;
    const u32 slotIndex = static_cast<u32>(lightIndex) < slotCount ? static_cast<u32>(lightIndex) : 0u;
    LocalShadowLightSlot& slot = pSlots[slotIndex];
    if (slot.pLight == nullptr) return 0;
    LocalShadowLight& light = *slot.pLight;

    // The light's pass list and its view slot in it
    const s32 perList = kLocalShadowLightsPerList[lightsPerListIndex];
    const s32 list = perList != 0 ? lightIndex / perList : 0;
    const u32 listIndex = static_cast<u32>(list) < passListCount ? static_cast<u32>(list) : 0u;
    const LightPassListEntry& entry = pPassList[listIndex];

    if ((light.flags & LocalLightFlag::kBoxUpdated) == 0) return 0;
    if ((light.flags & LocalLightFlag::kNoBox4) != 0) return 0;
    if ((light.flags & LocalLightFlag::kNoBox9) != 0) return 0;
    if (IsOutOfCullCamera(*pCullCamera, light.boxWorld)) return 0;
    if ((TestOccluderBox(*pOccluder, light.boxWorld) & 1u) == 0) return 0;
    if (light.intensity == 0.0f) return 0;
    if (light.distanceFade == 0.0f) return 0;

    const u16 shapeCount = model.pShapes->shapeIndexCount;
    if (shapeCount == 0) {
        UpdateLightSignBits(light, params);
        return 0;
    }
    const u16 viewSlot = static_cast<u16>(lightIndex - perList * list);
    const u32 lodBits = (model.lod & RecordState::kLodMask) << RecordState::kLodShift;
    bool any = false;
    for (u32 k = 0; k < shapeCount; k++) {
        const ShapeListItem* pShape = model.pShapes->GetShapeItem(model.pShapes->pShapeIndices[k]);
        if ((model.pMaterials[pShape->materialIndex].passFlags & ShadowListPassFlag::kLightCaster) == 0) continue;
        const s32 taken = recordsTaken;
        recordsTaken = taken + 1;
        if (taken >= kMaxRecords) continue;
        ShapeListRecord& record = TakeRecord(*pRecordPool, static_cast<u32>(taken), pShape);
        any = true;
        record.state = CasterRecordState(*pShape, lodBits);
        record.subIndex = viewSlot;
        AppendRecord(*entry.pQueue, &record);
    }
    if (!UpdateLightSignBits(light, params)) return 0;
    if (!any) return 0;
    const u32 before = light.flags;
    light.flags = before | LocalLightFlag::kDrawDepth;
    if ((before & LocalLightFlag::kDrawDepth) != 0) return 1;
    const s32 i = casterLightCount;
    casterLightCount = i + 1;
    if (i < casterLightCapacity) ppCasterLights[i] = &slot;
    return 1;
}

u32 LocalShadowManager::AddCasterShapes(const CasterModel& model, s32 passFlagBit) {
    const u16 shapeCount = model.pShapes->shapeIndexCount;
    if (shapeCount == 0) return 0;
    const u32 passMask = (1u << (passFlagBit & 31)) & 0xffffu;
    bool any = false;
    for (u32 k = 0; k < shapeCount; k++) {
        const ShapeListItem* pShape = model.pShapes->GetShapeItem(model.pShapes->pShapeIndices[k]);
        if ((model.pMaterials[pShape->materialIndex].passFlags & passMask) == 0) continue;
        const s32 taken = recordsTaken;
        recordsTaken = taken + 1;
        if (taken >= kMaxRecords) continue;
        any = true;
        ShapeListRecord& record = TakeRecord(*pRecordPool, static_cast<u32>(taken), pShape);
        record.state = CasterRecordState(*pShape, 0u);
        AppendRecord(*pCasterQueue, &record);
    }
    if (!any) return 0;
    const s32 i = casterModelCount;
    casterModelCount = i + 1;
    if (i < casterModelCapacity) ppCasterModels[i] = &model;
    return 1;
}

u32 LocalShadowManager::AddCastersByModeA(const CasterModel& model, s32 passFlagBit) {
    if ((modeA & 1u) == 0 && (modeB & 1u) == 0) return 0;
    return AddCasterShapes(model, passFlagBit);
}

u32 LocalShadowManager::AddCastersByModeC(const CasterModel& model, s32 passFlagBit) {
    if (modeC != 1) return 0;
    if ((modeD & 1u) != 0) return 0;
    return AddCasterShapes(model, passFlagBit);
}

u32 AddSceneMaterialShapes(SceneMaterialList& list, const CasterModel& model) {
    const u16 shapeCount = model.pShapes->shapeIndexCount;
    if (shapeCount == 0) return 0;
    const u32 lodBits = (model.lod & RecordState::kLodMask) << RecordState::kLodShift;
    u32 any = 0;
    for (u32 k = 0; k < shapeCount; k++) {
        const ShapeListItem* pShape = model.pShapes->GetShapeItem(model.pShapes->pShapeIndices[k]);
        if ((model.pMaterials[pShape->materialIndex].passFlags & ShadowListPassFlag::kSceneMaterialList) == 0) continue;
        any = 1;
        const u32 taken = list.recordsTaken;
        list.recordsTaken = taken + 1;
        ShapeListRecord& record = TakeRecord(*list.pRecordPool, taken, pShape);
        record.state = CasterRecordState(*pShape, lodBits);
        AppendRecord(*list.pQueue, &record);
    }
    return any;
}

u32 SubmitModelShadowLists(CasterModel& model, ShadowListsScene& scene) {
    if (scene.pSignSource != nullptr && (model.passFlagsAny & ShadowListPassFlag::kSignUpdate) != 0)
        UpdateModelShadowSign(scene.pSignSource, model);
    ModelShadowParams& params = *model.pShadowParams;
    LocalShadowManager* pShadow =
        (params.flags & ModelShadowFlag::kSecondShadow) != 0 ? scene.pSecondLocalShadow : scene.pLocalShadow;

    u32 result = 0;
    if (pShadow != nullptr && (pShadow->flags & LocalManagerFlag::kEnabled) != 0) {
        LocalShadowManager& shadow = *pShadow;
        if ((model.passFlagsAny & ShadowListPassFlag::kLightCaster) != 0 && (shadow.modeA & 1u) == 0 &&
            (shadow.modeB & 1u) == 0)
            result = shadow.AddLightCasters(model, params);
        if ((model.passFlagsAny & ShadowListPassFlag::kDepthShadowCaster) != 0 &&
            (params.flags & ModelShadowFlag::kSkipCasters) == 0) {
            const u8 byModeA = (shadow.modeA & 1u) != 0 ? 1 : shadow.modeB;
            if (byModeA != 0) {
                result |= shadow.AddCastersByModeA(model, ShadowListPassFlag::kDepthShadowCasterBit);
            } else {
                const u8 modeCBlocks = shadow.modeC == 1 ? shadow.modeD : 1;
                if ((modeCBlocks & 1u) == 0 && (params.castersB & kModelCastersByModeC) != 0)
                    result |= shadow.AddCastersByModeC(model, ShadowListPassFlag::kDepthShadowCasterBit);
            }
        }
    }

    if (scene.pShapeList != nullptr && (model.passFlagsAny & ShadowListPassFlag::kSceneShapeList) != 0) {
        SceneShapeList& list = *scene.pShapeList;
        const u16 shapeCount = model.pShapes->shapeIndexCount;
        for (u32 k = 0; k < shapeCount; k++) {
            const ShapeListItem* pShape = model.pShapes->GetShapeItem(model.pShapes->pShapeIndices[k]);
            const u32 taken = list.recordsTaken;
            list.recordsTaken = taken + 1;
            ShapeListRecord& record = TakeRecord(*list.pRecordPool, taken, pShape);
            record.subIndex = static_cast<u16>(params.shapeListSubIndex);
            record.state = CasterRecordState(*pShape, 0u);
            AppendRecord(*list.pQueue, &record);
        }
        result = 1;
    }
    if (scene.pMaterialList != nullptr && (model.passFlagsAny & ShadowListPassFlag::kSceneMaterialList) != 0)
        result |= AddSceneMaterialShapes(*scene.pMaterialList, model);
    return result & 1u;
}

}  // namespace gsys
