#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_Water.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

namespace {

constexpr f32 NoHeight = -10000.0f;

/// The next free item, now active; null when there is none
WaterVolumeItem* AllocItem(WaterVolumeObject& volumes) {
    if (volumes.freeCount < 1) return nullptr;
    WaterVolumeItem* pItem = volumes.ppFree[--volumes.freeCount];
    if (pItem == nullptr) return nullptr;
    if (volumes.activeCount < volumes.activeCapacity) volumes.ppActive[volumes.activeCount++] = pItem;
    ResetWaterVolumeItem(*pItem, 0);
    return pItem;
}

}  // namespace

void RegisterWaterVolumeModel(WaterVolumeObject& volumes, ModelActor& actor, s32 mode) {
    if (actor.pResource && actor.pResource->pRow && (actor.pResource->pRow->isInvalidWaterVolume & 1u)) return;
    nn::os::LockMutex(&volumes.mutex);
    if (WaterVolumeItem* pItem = AllocItem(volumes)) {
        pItem->pModelUnit = &actor;
        pItem->flags = WaterVolumeItemFlag::None;
        pItem->unk68 = actor.pResource->unk88;
        pItem->height = NoHeight;
        SetWaterVolumeItemParams(*pItem);
        pItem->pModel = nullptr;
        const ActorInfoSwitches* pRow = actor.pResource->pRow;
        if (mode & 1) {
            pItem->flags = pItem->flags | WaterVolumeItemFlag::ModelVolume;
        } else if (pRow && pRow->isCalcWaterVolumeXZFromModel == 1) {
            pItem->flags = pItem->flags | WaterVolumeItemFlag::SizeFromModel;
        }
    }
    nn::os::UnlockMutex(&volumes.mutex);
}

void WaterVolumeObject::RegisterActor(const SceneActor& actor, u32 frame, s32 mode) {
    const ActorInfoSwitches* pRow = actor.pInfo->pSwitches;
    if (pRow && (pRow->isInvalidWaterVolume & 1u)) return;
    nn::os::LockMutex(&actorMutex);
    WaterVolumeItem* pItem = nullptr;
    for (s32 i = 0; i < actorItems.size() && pItem == nullptr; ++i) {
        if (actorItems[i]->pSource == &actor) pItem = actorItems[i];
    }
    if (pItem) {
        pItem->frame = frame;
    } else if (freeActorItems.size() > 0 && (pItem = freeActorItems[--freeActorItems.mPtrNum]) != nullptr) {
        actorItems.pushBack(pItem);
        ResetWaterVolumeItem(*pItem, 0);
        pItem->pSource = &actor;
        pItem->frame = frame;
        pItem->flags = WaterVolumeItemFlag::None;
        pItem->unk68 = actor.id;
        pItem->height = NoHeight;
        SetWaterVolumeItemParams(*pItem);
        if (mode & 1) {
            pItem->flags = pItem->flags | WaterVolumeItemFlag::ModelVolume;
        } else if (pRow && pRow->isCalcWaterVolumeXZFromModel == 1) {
            pItem->flags = pItem->flags | WaterVolumeItemFlag::SizeFromModel;
        }
    }
    nn::os::UnlockMutex(&actorMutex);
}

}  // namespace gsys
