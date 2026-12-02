// The precomputed culling: the lists of hidden placements of the boxes the camera and the player are in
#include "game/game_PrecomputedCulling.h"

#include <atomic>
#include <cmath>

namespace game {

namespace {

constexpr f32 kLoadMarginXZ = 10.0f;
constexpr f32 kEventLoadMarginXZ = 22.0f;
constexpr f32 kLoadMarginY = 10.0f;
constexpr f32 kKeepMarginXZ = 20.0f;
constexpr f32 kKeepMarginY = 25.0f;
constexpr s32 kInsidePriority = 200000;
constexpr s32 kOutsidePriority = 100000;
constexpr f32 kPriorityPerUnit = 10.0f;
constexpr f32 kMinBasePositionDistance = 0.5f;

bool HasBox(const PrecomputedCullingBoxRing& ring, u64 boxId) {
    for (s32 i = 0; i < ring.count; ++i) {
        if (ring.Get(i) == boxId) return true;
    }
    return false;
}

}  // namespace

bool PrecomputedCullingSet::Contains(u64 hash) const {
    if (hash == 0 || size == 0) return false;
    const s32 first = static_cast<s32>(static_cast<u32>(hash % static_cast<u64>(static_cast<s64>(size))));
    s32 index = first;
    do {
        if (pHashes[index] == hash) return pUnk48 != nullptr;
        if (pHashes[index] == 0) return false;
        index = index + 1 < size ? index + 1 : 0;
    } while (index != first);
    return false;
}

bool PrecomputedCullingEntry::Acquire() {
    std::atomic_ref<s32> count(useCount);
    s32 old = count.load();
    while (!count.compare_exchange_weak(old, old >= 0 ? old + 1 : old)) {
    }
    return old >= 0;
}

void PrecomputedCullingEntry::Release() {
    std::atomic_ref<s32> count(useCount);
    s32 old = count.load();
    while (!count.compare_exchange_weak(old, old > 0 ? old - 1 : old)) {
    }
}

bool PrecomputedCulling::IsHidden(u64 hash) {
    if ((flags48 & Flag48_On) != Flag48_On || (flags4c & Flag4c_On) == 0) return false;
    if (state != State_Loaded || activeBoxes.count == 0) return false;
    if ((flags4c & (Flag4c_Off | Flag4c_Pending)) != 0) return false;

    nn::os::LockMutex(&mutex);
    bool isHidden = true;
    for (s32 i = 0; i < entryCount && isHidden; ++i) {
        PrecomputedCullingEntry& entry = *ppEntries[i];
        if (entry.isActive != 1) continue;
        if (!entry.Acquire() || entry.pSet == nullptr) {
            isHidden = false;
            break;
        }
        isHidden = entry.pSet->Contains(hash);
        entry.Release();
    }
    nn::os::UnlockMutex(&mutex);
    return isHidden;
}

bool PrecomputedCullingBox::Contains(const nn::util::Float3& position, f32 marginXZ, f32 marginY) const {
    return min.x <= position.x + marginXZ && position.x - marginXZ <= max.x && min.y <= position.y + marginY &&
           position.y - marginY <= max.y && min.z <= position.z + marginXZ && position.z - marginXZ <= max.z;
}

void PrecomputedCulling::AddBasePosition(const nn::util::Float3& position) {
    if ((flags48 & Flag48_Loaded) == 0 || (flags4c & Flag4c_Off) != 0) return;

    nn::os::LockMutex(&basePositionMutex);
    bool isNear = false;
    for (s32 i = 0; i < basePositions.count && !isNear; ++i) {
        const nn::util::Float3& other = basePositions.Get(i);
        const f32 x = other.x - position.x;
        const f32 y = other.y - position.y;
        const f32 z = other.z - position.z;
        isNear = std::sqrt(x * x + y * y + z * z) < kMinBasePositionDistance;
    }
    if (!isNear) basePositions.PushBack(position);
    nn::os::UnlockMutex(&basePositionMutex);
}

void PrecomputedCulling::KeepPreviousBoxes() {
    previousBoxes.Clear();
    for (s32 i = 0; i < activeBoxes.count; ++i) previousBoxes.PushBack(activeBoxes.Get(i));
}

void PrecomputedCulling::FindBoxes(const PrecomputedCullingBoxTable& table, const nn::util::Float3* pPositions,
                                   s32 positionCount, bool isEventRunning) {
    candidateCount = 0;
    activeBoxes.Clear();
    keptBoxes.Clear();
    const f32 loadMarginXZ = isEventRunning ? kEventLoadMarginXZ : kLoadMarginXZ;
    for (s32 k = 0; k < table.count; ++k) {
        const PrecomputedCullingBox& box = *table.ppBoxes[k];
        for (s32 i = 0; i < positionCount; ++i) {
            const nn::util::Float3& position = pPositions[i];
            const bool isInside = box.Contains(position, 0.0f, 0.0f);
            if (isInside) activeBoxes.PushBack(box.id);
            if (box.Contains(position, loadMarginXZ, kLoadMarginY) && candidateCount != candidateCapacity) {
                PushCandidate(box, position, isInside);
            }
            if (!isEventRunning && box.Contains(position, kKeepMarginXZ, kKeepMarginY)) keptBoxes.PushBack(box.id);
        }
    }
}

void PrecomputedCulling::PushCandidate(const PrecomputedCullingBox& box, const nn::util::Float3& position,
                                       bool isInside) {
    const f32 x = (box.min.x + box.max.x) * 0.5f - position.x;
    const f32 y = (box.min.y + box.max.y) * 0.5f - position.y;
    const f32 z = (box.min.z + box.max.z) * 0.5f - position.z;
    const f32 distance = std::sqrt(x * x + y * y + z * z);

    PrecomputedCullingCandidate candidate;
    candidate.boxId = box.id;
    candidate.priority =
        (isInside ? kInsidePriority : kOutsidePriority) - static_cast<s32>(distance * kPriorityPerUnit);
    candidate.containsPosition = isInside ? 1 : 0;

    // Up the heap past the lower priorities
    s32 index = candidateCount++;
    while (index > 0) {
        const s32 parent = (index + 1) / 2 - 1;
        if (pCandidates[parent].priority >= candidate.priority) break;
        pCandidates[index] = pCandidates[parent];
        index = parent;
    }
    pCandidates[index] = candidate;
}

bool PrecomputedCulling::AreBoxesUnchanged() const {
    if (activeBoxes.count != previousBoxes.count) return false;
    for (s32 i = 0; i < previousBoxes.count; ++i) {
        if (!HasBox(activeBoxes, previousBoxes.Get(i))) return false;
    }
    for (s32 i = 0; i < activeBoxes.count; ++i) {
        if (!HasBox(previousBoxes, activeBoxes.Get(i))) return false;
    }
    return true;
}

PrecomputedCullingEntry* PrecomputedCulling::FindEntry(u64 boxId) const {
    for (s32 i = 0; i < entryCount; ++i) {
        if (ppEntries[i]->boxId == boxId) return ppEntries[i];
    }
    return nullptr;
}

void PrecomputedCulling::ActivateLists(PlacementGrid* pGrid) {
    if (AreBoxesUnchanged() && (flags4c & Flag4c_Pending) == 0) return;

    nn::os::LockMutex(&mutex);
    std::atomic_ref<u32>(flags4c).fetch_or(Flag4c_Pending);
    for (s32 i = 0; i < entryCount; ++i) ppEntries[i]->isActive = 0;
    activeLowHashes = 0;

    bool areAllLoaded = true;
    for (s32 i = 0; i < activeBoxes.count; ++i) {
        PrecomputedCullingEntry* pEntry = FindEntry(activeBoxes.Get(i));
        if (pEntry == nullptr || pEntry->useCount < 0) {
            areAllLoaded = false;
            break;
        }
        if (!pEntry->Acquire() || pEntry->pSet == nullptr) {
            flags48 &= ~Flag48_Loaded;
            areAllLoaded = false;
            break;
        }
        activeLowHashes |= pEntry->pSet->lowHashes;
        pEntry->isActive = 1;
        pEntry->Release();
    }
    if (areAllLoaded) {
        if (pGrid != nullptr) std::atomic_ref<u32>(pGrid->flagsFc).fetch_or(PlacementGrid::FlagFc_UpdateDisplay);
        std::atomic_ref<u32>(flags4c).fetch_and(~Flag4c_Pending);
    }
    nn::os::UnlockMutex(&mutex);
}

}  // namespace game
