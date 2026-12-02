#pragma once

#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace sead {
class Heap;
}  // namespace sead

namespace game {

/// The set of placement hashes one precomputed culling file hides (open addressing by hash mod size, 0: empty)
struct PrecomputedCullingSet {
    static constexpr u32 FileVersion = 2;

    /// Reads a box's file. False when it is not one, when a hash is there twice or when there is no memory.
    bool Parse(const void* pData, u32 dataSize, sead::Heap* pHeap);

    u8 reserved00[0x28] = {};
    u32 version = 0;                 // +0x28
    u32 unk2c = 0;                   // +0x2c
    u64 boxId = 0;                   // +0x30
    u64 lowHashes = 0;               // +0x38: a bit for each hash below 0x40
    u64* pHashes = nullptr;          // +0x40
    u64* pValues = nullptr;          // +0x48: the hashes again; null: nothing is found
    s32 count = 0;                   // +0x50
    s32 size = 0;                    // +0x54

    bool Contains(u64 hash) const;
};
static_assert(NN_OFFSETOF(PrecomputedCullingSet, boxId) == 0x30);
static_assert(NN_OFFSETOF(PrecomputedCullingSet, size) == 0x54);

/// A box whose file is loaded or loading
struct PrecomputedCullingEntry {
    u8 reserved00[8] = {};
    s32 useCount = 0;                               // +0x08: below 0: not to be used
    u8 isActive = 0;                                // +0x0c
    const PrecomputedCullingSet* pSet = nullptr;    // +0x10
    u8 reserved18[0x28] = {};
    u64 boxId = 0;                                  // +0x40

    bool Acquire();
    void Release();
};
static_assert(NN_OFFSETOF(PrecomputedCullingEntry, pSet) == 0x10);
static_assert(NN_OFFSETOF(PrecomputedCullingEntry, boxId) == 0x40);

/// A ring of box ids or positions
template <typename T>
struct PrecomputedCullingRing {
    T* pItems = nullptr;   // +0x00
    s32 capacity = 0;      // +0x08
    s32 first = 0;         // +0x0c
    s32 count = 0;         // +0x10

    const T& Get(s32 index) const { return pItems[Wrap(first + index)]; }
    void Clear() {
        first = 0;
        count = 0;
    }
    /// Nothing when the ring is full.
    void PushBack(const T& item) {
        if (count >= capacity) return;
        pItems[Wrap(first + count)] = item;
        ++count;
    }

private:
    s32 Wrap(s32 index) const { return index >= capacity ? index - capacity : index; }
};
using PrecomputedCullingBoxRing = PrecomputedCullingRing<u64>;
static_assert(sizeof(PrecomputedCullingBoxRing) == 0x18);

/// A box of the scene's box file
struct PrecomputedCullingBox {
    u64 id = 0;                    // +0x00
    nn::util::Float3 min = {};     // +0x08
    nn::util::Float3 max = {};     // +0x14

    /// With the box grown by the margins
    bool Contains(const nn::util::Float3& position, f32 marginXZ, f32 marginY) const;
};
static_assert(sizeof(PrecomputedCullingBox) == 0x20);

/// A box, or a free one, which holds the next free one
union PrecomputedCullingBoxNode {
    PrecomputedCullingBoxNode() : box() {}

    PrecomputedCullingBox box;
    PrecomputedCullingBoxNode* pNextFree;
};
static_assert(sizeof(PrecomputedCullingBoxNode) == 0x20);

struct PrecomputedCullingBoxTable {
    static constexpr u32 FileVersion = 2;

    /// Reads the scene's box file. False when it is not one, when a box does not fit or when there is no memory.
    bool Parse(const void* pData, u32 dataSize, sead::Heap* pBoxHeap);

    u8 reserved00[0x28] = {};
    u32 version = 0;                                // +0x28
    u8 reserved2c[4] = {};
    s32 count = 0;                                  // +0x30
    s32 capacity = 0;                               // +0x34
    PrecomputedCullingBox** ppBoxes = nullptr;      // +0x38
    PrecomputedCullingBoxNode* pFree = nullptr;     // +0x40
    PrecomputedCullingBoxNode* pNodes = nullptr;    // +0x48
    sead::Heap* pHeap = nullptr;                    // +0x50

private:
    PrecomputedCullingBox* AddBox();
    bool AllocateBoxes(u32 boxCount);
};
static_assert(NN_OFFSETOF(PrecomputedCullingBoxTable, ppBoxes) == 0x38);
static_assert(NN_OFFSETOF(PrecomputedCullingBoxTable, pHeap) == 0x50);

/// A box to load; the candidates are a heap, the highest priority first
struct PrecomputedCullingCandidate {
    u64 boxId = 0;
    s32 priority = 0;        // +0x08
    u8 containsPosition = 0;   // +0x0c
};
static_assert(sizeof(PrecomputedCullingCandidate) == 0x10);

/// The placements' grid, its word the culling writes
struct PlacementGrid {
    static constexpr u32 FlagFc_UpdateDisplay = 1u << 11;

