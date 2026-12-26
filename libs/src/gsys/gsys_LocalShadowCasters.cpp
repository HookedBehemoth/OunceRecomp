#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_Occluder.h"
#include "gsys/gsys_RenderQueue.h"
#include "gsys/gsys_SceneJobs.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"

// gsys::ModelManagerLink::SubmitShadowListsOwn and the lists it fills: the light's pass list (inline), the casters' list
// (gsys::LocalShadowManager::AddCastersByModeA, gsys::LocalShadowManager::AddCastersByModeC), the scene's shape list
// (inline) and material list (gsys::AddSceneMaterialShapes).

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
/// where the normal is negative, else the minimum (fused as the game's fmul / fmla)
f32 PlaneBoxDistance(const nn::util::Float4& plane, const sead::BoundBox3f& box) {
    const f32 x = plane.x < 0.0f ? box.max.x : box.min.x;
    const f32 y = plane.y < 0.0f ? box.max.y : box.min.y;
    const f32 z = plane.z < 0.0f ? box.max.z : box.min.z;
    return plane.w + nn::util::math::fma(z, plane.z, nn::util::math::fma(y, plane.y, plane.x * x));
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

/// The light's sign bits from the model's sign value, by atomic ors and ands (with kSignToLight; else both cleared).
/// Returns false when the value is 0 or NaN (both cleared)
bool UpdateLightSignBits(LocalShadowLight& light, const ModelInfo& info) {
    nn::os::AtomicRef<u32> flags(light.flags);
    constexpr auto kRelaxed = nn::os::MemoryOrder_Relaxed;
    if ((info.flags & ModelShadowFlag::kSignToLight) == 0) {
        flags.fetch_and(~LocalLightFlag::kPositiveSign, kRelaxed);
        flags.fetch_and(~LocalLightFlag::kNegativeSign, kRelaxed);
        return true;
    }
    if (info.shadowSign > 0.0f) {
        flags.fetch_or(LocalLightFlag::kPositiveSign, kRelaxed);
        flags.fetch_and(~LocalLightFlag::kNegativeSign, kRelaxed);
        return true;
    }
    if (info.shadowSign < 0.0f) {
        flags.fetch_and(~LocalLightFlag::kPositiveSign, kRelaxed);
        flags.fetch_or(LocalLightFlag::kNegativeSign, kRelaxed);
        return true;
    }
    flags.fetch_and(~LocalLightFlag::kPositiveSign, kRelaxed);
    flags.fetch_and(~LocalLightFlag::kNegativeSign, kRelaxed);
    return false;
}

/// A record's state: the shape's own model's material class, its group bit and the LOD bits
u16 CasterRecordState(const ShapeListItem& shape, u32 lodBits) {
    const u32 stateClass = shape.pModel->pMaterialSet->pMaterials[shape.materialIndex].stateClass & RecordState::kClassMask;
    const u32 group = (static_cast<u32>(shape.flags) >> 2) & 1u;
    return static_cast<u16>(stateClass | group << RecordState::kGroupBit | lodBits);
}

/// The model's LOD nibble in a record's state (its first view's LOD)
u32 CasterLodBits(const ModelUnit& model) {
    return (model.pLodBlocks->record.lod & RecordState::kLodMask) << RecordState::kLodShift;
}

/// A shape's pass flags, by the material set of the model the list takes
u16 ShapePassFlags(const ModelUnit& model, const ShapeListItem& shape) {
    return model.pMaterialSet->pMaterials[shape.materialIndex].passFlags;
}

/// The pool's record for the place taken (a place at or past the capacity takes record 0), set up for the shape
ShapeListRecord& TakeRecord(RecordPool& pool, u32 index, const ShapeListItem* pShape) {
    ShapeListRecord& record = pool.pRecords[index < pool.capacity ? index : 0u];
    record.pItem = pShape;
    record.mask = kAllPasses;
    record.subIndex = 0;
    record.sortKey = 0;
    return record;
}

/// A place taken in a counter by a relaxed atomic add (the cull's workers fill the lists at once)
s32 TakePlace(s32& counter) { return nn::os::AtomicRef<s32>(counter).fetch_add(1, nn::os::MemoryOrder_Relaxed); }
u32 TakePlace(u32& counter) { return nn::os::AtomicRef<u32>(counter).fetch_add(1u, nn::os::MemoryOrder_Relaxed); }

/// The record appended to the queue's records
void AppendRecord(RenderQueue& queue, ShapeListRecord* pRecord) { queue.ppRecords[TakePlace(queue.recordCount)] = pRecord; }

const ModelInfo* GetModelInfo(const ModelUnit& model) { return model.pParams != nullptr ? model.pParams->pInfo : nullptr; }

}  // namespace

