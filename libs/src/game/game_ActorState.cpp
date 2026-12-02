// A placement's state: whether an area excludes it, its state's reset, the notes that it comes or goes, the game data's
// flags
#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>

#include "game/game_ActorJudge.h"

namespace game {

namespace {

constexpr u64 kPlacementsA[] = {
    0x8d432758df151371, 0xa68cdb700008a1b5, 0xd994b3861658a6ba, 0xdddf737d2a5f7b0f, 0x2523101c04ea2c9e,
    0x30350cbaeaaff8d9, 0x3c860e18b23caf0f, 0x3d6c327ae80d028b, 0x7070f9cc211774c9,
};

constexpr u64 kPlacementsB[] = {
    0x80966b8073ea88e3, 0x8aba912775cfeef1, 0x985f8e9cdbdd7ff6, 0xd848156ba98522b9, 0x764febda00a99935,
};

bool IsOneOf(const auto& hashes, u64 hash) {
    return std::find(std::begin(hashes), std::end(hashes), hash) != std::end(hashes);
}

f32 TransformRow(const nn::util::MatrixRowMajor4x3f& matrix, s32 row, const nn::util::Float3& position) {
    const auto& m = matrix.m[row];
    return m[0] * position.x + m[1] * position.y + m[2] * position.z + m[3];
}

bool IsInBox(const nn::util::MatrixRowMajor4x3f& matrix, const nn::util::Float3& position) {
    return std::fabs(TransformRow(matrix, 0, position)) <= 0.5f && std::fabs(TransformRow(matrix, 1, position)) <= 0.5f &&
           std::fabs(TransformRow(matrix, 2, position)) <= 0.5f;
}

bool IsInCylinder(const nn::util::MatrixRowMajor4x3f& matrix, const nn::util::Float3& position) {
    const f32 x = TransformRow(matrix, 0, position);
    const f32 height = TransformRow(matrix, 1, position);
    const f32 z = TransformRow(matrix, 2, position);
    return x * x + z * z < 1.0f && height > 0.0f && height < 1.0f;
}

void NotifyMaps(const ActorSlot& slot, bool isPresent) {
    MapList* pList = GetMapList();
    if (pList == nullptr) return;
    nn::os::LockMutex(&pList->mutex);
    for (MapInstance* pMap : pList->maps) {
        pMap->pPlacements->SetPresent(slot.hash, isPresent);
        if (slot.mapRangeIndex != ActorSlot::NoMapRange && pMap->id == slot.mapId) {
            pMap->AddToRange(slot.mapRangeIndex, isPresent ? -1 : 1);
        }
    }
    nn::os::UnlockMutex(&pList->mutex);
}

bool IsHidden(const ActorSlot& slot) {
    return (slot.flags98 & (ActorSlot::Flag98_HiddenMask | ActorSlot::Flag98_Unk31)) != 0;
}

ActorStateResult TryResetActorState(ActorSlot& slot, u32 mode, u32* pOld, u32* pNew) {
    const u32 kept = mode == 0 ? ~ActorSlot::Flag98_StateMask : ~ActorSlot::Flag98_StateMask | ActorSlot::Flag98_Unk7;
    std::atomic_ref<u32> flags(slot.flags98);
    u32 old = flags.load();
    do {
        if ((old & ActorSlot::Flag98_KeepsStateMask) != 0) return ActorStateResult::kKept;
        if (mode == 2 && (old & ActorSlot::Flag98_Unk7) != 0) return ActorStateResult::kKept;
        if ((old & ActorSlot::Flag98_Unk18) != 0) return ActorStateResult::kBusy;
        if (slot.actor != 0) {
            return (old & ActorSlot::Flag98_Unk19) != 0 ? ActorStateResult::kBusy : ActorStateResult::kHasActor;
        }
    } while (!flags.compare_exchange_weak(old, old & kept));
    *pOld = old;
    *pNew = old & kept;
    return ActorStateResult::kReset;
}

}  // namespace

bool ActorArea::Excludes(const nn::util::Float3& position, u64 hash) const {
    const Shape& shape = shapes[current];
    const auto& matrix = shape.matrix;
    if ((shape.flags & Flag_PlacementsA) != 0 && IsOneOf(kPlacementsA, hash)) return true;
    if ((shape.flags & Flag_PlacementsB) != 0 && IsOneOf(kPlacementsB, hash)) return true;
    if ((shape.flags & Flag_BelowHeight) != 0) return position.y < matrix.m[0][0];
    if ((shape.flags & Flag_AboveHeight) != 0) return position.y > matrix.m[0][0];
    if ((shape.flags & Flag_BelowHeightAndZ) != 0) return position.y < matrix.m[0][0] && position.z < matrix.m[0][1];
    if ((shape.flags & Flag_OutsideCylinder) != 0) return !IsInCylinder(matrix, position);
    if ((shape.flags & Flag_InsideCylinder) != 0) return IsInCylinder(matrix, position);
    if ((shape.flags & Flag_OutsideBox) != 0) return !IsInBox(matrix, position);
    if ((shape.flags & Flag_InsideBox) != 0) return IsInBox(matrix, position);
    return false;
}

bool IsActorAreaExcluded(const nn::util::Float3& position, u64 hash) {
    const ActorArea* pArea = GetActorArea();
    return pArea != nullptr && pArea->Excludes(position, hash);
}

const GameDataNameTable::Entry* GameDataNameTable::Find(u32 nameHash) const {
    if (pEntries == nullptr || capacity == 0) return nullptr;
    const u32 first = nameHash % capacity;
    u32 i = first;
    do {
        if (pEntries[i].nameHash == nameHash) return &pEntries[i];
        if (pEntries[i].nameHash == 0) return nullptr;
        i = i + 1 < capacity ? i + 1 : 0;
    } while (i != first);
    return nullptr;
}

bool GameData::GetBool(bool* pOut, u32 nameHash) const {
    if (nameHash == 0) return false;
    if (const auto* pEntry = boolNames.Find(nameHash)) {
        *pOut = pBools[pEntry->index < boolCount ? pEntry->index : 0].value != 0;
        return true;
    }
    if (const auto* pEntry = boolArrayNames.Find(nameHash)) {
        const GameDataBoolArray& array = pBoolArrays[pEntry->index < boolArrayCount ? pEntry->index : 0];
        if (array.GetCount() < 1) return false;
        *pOut = (array.pBits[0] & 1) != 0;
        return true;
    }
    return false;
}

bool MapPlacements::Contains(u64 hash) const {
    return pHashes != nullptr && hashCount > 0 && std::binary_search(pHashes, pHashes + hashCount, hash);
}

void MapPlacements::SetPresent(u64 hash, bool isPresent) {
    if (!Contains(hash)) return;
    for (Table& table : tables) {
        for (s32 i = 0; i < table.count; ++i) {
            Entry& entry = table.pEntries[i];
            if (entry.pObject == nullptr || entry.hash != hash) continue;
            entry.isPresent = isPresent ? 1 : 0;
            if (isPresent) {
                ShowMapPlacementObject(*entry.pObject);
            } else {
                HideMapPlacementObject(*entry.pObject);
            }
        }
    }
}

void NotifyActorShown(ActorSlot& slot) {
    const bool hasActor = slot.actor != 0 && (slot.actor & 1) == 0;
    if (!hasActor && (slot.flags98 & ActorSlot::Flag98_NotToldMask) != 0) return;
    NotifyMaps(slot, true);
    if (!IsHidden(slot)) SetGroupPresence(slot.hash, true);
    if (slot.pListener != nullptr) slot.pListener->OnPresenceChanged(true);
}

void NotifyActorHidden(ActorSlot& slot) {
    NotifyMaps(slot, false);
    if (IsHidden(slot)) SetGroupPresence(slot.hash, false);
    if (slot.pListener != nullptr) slot.pListener->OnPresenceChanged(false);
}

ActorStateResult ResetActorState(ActorSlot& slot, u32 mode) {
    u32 oldFlags = 0;
    u32 newFlags = 0;
    const ActorStateResult result = TryResetActorState(slot, mode, &oldFlags, &newFlags);
    if (result != ActorStateResult::kReset) return result;
    std::atomic_ref<u32>(slot.flags98).fetch_or(ActorSlot::Flag98_Placed);
    if ((oldFlags & ActorSlot::Flag98_HiddenMask) != 0 && (newFlags & ActorSlot::Flag98_HiddenMask) == 0) {
        NotifyActorShown(slot);
    }
    return result;
}

}  // namespace game
