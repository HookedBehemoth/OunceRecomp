#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_Water.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

namespace {

constexpr f32 NoHeight = -10000.0f;

}  // namespace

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