u32 LocalShadowManager::AddLightCasters(ModelUnit& model, const ModelInfo& info) {
    const s32 lightIndex = info.localShadowLight;
    if (lightIndex == -1) return 0;
    const u32 slotIndex = static_cast<u32>(lightIndex) < slotCount ? static_cast<u32>(lightIndex) : 0u;
    LocalShadowLightSlot& slot = pSlots[slotIndex];
    if (slot.pLight == nullptr) return 0;
    LocalShadowLight& light = *slot.pLight;

    // The light's pass list and its view slot in it (a division by 0 gives 0, as the game's sdiv)
    const s32 perList = kLocalShadowLightsPerList[lightsPerListIndex];
    const s32 list = perList != 0 ? lightIndex / perList : 0;
    const u32 listIndex = static_cast<u32>(list) < passListCount ? static_cast<u32>(list) : 0u;
    const LightPassListEntry* pPassLists = pPassList;

    if ((light.flags & LocalLightFlag::kBoxUpdated) == 0) return 0;
    if ((light.flags & LocalLightFlag::kNoBox4) != 0) return 0;
    if ((light.flags & LocalLightFlag::kNoBox9) != 0) return 0;
    if (IsOutOfCullCamera(*pCullCamera, light.boxWorld)) return 0;
    const sead::BoundBox3f& box = light.boxWorld;
    if ((pOccluder->TestBox(box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z) & 1u) == 0) return 0;
    if (light.intensity == 0.0f) return 0;
    if (light.distanceFade == 0.0f) return 0;

    const u16 shapeCount = model.shapeIndexCount;
    if (shapeCount == 0) {
        UpdateLightSignBits(light, info);
        return 0;
    }
    const u16 viewSlot = static_cast<u16>(lightIndex - perList * list);
    const u32 lodBits = CasterLodBits(model);
    RenderQueue& queue = *pPassLists[listIndex].pQueue;
    bool any = false;
    for (u32 k = 0; k < shapeCount; k++) {
        // (the getter through the model's vtable: the game does not devirtualize it here)
        const ShapeListItem* pShape = model.GetShapeItem(model.pShapeIndices[k]);
        if ((ShapePassFlags(model, *pShape) & ShadowListPassFlag::kLightCaster) == 0) continue;
        const s32 taken = TakePlace(recordsTaken);
        if (taken >= kMaxRecords) continue;
        ShapeListRecord& record = TakeRecord(*pRecordPool, static_cast<u32>(taken), pShape);
        record.state = CasterRecordState(*pShape, lodBits);
        any = true;
        record.subIndex = viewSlot;
        AppendRecord(queue, &record);
    }
    if (!UpdateLightSignBits(light, info)) return 0;
    if (!any) return 0;
    const u32 before = nn::os::AtomicRef<u32>(light.flags).fetch_or(LocalLightFlag::kDrawDepth, nn::os::MemoryOrder_Relaxed);
    if ((before & LocalLightFlag::kDrawDepth) != 0) return 1;
    const s32 i = TakePlace(casterLightCount);
    if (i < casterLightCapacity) ppCasterLights[i] = &slot;
    return 1;
}

u32 LocalShadowManager::AddCasterShapes(ModelUnit& model, s32 passFlagBit) {
    const u16 shapeCount = model.shapeIndexCount;
    if (shapeCount == 0) return 0;
    const u32 passMask = (1u << (passFlagBit & 31)) & 0xffffu;
    bool any = false;
    for (u32 k = 0; k < shapeCount; k++) {
        const ShapeListItem* pShape = model.GetShapeItem(model.pShapeIndices[k]);
        if ((ShapePassFlags(model, *pShape) & passMask) == 0) continue;
        const s32 taken = TakePlace(recordsTaken);
        if (taken >= kMaxRecords) continue;
        any = true;
        ShapeListRecord& record = TakeRecord(*pRecordPool, static_cast<u32>(taken), pShape);
        record.state = CasterRecordState(*pShape, 0u);
        AppendRecord(*pCasterQueue, &record);
    }
    if (!any) return 0;
    const s32 i = TakePlace(casterModelCount);
    if (i < casterModelCapacity) ppCasterModels[i] = &model;
    return 1;
}