    u8 reserved00[0xfc] = {};
    u32 flagsFc = 0;   // +0xfc
};
static_assert(NN_OFFSETOF(PlacementGrid, flagsFc) == 0xfc);

/// (not ported) Gives a table back to the heap it is of.
void FreePrecomputedCullingTable(u64* pTable, sead::Heap* pHeap);

struct PrecomputedCulling {
    static constexpr u32 Flag48_Loaded = 1u << 12;          // cleared when a list is lost
    static constexpr u32 Flag48_On = 0x1003;                // all of them
    static constexpr u32 Flag4c_On = 1u << 6;
    static constexpr u32 Flag4c_Pending = 1u << 7;          // an active box's list is not loaded yet
    static constexpr u32 Flag4c_Off = 1u << 8;
    static constexpr u32 State_Loaded = 5;

    u8 reserved00[0x48] = {};
    u32 flags48 = 0;                                        // +0x48
    u32 flags4c = 0;                                        // +0x4c
    u32 state = 0;                                          // +0x50
    u8 reserved54[4] = {};
    u64 activeLowHashes = 0;                                // +0x58: the active lists' lowHashes
    nn::os::MutexType mutex;                                // +0x60
    nn::os::MutexType basePositionMutex;                    // +0x80
    u8 reserveda0[0xf8 - 0xa0] = {};
    PrecomputedCullingRing<nn::util::Float3> basePositions; // +0xf8: added to the camera eye
    u8 reserved110[0x190 - 0x110] = {};
    s32 entryCount = 0;                                     // +0x190
    PrecomputedCullingEntry* const* ppEntries = nullptr;    // +0x198
    u8 reserved1a0[0x1b0 - 0x1a0] = {};
    PrecomputedCullingCandidate* pCandidates = nullptr;     // +0x1b0
    s32 candidateCapacity = 0;                              // +0x1b8
    s32 candidateCount = 0;                                 // +0x1bc
    PrecomputedCullingBoxRing activeBoxes;                  // +0x1c0: the boxes that hold a base position
    PrecomputedCullingBoxRing previousBoxes;                // +0x1d8: the previous update's
    PrecomputedCullingBoxRing keptBoxes;                    // +0x1f0: the boxes whose lists stay loaded

    /// True when every active box's list holds the hash
    bool IsHidden(u64 hash);

    /// Adds a base position unless one is nearer than 0.5.
    void AddBasePosition(const nn::util::Float3& position);

    // Parts of the per-frame update (cull_precomputed; its file streaming is not ported)
    /// The active boxes become the previous ones.
    void KeepPreviousBoxes();
    /// The active boxes, the boxes to load and (no event running) the boxes to keep, for the base positions
    void FindBoxes(const PrecomputedCullingBoxTable& table, const nn::util::Float3* pPositions, s32 positionCount,
                   bool isEventRunning);
    /// When the active boxes changed or are still pending: turns their lists on once all of them are loaded, and asks
    /// the grid to judge the placements again.
    void ActivateLists(PlacementGrid* pGrid);

private:
    void PushCandidate(const PrecomputedCullingBox& box, const nn::util::Float3& position, bool isInside);
    bool AreBoxesUnchanged() const;
    PrecomputedCullingEntry* FindEntry(u64 boxId) const;
};
static_assert(NN_OFFSETOF(PrecomputedCulling, mutex) == 0x60);
static_assert(NN_OFFSETOF(PrecomputedCulling, basePositions) == 0xf8);
static_assert(NN_OFFSETOF(PrecomputedCulling, entryCount) == 0x190);
static_assert(NN_OFFSETOF(PrecomputedCulling, activeLowHashes) == 0x58);
static_assert(NN_OFFSETOF(PrecomputedCulling, pCandidates) == 0x1b0);
static_assert(NN_OFFSETOF(PrecomputedCulling, keptBoxes) == 0x1f0);

}  // namespace game
