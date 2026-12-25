#include <cstring>

#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_SceneJobs.h"
#include "gsys/gsys_Water.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_Math.h"

// The water volumes' frame step: the volumes follow the bodies the physics has for them, or the shapes of their models

namespace gsys {

namespace {

constexpr s32 kMaxRays = 0x80;   // a frame's new volumes

/// The height of a box matrix's top
f32 GetSurface(const nn::util::MatrixRowMajor4x3f& world) {
    const f32 top = nn::util::math::fma(world.m[1][1], 0.5f, world.m[1][3]);
    return nn::util::math::fma(world.m[1][2] + world.m[1][0], 0.0f, top);
}

nn::util::Float3 GetPosition(const SceneActor& actor, const SceneModelManager& models) {
    const SceneActorModel* pModel = models.GetModel(actor);
    if (pModel == nullptr || pModel->pInstance == nullptr) return actor.position;
    const auto& matrix = pModel->pInstance->matrix;
    return {matrix.m[0][3], matrix.m[1][3], matrix.m[2][3]};
}

bool Moves(const PhysicsBody& body) {
    const nn::util::Float3& v = body.velocity;
    const f32 speed = nn::util::math::fma(v.z, v.z, nn::util::math::fma(v.y, v.y, v.x * v.x));
    return speed > 0.0f || NN_UTIL_HAS_ANY(body.flags, PhysicsBodyFlag::Unk26) ||
        !NN_UTIL_HAS_ANY(body.flags, PhysicsBodyFlag::Unk10);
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
    const bool isHere = !NN_UTIL_HAS_ANY(slot.flags, PhysicsBodySlotFlag::Empty) && slot.handle == handle;
    PhysicsBody* pBody = isHere ? slot.pBody : nullptr;
    nn::os::UnlockMutex(&slot.mutex);
    return pBody;
}

// ---- The physics world ---------------------------------------------------------------------------------------------

PhysicsWorld PhysicsWorld::Of(const void* pSystem) {
    const u8* pWorld = *reinterpret_cast<const u8* const*>(static_cast<const u8*>(pSystem) + 0xc0);
    return {*reinterpret_cast<PhysicsBodyPool* const*>(pWorld + 0x108)};
}

// ---- A volume --------------------------------------------------------------------------------------------------------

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
    if (NN_UTIL_HAS_ANY(pBody->flags, PhysicsBodyFlag::NoHandle)) {
        handle = PhysicsBodyPool::NoHandle;
    } else {
        if (pBody->handle == PhysicsBodyPool::NoHandle) pBody->handle = physics.pBodies->MakeHandle(*pBody);
        handle = pBody->handle;
    }
    nn::os::UnlockMutex(&pBody->mutex);
    flags = flags | (WaterVolumeItemFlag::Found | WaterVolumeItemFlag::HasBody);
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
        pUnit = pSlot->GetReadyUnit();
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
        const bool isPlain = (actor.state & SceneActorState::PlainMask) == SceneActorState::Plain;
        if (!isPlain || actors.IsOver(item.frame) || actor.id != item.unk68) {
            if (goneCount < kMaxGone) pGone[goneCount++] = &item;
            continue;
        }
        if (NN_UTIL_HAS_ANY(item.flags, WaterVolumeItemFlag::FromModel)) {
            if (!item.HasFoundBody()) continue;
            item.FindShapes(models);
            if (item.pModel != nullptr) ListItem(item);
            continue;
        }
        if (!NN_UTIL_HAS_ANY(item.flags, WaterVolumeItemFlag::Found) && *pRayCount < kMaxRays) {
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
        if (NN_UTIL_HAS_ANY(item.flags, WaterVolumeItemFlag::FromModel)) {
            if (!item.HasFoundBody()) continue;
            item.FindShapes(models);
            ListItem(item);
            continue;
        }
        if (!NN_UTIL_HAS_ANY(item.flags, WaterVolumeItemFlag::Found) && *pRayCount < kMaxRays) {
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
        constexpr WaterVolumeItemFlag kBody = WaterVolumeItemFlag::Found | WaterVolumeItemFlag::HasBody;
        if ((item.flags & (kBody | WaterVolumeItemFlag::FromModel)) != kBody) continue;
        if (NN_UTIL_HAS_ANY(item.flags, WaterVolumeItemFlag::MainVolume)) mainSurfaceHeight = GetSurface(item.world);
        if (step > 0.0f) {
            const f32 y = item.world.m[1][3];
            if (static_cast<f64>(item.height) + kMinFall > static_cast<f64>(y)) {
                if (!NN_UTIL_HAS_ANY(item.flags, WaterVolumeItemFlag::Falling)) {
                    item.flags = item.flags | (WaterVolumeItemFlag::Falling | WaterVolumeItemFlag::FallBox);
                    item.fallWorld = item.world;
                }
                isFalling = true;
            } else {
                item.flags = item.flags & ~WaterVolumeItemFlag::Falling;
            }
            item.height = y;
        }
        if (NN_UTIL_HAS_ANY(item.flags, WaterVolumeItemFlag::FallBox)) {
            hasBox = true;
            boxes.AddBox(MakeFallBox(item, RmShadowBox::State_Once));
        }
    }
    if (isFalling || !hasBox) return;
    constexpr WaterVolumeItemFlag kFallen = WaterVolumeItemFlag::Found | WaterVolumeItemFlag::HasBody | WaterVolumeItemFlag::FallBox;
    for (s32 i = 0; i < actorItems.size(); ++i) {
        Item& item = *actorItems[i];
        if (!NN_UTIL_HAS_ALL(item.flags, kFallen)) continue;
        item.flags = item.flags & ~WaterVolumeItemFlag::FallBox;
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