u32 LocalShadowManager::AddCastersByModeA(ModelUnit& model, s32 passFlagBit) {
    if ((modeA & 1u) == 0 && (modeB & 1u) == 0) return 0;
    return AddCasterShapes(model, passFlagBit);
}

u32 LocalShadowManager::AddCastersByModeC(ModelUnit& model, s32 passFlagBit) {
    if (modeC != 1) return 0;
    if ((modeD & 1u) != 0) return 0;
    return AddCasterShapes(model, passFlagBit);
}

u32 AddSceneMaterialShapes(EnvB08& list, ModelUnit& model) {
    const u16 shapeCount = model.shapeIndexCount;
    if (shapeCount == 0) return 0;
    const u32 lodBits = CasterLodBits(model);
    u32 any = 0;
    for (u32 k = 0; k < shapeCount; k++) {
        const ShapeListItem* pShape = model.GetShapeItem(model.pShapeIndices[k]);
        if ((ShapePassFlags(model, *pShape) & ShadowListPassFlag::kSceneMaterialList) == 0) continue;
        any = 1;
        ShapeListRecord& record = TakeRecord(*list.pRecordPool, TakePlace(list.count), pShape);
        record.state = CasterRecordState(*pShape, lodBits);
        AppendRecord(*list.pQueue, &record);
    }
    return any;
}

u32 ModelManagerLink::SubmitShadowListsOwn(ModelUnit& model) {
    const RmScene& scene = *s_pEnvPlayer->pScene;
    const u16 passFlags = model.pMaterialSet->passFlagsAny;
    if (scene.pB90 != nullptr && (passFlags & ShadowListPassFlag::kSignUpdate) != 0) UpdateModelShadowSign(scene.pB90, model);
    const ModelInfo* pInfo = GetModelInfo(model);
    LocalShadowManager* pShadow =
        (pInfo->flags & ModelShadowFlag::kSecondShadow) != 0 ? scene.pSecondLocalShadow : scene.pLocalShadow;

    u32 result = 0;
    if (pShadow != nullptr && NN_UTIL_HAS_ANY(pShadow->flags, LocalManagerFlag::kEnabled)) {
        LocalShadowManager& shadow = *pShadow;
        if ((passFlags & ShadowListPassFlag::kLightCaster) != 0 && (shadow.modeA & 1u) == 0 && (shadow.modeB & 1u) == 0)
            result = shadow.AddLightCasters(model, *pInfo);
        if ((passFlags & ShadowListPassFlag::kDepthShadowCaster) != 0 && (pInfo->flags & ModelShadowFlag::kSkipCasters) == 0) {
            const u8 byModeA = (shadow.modeA & 1u) != 0 ? 1 : shadow.modeB;
            if (byModeA != 0) {
                result |= shadow.AddCastersByModeA(model, ShadowListPassFlag::kDepthShadowCasterBit);
            } else {
                const u8 modeCBlocks = shadow.modeC == 1 ? shadow.modeD : 1;
                if ((modeCBlocks & 1u) == 0 && NN_UTIL_HAS_ANY(pInfo->flags8c, ModelInfoCastFlag::CastersByModeC))
                    result |= shadow.AddCastersByModeC(model, ShadowListPassFlag::kDepthShadowCasterBit);
            }
        }
    }

    if (scene.pViewBlocks != nullptr && (passFlags & ShadowListPassFlag::kSceneShapeList) != 0) {
        EnvViewBlocks& list = *scene.pViewBlocks;
        const u16 shapeCount = model.shapeIndexCount;
        if (shapeCount != 0) {
            const u16 subIndex = static_cast<u16>(GetModelInfo(model)->shapeListSubIndex);
            for (u32 k = 0; k < shapeCount; k++) {
                const ShapeListItem* pShape = model.GetShapeItem(model.pShapeIndices[k]);
                ShapeListRecord& record = TakeRecord(*list.pRecordPool, TakePlace(list.recordsTaken), pShape);
                record.subIndex = subIndex;
                record.state = CasterRecordState(*pShape, 0u);
                AppendRecord(*list.pQueue, &record);
            }
        }
        result = 1;
    }
    if (scene.pB08 != nullptr && (passFlags & ShadowListPassFlag::kSceneMaterialList) != 0)
        result |= AddSceneMaterialShapes(*scene.pB08, model);
    return result & 1u;
}

}  // namespace gsys
