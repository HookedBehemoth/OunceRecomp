// The precomputed culling: the lists of hidden placements of the boxes the camera and the player are in
#include "game/game_PrecomputedCulling.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <new>

#include "sead/sead_Delegate1.h"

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

/// Placements no file hides
constexpr u64 kNeverHidden[] = {
    0x0b540899e75c7f50, 0x26bde1f70b1507c7, 0x38d7859c8cdfd532, 0x3eaa6e92d881146c, 0x4259f12ec4080833,
    0x42a98fa446a0626e, 0x44fcb5f58bfc8cdd, 0x451eb0c209f8416b, 0x4540f9e12e2525b0, 0x57d63c31a8017fb8,
    0x5b8ff90e8ea9ce19, 0x60dbd4c3c9daf7a0, 0x7555bb5cd3bb3032, 0x789ec948c8db9520, 0x7e33df1d6ee28f26,
    0x7fdccb196f146e8a, 0x86308fd0347ff324, 0x8afbb202ca27d066, 0x8b2b77dcfebebe13, 0x8e7a7af8220dc5f5,
    0x95d1a47768d727fb, 0x9872dd60f74177cf, 0xb291fca5625d69fe, 0xbff5762958c84414, 0xcfab7bc90d9c8249,
    0xd68d4d262340bf4e, 0xdbdb7123ffc211f9, 0xdfcf512b2caf19a6, 0xdff5b808cda490a0, 0xe7782f5fa5620bee,
    0xe8a6e818c97bf852, 0xe99e0ba2dc694700, 0xe9fddee5b982baea, 0xfc0faaf5ea14682f, 0xfe04dc2b58c53b37,
};

/// A box the engine makes wider by hand
constexpr u64 kWidenedBox = 0x939c55348b5b2455;
constexpr f32 kWidenedBoxMargin = 12.0f;

/// The file's values one after the other; past its end a value's missing bytes are 0.
class FileReader {
public:
    FileReader(const void* pData, u32 size) : m_pData(static_cast<const u8*>(pData)), m_Size(size) {}

    bool IsEnd() const { return m_Position >= m_Size; }

    template <typename T>
    T Read() {
        T value = {};
        const u32 size = std::min(static_cast<u32>(sizeof(T)), m_Size - m_Position);
        std::memcpy(&value, m_pData + m_Position, size);
        m_Position += size;
        return value;
    }

    nn::util::Float3 ReadFloat3() {
        nn::util::Float3 value;
        value.x = Read<f32>();
        value.y = Read<f32>();
        value.z = Read<f32>();
        return value;
    }

private:
    const u8* m_pData;
    u32 m_Size;
    u32 m_Position = 0;
};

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
        if (pHashes[index] == hash) return pValues != nullptr;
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

bool PrecomputedCullingSet::Parse(const void* pData, u32 dataSize, sead::Heap* pHeap) {
    if (dataSize == 0) return false;
    FileReader reader(pData, dataSize);
    version = reader.Read<u32>();
    if (version != FileVersion) return false;
    boxId = reader.Read<u64>();
    unk2c = reader.Read<u32>();
    const s32 tableSize = static_cast<s32>(std::max(reader.Read<u32>(), 1u) * 2);
    if (tableSize < 1) return false;
    auto* pHashTable = new (pHeap, alignof(u64), std::nothrow) u64[static_cast<u32>(tableSize)];
    if (pHashTable == nullptr) return false;
    auto* pValueTable = new (pHeap, alignof(u64), std::nothrow) u64[static_cast<u32>(tableSize)];
    if (pValueTable == nullptr) {
        FreePrecomputedCullingTable(pHashTable, pHeap);
        return false;
    }
    pHashes = pHashTable;
    pValues = pValueTable;
    count = 0;
    size = tableSize;
    std::fill_n(pHashes, size, 0);

    while (!reader.IsEnd()) {
        const u64 hash = reader.Read<u64>();
        if (std::find(std::begin(kNeverHidden), std::end(kNeverHidden), hash) != std::end(kNeverHidden)) continue;
        if (hash < 0x40) {
            lowHashes |= u64{1} << hash;
            continue;
        }
        const s32 first = static_cast<s32>(hash % static_cast<u64>(size));
        s32 index = first;
        while (pHashes[index] != 0) {
            if (pHashes[index] == hash) return false;
            index = index + 1 < size ? index + 1 : 0;
            if (index == first) return false;
        }
        pHashes[index] = hash;
        pValues[index] = hash;
        ++count;
    }
    return true;
}

bool PrecomputedCullingBoxTable::AllocateBoxes(u32 boxCount) {
    // The boxes, then the pointers to them
    auto* pMemory = new (pHeap, alignof(u64), std::nothrow)
        u8[u64{boxCount} * (sizeof(PrecomputedCullingBoxNode) + sizeof(PrecomputedCullingBox*))];
    if (pMemory == nullptr) return false;
    pNodes = reinterpret_cast<PrecomputedCullingBoxNode*>(pMemory);
    pFree = pNodes;
    for (u32 i = 0; i + 1 < boxCount; ++i) pNodes[i].pNextFree = &pNodes[i + 1];
    pNodes[boxCount - 1].pNextFree = nullptr;
    count = 0;
    capacity = static_cast<s32>(boxCount);
    ppBoxes = reinterpret_cast<PrecomputedCullingBox**>(pNodes + boxCount);
    return true;
}

PrecomputedCullingBox* PrecomputedCullingBoxTable::AddBox() {
    if (count >= capacity) return nullptr;
    PrecomputedCullingBoxNode* pNode = pFree;
    pFree = pNode->pNextFree;
    PrecomputedCullingBox* pBox = new (&pNode->box) PrecomputedCullingBox;
    ppBoxes[count++] = pBox;
    return pBox;
}

bool PrecomputedCullingBoxTable::Parse(const void* pData, u32 dataSize, sead::Heap* pBoxHeap) {
    pHeap = pBoxHeap;
    FileReader reader(pData, dataSize);
    version = reader.Read<u32>();
    if (version != FileVersion) return false;
    const s32 boxCount = reader.Read<s32>();
    if (boxCount < 1 || !AllocateBoxes(static_cast<u32>(boxCount))) return false;

    bool isEveryBoxRead = true;
    while (!reader.IsEnd()) {
        const u64 id = reader.Read<u64>();
        const nn::util::Float3 center = reader.ReadFloat3();
        reader.ReadFloat3();
        nn::util::Float3 halfSize = reader.ReadFloat3();
        PrecomputedCullingBox* pBox = AddBox();
        if (pBox == nullptr) {
            isEveryBoxRead = false;
            continue;
        }
        if (id == kWidenedBox) halfSize.x += kWidenedBoxMargin;
        pBox->id = id;
        pBox->min = {center.x - halfSize.x, center.y - halfSize.y, center.z - halfSize.z};
        pBox->max = {center.x + halfSize.x, center.y + halfSize.y, center.z + halfSize.z};
    }
    return isEveryBoxRead;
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
