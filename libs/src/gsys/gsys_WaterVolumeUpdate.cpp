#include <cfloat>
#include <cmath>
#include <cstring>

#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_SceneJobs.h"
#include "gsys/gsys_Water.h"
#include "nn/os/os_Mutex.h"

// The water volumes' frame step: the volumes follow the bodies the physics has for them, or the shapes of their models

namespace gsys {

namespace {

constexpr s32 kMaxRays = 0x80;   // a frame's new volumes

struct Box {
    nn::util::Float3 center;
    nn::util::Float3 size;
};

/// The unit cube to the box under the matrix (rounded as the engine's, which has the zeros of the size's matrix in it)
nn::util::MatrixRowMajor4x3f CalcBoxMatrix(const Box& box, const f32 (&rows)[3][3], const nn::util::Float3& translation) {
    nn::util::MatrixRowMajor4x3f out;
    const f32 base[3] = {translation.x, translation.y, translation.z};
    for (s32 i = 0; i < 3; ++i) {
        const f32* pRow = rows[i];
        out.m[i][0] = std::fma(box.size.x, pRow[0], 0.0f);
        out.m[i][1] = std::fma(box.size.y, pRow[1], 0.0f);
        out.m[i][2] = std::fma(box.size.z, pRow[2], 0.0f);
        f32 moved = std::fma(box.center.x, pRow[0], base[i]);
        moved = std::fma(box.center.y, pRow[1], moved);
        out.m[i][3] = std::fma(box.center.z, pRow[2], moved);
    }
    return out;
}

/// The height of a box matrix's top
f32 GetSurface(const nn::util::MatrixRowMajor4x3f& world) {
    const f32 top = std::fma(world.m[1][1], 0.5f, world.m[1][3]);
    return std::fma(world.m[1][2] + world.m[1][0], 0.0f, top);
}

nn::util::Float3 GetPosition(const SceneActor& actor, const SceneModelManager& models) {
    const SceneActorModel* pModel = models.GetModel(actor);
    if (pModel == nullptr || pModel->pInstance == nullptr) return actor.position;
    const auto& matrix = pModel->pInstance->matrix;
    return {matrix.m[0][3], matrix.m[1][3], matrix.m[2][3]};
}

bool Moves(const PhysicsBody& body) {
    const nn::util::Float3& v = body.velocity;
    const f32 speed = std::fma(v.z, v.z, std::fma(v.y, v.y, v.x * v.x));
    return speed > 0.0f || (body.flags & PhysicsBody::Flag_Unk26) != 0 || (body.flags & PhysicsBody::Flag_Unk10) == 0;
}

RmShadowBox MakeFallBox(const WaterVolumeItem& item, u32 state) {
    constexpr f32 kUnk6c = 0.1f;
    RmShadowBox box;
    box.unk0c = item.shapeKind != PhysicsShape::Kind_WaterA ? 1 : 0;
    box.state = state;
    constexpr u32 kOne = 0x3f800000;   // 1.0
    box.value14 = {kOne, kOne, kOne};
    box.value20 = 1.0f;
    box.matrix = item.fallWorld;
    box.extent = {1.0f, 1.0f, 1.0f};
    box.height = GetSurface(item.fallWorld);
    box.unk6c = kUnk6c;
    return box;
}

}  // namespace

PhysicsBody* PhysicsBodyPool::Find(s32 handle) {
    constexpr u32 kIndexMask = 0xffff;
    const u32 index = static_cast<u32>(handle) & kIndexMask;
    if (handle == NoHandle || index >= slotCount || pSlots == nullptr) return nullptr;
    PhysicsBodySlot& slot = pSlots[index];
    nn::os::LockMutex(&slot.mutex);
    const bool isHere = (slot.flags & PhysicsBodySlot::Flag_Empty) == 0 && slot.handle == handle;
    PhysicsBody* pBody = isHere ? slot.pBody : nullptr;
    nn::os::UnlockMutex(&slot.mutex);
    return pBody;
}

// ---- A volume --------------------------------------------------------------------------------------------------------

bool WaterVolumeItem::SetFromBody(PhysicsBody& body) {
    nn::os::LockMutex(&body.mutex);
    const PhysicsShape& shape = *body.pShape;
    nn::os::UnlockMutex(&body.mutex);
    const s32 kind = shape.GetKind();
    if (kind != PhysicsShape::Kind_WaterA && kind != PhysicsShape::Kind_WaterB) return false;
    sead::BoundBox3f bounds;
    bounds.min = {FLT_MAX, FLT_MAX, FLT_MAX};
    bounds.max = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
    shape.CalcBox(&bounds);

    const auto* pActor = static_cast<const ModelActor*>(pModelUnit);
    const bool isActorSize = (flags & Flag_Unk2) != 0;
    if (isActorSize && pActor != nullptr) {   // the actor's box, as high as the shape
        bounds.min.x = pActor->boxMin[0];
        bounds.min.z = pActor->boxMin[2];
        bounds.max.x = pActor->boxMax[0];
        bounds.max.z = pActor->boxMax[2];
    }
    Box box;
    box.center = {(bounds.max.x + bounds.min.x) * 0.5f, (bounds.max.y + bounds.min.y) * 0.5f,
                  (bounds.max.z + bounds.min.z) * 0.5f};
    box.size = {bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y, bounds.max.z - bounds.min.z};
    if (!isActorSize) {
        const auto& m = body.matrix.m;
        const f32 rows[3][3] = {{m[0][0], m[0][1], m[0][2]}, {m[1][0], m[1][1], m[1][2]}, {m[2][0], m[2][1], m[2][2]}};
        world = CalcBoxMatrix(box, rows, {m[0][3], m[1][3], m[2][3]});
    } else if (pActor != nullptr) {
        world = CalcBoxMatrix(box, pActor->rows, {pActor->translation[0], pActor->translation[1], pActor->translation[2]});
    }
    // (an actor's volume of the actor's size keeps its matrix; the engine's radius is then what the registers held)
    sphere.x = world.m[0][3];
    sphere.y = world.m[1][3];
    sphere.z = world.m[2][3];
    shapeKind = kind;
    f32 length = std::fma(box.size.y, box.size.y, box.size.x * box.size.x);
    length = std::fma(box.size.z, box.size.z, length);
    sphere.w = std::sqrt(length);
    return true;
}

void WaterVolumeItem::FindBody(const nn::util::Float3& position, f32 startHeight, PhysicsWorld& physics,
                               PhysicsWorld::WaterRay ray) {
    const f32 side = startHeight * 0.0f;
    const nn::util::Float3 from = {position.x + side, position.y + startHeight, position.z + side};
    const nn::util::Float3 to = {position.x, position.y + -1.0f, position.z};
    PhysicsBody* pBody = physics.CastWaterRay(from, to, ray);
    if (pBody == nullptr || !SetFromBody(*pBody)) {
        sphere.x = position.x;
        sphere.y = position.y;
        sphere.z = position.z;
        return;
    }
    nn::os::LockMutex(&pBody->mutex);
    if ((pBody->flags & PhysicsBody::Flag_NoHandle) != 0) {
        handle = PhysicsBodyPool::NoHandle;
    } else {
        if (pBody->handle == PhysicsBodyPool::NoHandle) pBody->handle = physics.pBodies->MakeHandle(*pBody);
        handle = pBody->handle;
    }
    nn::os::UnlockMutex(&pBody->mutex);
    flags |= Flag_Found | Flag_HasBody;
}

void WaterVolumeItem::FollowBody(PhysicsWorld& physics) {
    PhysicsBody* pBody = physics.pBodies->Find(handle);
    if (pBody != nullptr && Moves(*pBody)) SetFromBody(*pBody);
}

void WaterVolumeItem::FindShapes(const SceneModelManager& models) {
    constexpr s32 kMaxSlotUnk38 = 3;
    constexpr u32 kSlotUnk12 = 1u << 12;
    pModel = nullptr;
    pInstance = nullptr;
    pVolumeShape = nullptr;
    pSurfaceShape = nullptr;
    const ModelUnit* pUnit = nullptr;
    if (pSource != nullptr) {
        const ResourceSlot* pSlot = pSource->pSlot;
        if (pSlot == nullptr || static_cast<u32>(pSlot->unk38) > kMaxSlotUnk38 || (pSlot->status & kSlotUnk12) != 0) return;
        pUnit = pSlot->GetReadyUnit(GetModelLoaders());
        const SceneActorModel* pActorModel = models.GetModel(*pSource);
        if (pUnit == nullptr || pActorModel == nullptr || pActorModel->pActor != pSource) return;
        pInstance = pActorModel->pInstance;
    } else if (pModelUnit != nullptr) {
        pUnit = static_cast<const ModelActor*>(pModelUnit)->pModel->GetList()->pUnits[0].pModel;
    }
    pModel = reinterpret_cast<const WaterVolumeModel*>(pUnit);   // (the unit's fields the volume reads)
    if (pUnit == nullptr) return;
    for (u32 i = 0; i < pUnit->shapeIndexCount; ++i) {
        const ShapeListItem* pShape = pUnit->GetShapeItem(pUnit->pShapeIndices[i]);
        const MaterialResource* pMaterial = pShape->pMaterial;
        if (pVolumeShape == nullptr && GetMaterialOptionBool(pMaterial, WaterVolumeOption) != 0) pVolumeShape = pShape;
        if (pSurfaceShape == nullptr && GetMaterialOptionBool(pMaterial, WaterVolumeSurfaceOption) != 0) pSurfaceShape = pShape;
    }
}

// ---- The volumes -----------------------------------------------------------------------------------------------------

void WaterVolumeObject::ListItem(WaterVolumeItem& item) {
    if (itemCount < itemCapacity) ppItems[itemCount++] = &item;
}

void WaterVolumeObject::FreeActorItem(WaterVolumeItem& item) {
    nn::os::LockMutex(&actorMutex);
    FreeWaterVolumeItem(item);
    for (s32 i = 0; i < actorItems.size(); ++i) {
        if (actorItems[i] != &item) continue;
        actorItems.mPtrNum -= 1;
        std::memmove(actorItems.data() + i, actorItems.data() + i + 1,
                     static_cast<size_t>(actorItems.size() - i) * sizeof(WaterVolumeItem*));
        freeActorItems.pushBack(&item);
        break;
    }
    nn::os::UnlockMutex(&actorMutex);
}

void WaterVolumeObject::UpdateActorItems(const EnvBe8& actors, const SceneModelManager& models, PhysicsWorld& world,
                                         s32* pRayCount) {
    constexpr s32 kMaxGone = 0x40;
    WaterVolumeItem* pGone[kMaxGone];
    s32 goneCount = 0;
    nn::os::LockMutex(&actorMutex);
    for (s32 i = 0; i < actorItems.size(); ++i) {
        WaterVolumeItem& item = *actorItems[i];
        const SceneActor& actor = *item.pSource;
        const bool isPlain = (actor.state & SceneActor::State_PlainMask) == SceneActor::State_Plain;
        if (!isPlain || actors.IsOver(item.frame) || actor.id != item.unk68) {
            if (goneCount < kMaxGone) pGone[goneCount++] = &item;
            continue;
        }
        if ((item.flags & WaterVolumeItem::Flag_FromModel) != 0) {
            if (!item.HasFoundBody()) continue;
            item.FindShapes(models);
            if (item.pModel != nullptr) ListItem(item);
            continue;
        }
        if ((item.flags & WaterVolumeItem::Flag_Found) == 0 && *pRayCount < kMaxRays) {
            item.FindBody(GetPosition(actor, models), rayStart, world, PhysicsWorld::WaterRay::Placed);
            *pRayCount += 1;
        }
        if (!item.HasFoundBody()) continue;
        item.FollowBody(world);
        ListItem(item);
    }
    for (s32 i = 0; i < goneCount; ++i) FreeActorItem(*pGone[i]);
    nn::os::UnlockMutex(&actorMutex);
}

void WaterVolumeObject::UpdateModelItems(const SceneModelManager& models, PhysicsWorld& world, s32* pRayCount) {
    nn::os::LockMutex(&mutex);
    for (s32 i = 0; i < activeCount; ++i) {
        WaterVolumeItem& item = *ppActive[i];
        if ((item.flags & WaterVolumeItem::Flag_FromModel) != 0) {
            if (!item.HasFoundBody()) continue;
            item.FindShapes(models);
            ListItem(item);
            continue;
        }
        if ((item.flags & WaterVolumeItem::Flag_Found) == 0 && *pRayCount < kMaxRays) {
            const f32 (&position)[3] = static_cast<const ModelActor*>(item.pModelUnit)->translation;
            item.FindBody({position[0], position[1], position[2]}, rayStart, world, PhysicsWorld::WaterRay::Made);
            *pRayCount += 1;
        }
        if (item.HasFoundBody()) ListItem(item);
    }
    nn::os::UnlockMutex(&mutex);
}

void WaterVolumeObject::UpdateFalls(f32 step, RmShadowBoxList& boxes) {
    using Item = WaterVolumeItem;
    constexpr f64 kMinFall = -0.001;
    bool isFalling = false;
    bool hasBox = false;
    for (s32 i = 0; i < actorItems.size(); ++i) {
        Item& item = *actorItems[i];
        if ((item.flags & (Item::Flag_Found | Item::Flag_HasBody | Item::Flag_FromModel)) != (Item::Flag_Found | Item::Flag_HasBody)) continue;
        if ((item.flags & Item::Flag_MainVolume) != 0) unk29c = GetSurface(item.world);
        if (step > 0.0f) {
            const f32 y = item.world.m[1][3];
            if (static_cast<f64>(item.height) + kMinFall > static_cast<f64>(y)) {
                if ((item.flags & Item::Flag_Falling) == 0) {
                    item.flags |= Item::Flag_Falling | Item::Flag_FallBox;
                    item.fallWorld = item.world;
                }
                isFalling = true;
            } else {
                item.flags &= static_cast<u16>(~Item::Flag_Falling);
            }
            item.height = y;
        }
        if ((item.flags & Item::Flag_FallBox) != 0) {
            hasBox = true;
            boxes.AddBox(MakeFallBox(item, RmShadowBox::State_Once));
        }
    }
    if (isFalling || !hasBox) return;
    constexpr u16 kFallen = Item::Flag_Found | Item::Flag_HasBody | Item::Flag_FallBox;
    for (s32 i = 0; i < actorItems.size(); ++i) {
        Item& item = *actorItems[i];
        if ((item.flags & kFallen) != kFallen) continue;
        item.flags &= static_cast<u16>(~Item::Flag_FallBox);
        boxes.AddBox(MakeFallBox(item, RmShadowBox::State_FadesOut));
    }
}

void WaterVolumeObject::UpdateFrame(f32 step, const EnvBe8& actors, RmShadowBoxList& boxes, const SceneModelManager& models,
                                    PhysicsWorld& world) {
    itemCount = 0;
    s32 rayCount = 0;
    UpdateActorItems(actors, models, world, &rayCount);
    UpdateModelItems(models, world, &rayCount);
    UpdateFalls(step, boxes);
}

}  // namespace gsys
