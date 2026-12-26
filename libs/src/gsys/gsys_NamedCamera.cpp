#include "gsys/gsys_NamedCamera.h"

#include "engine/engine_Calls.h"

#include "nn/util/util_Hash.h"

namespace gsys {

bool CameraNameGroup::Contains(u32 nameHash) const {
    if (count < 1 || static_cast<u32>(count - 1) >= capacity) return false;
    s32 low = 0;
    s32 high = count - 1;
    while (low < high) {
        const s32 middle = (low + high) / 2;
        if (pNameHashes[middle] == nameHash) return true;
        if (pNameHashes[middle] < nameHash) {
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    return pNameHashes[low] == nameHash;
}

s32 NamedCameraUser::GetLayer() const {
    for (const sead::ListNode* pNode = layers.next; pNode != &layers; pNode = pNode->next) {
        const s32 layer = nn::util::ContainerOf(pNode, &LayerItem::link)->layer;
        if (layer != NoLayer) return layer;
    }
    return NoLayer;
}

CameraNameTable* GetCameraNameTable() {
    constexpr usize kTableOffset = 0x38;
    return *reinterpret_cast<CameraNameTable* const*>(engine::pCameraNameOwner + kTableOffset);
}

const CameraManager::Entry* FindCameraEntry(const CameraManager& manager, u32 nameHash) {
    constexpr u32 NoSlot = 0xffffffff;
    CameraNameTable* pTable = GetCameraNameTable();
    if (pTable == nullptr) return nullptr;

    u32 slot = NoSlot;
    nn::os::LockMutex(&pTable->mutex);
    for (s32 i = 0; i < CameraNameTable::GroupCount; ++i) {
        if ((pTable->usedGroups >> i & 1) == 0 || pTable->pGroups[i] == nullptr) continue;
        const CameraNameGroup& group = *pTable->pGroups[i];
        if (slot == NoSlot && group.Contains(nameHash)) slot = group.slot;
    }
    nn::os::UnlockMutex(&pTable->mutex);
    if (slot == NoSlot) return nullptr;

    const s32 cameraIndex = manager.slots[slot < 16 ? slot : 0].cameraIndex;
    if (cameraIndex == -1 || cameraIndex >= 32) return nullptr;
    return &manager.entries[static_cast<u32>(cameraIndex) < 32 ? cameraIndex : 0];
}

const CameraManager::Entry* FindCameraEntry(const CameraManager& manager, const char* pName) {
    return FindCameraEntry(manager, nn::util::CalculateMurmur3Hash32(pName, 0));
}

const NamedCamera* FindNamedCamera(const CameraManager& manager, u32 nameHash) {
    const CameraManager::Entry* pEntry = FindCameraEntry(manager, nameHash);
    return pEntry != nullptr ? pEntry->pCamera : nullptr;
}

const NamedCamera* FindNamedCamera(const CameraManager& manager, const char* pName) {
    return FindNamedCamera(manager, nn::util::CalculateMurmur3Hash32(pName, 0));
}

}  // namespace gsys
