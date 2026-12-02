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
    if (actor.pResource && actor.pResource->pRow && (actor.pResource->pRow->noWaterVolume & 1u)) return;
    nn::os::LockMutex(&volumes.mutex);
    if (WaterVolumeItem* pItem = AllocItem(volumes)) {
        pItem->pModelUnit = &actor;
        pItem->flags = 0;
        pItem->unk68 = actor.pResource->unk88;
        pItem->height = NoHeight;
        SetWaterVolumeItemParams(*pItem);
        pItem->pModel = nullptr;
        const ActorInfoSwitches* pRow = actor.pResource->pRow;
        if (mode & 1) {
            pItem->flags |= WaterVolumeItem::Flag_ModelVolume;
        } else if (pRow && pRow->unk6f == 1) {
            pItem->flags |= WaterVolumeItem::Flag_Unk2;
        }
    }
    nn::os::UnlockMutex(&volumes.mutex);
}

}  // namespace gsys
