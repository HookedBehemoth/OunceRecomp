#include "gsys/gsys_EyeOuterPool.h"

#include <cstring>

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelGroup.h"

namespace gsys {

s32 EyeOuterPool::Take() {
    nn::os::LockMutex(&mutex);
    s32 index = NoEntry;
    if (freeEntries.count > 0) {
        Entry& entry = *freeEntries.ppEntries[--freeEntries.count];
        usedEntries.Add(entry);
        index = entry.index;
    }
    nn::os::UnlockMutex(&mutex);
    return index;
}

void EyeOuterPool::GiveBack(s32 index) {
    Entry& entry = GetEntry(index);
    nn::os::LockMutex(&mutex);
    for (s32 i = 0; i < usedEntries.count; ++i) {
        if (usedEntries.ppEntries[i] != &entry) continue;
        std::memmove(usedEntries.ppEntries + i, usedEntries.ppEntries + i + 1,
                     static_cast<usize>(usedEntries.count - i - 1) * sizeof(Entry*));
        --usedEntries.count;
        freeEntries.Add(entry);
        break;
    }
    nn::os::UnlockMutex(&mutex);
}

void GiveBackEyeOuter(RmScene& scene, s32 index) {
    if (index != EyeOuterPool::NoEntry) scene.eyeOuters.GiveBack(index);
}

namespace {

// ShapeListItem::keyHigh: an order among the shapes of a place in the queue, and that place
constexpr u16 OrderMask = 0x3f;
constexpr u16 PlaceMask = 0x3c0;

void SetKey(ShapeListItem& item, u16 mask, u16 value) {
    item.keyHigh = static_cast<u16>((item.keyHigh & ~mask) | value);
    if (item.pModel != nullptr && item.pModel->pMaterialSet != nullptr) item.pModel->pMaterialSet->RebuildViewCaches();
}

}  // namespace

void OrderEyeOuter(const ModelUnit& eyeOuter, const ModelGroup& group) {
    constexpr s32 EyeOuterShapeCount = 2;
    for (s32 i = 0; i < group.headCount; ++i) {
        const ModelUnit& unit = *group.ppHeads[i]->pUnit;
        const ModelInfo& info = *unit.pParams->pInfo;
        if ((info.flags & ModelInfoFlag::SpecialBehave7) == 0) continue;
        const s32 count = static_cast<s32>(unit.GetShapeItemCount());
        for (s32 k = 0; k < count; ++k) {
            ShapeListItem& item = *unit.GetShapeItem(k);
            const u32 record = item.materialIndex < info.recordCount ? item.materialIndex : 0;
            if ((info.pRecords[record].flags & ModelInfoRecord::SpecialBehave7) == 0) continue;
            SetKey(item, OrderMask, 1);
            for (s32 s = 0; s < EyeOuterShapeCount; ++s) SetKey(*eyeOuter.GetShapeItem(s), PlaceMask, item.keyHigh & PlaceMask);
            return;
        }
    }
}

}  // namespace gsys
