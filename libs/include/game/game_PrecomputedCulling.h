#pragma once

#include <atomic>
#include <string>
#include <string_view>

#include "game/game_TaskQueue.h"
#include "gsys/gsys_ResourceLoad.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_SafeString.h"

namespace sead {
class Camera;
class Heap;
}  // namespace sead

namespace gsys {
struct GameBancParamResource;
struct ResourceReleaseQueue;
struct StageParamOwner;
}  // namespace gsys

namespace game {

struct GameData;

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
    static constexpr s32 Use_None = -10;      // not asked for yet
    static constexpr s32 Use_Queued = -11;    // the loading thread has it to do
    static constexpr s32 Use_Dropped = -14;   // to be given back

    virtual ~PrecomputedCullingEntry() = default;

    s32 useCount = Use_None;                        // +0x08: below 0: not to be used (Use_*)
    u8 isActive = 0;                                // +0x0c
    const PrecomputedCullingSet* pSet = nullptr;    // +0x10
    gsys::ResourceLoadHandle load{.state = 1};      // +0x18
    u8 reserved28[0x18] = {};
    u64 boxId = 0;                                  // +0x40
    sead::FixedSafeString<0x80> path;               // +0x48

    bool Acquire();
    void Release();
    /// Marks the entry as dropped when nothing uses it; returns the use count it had.
    s32 Drop();
};
static_assert(NN_OFFSETOF(PrecomputedCullingEntry, pSet) == 0x10);
static_assert(NN_OFFSETOF(PrecomputedCullingEntry, load) == 0x18);
static_assert(NN_OFFSETOF(PrecomputedCullingEntry, boxId) == 0x40);
static_assert(NN_OFFSETOF(PrecomputedCullingEntry, path) == 0x48);

/// The entries, over memory of their own; a free one holds the next free one
struct PrecomputedCullingEntryList {
    union Node {
        Node* pNextFree;
        u8 memory[sizeof(PrecomputedCullingEntry)];
    };

    s32 count = 0;                                  // +0x00
    s32 capacity = 0;                               // +0x04
    PrecomputedCullingEntry** ppEntries = nullptr;  // +0x08
    Node* pFree = nullptr;                          // +0x10
    Node* pNodes = nullptr;                         // +0x18

    PrecomputedCullingEntry* Find(u64 boxId) const;
    PrecomputedCullingEntry* Add();
    void RemoveLast();
    void Clear();
    /// Gives the dropped entries back; the others keep their order.
    void RemoveDropped();

private:
    void Free(PrecomputedCullingEntry* pEntry);
};
static_assert(sizeof(PrecomputedCullingEntryList) == 0x20);

/// The thread that loads the boxes' files (a sead::Thread)
class PrecomputedCullingThread {
public:
    virtual ~PrecomputedCullingThread() = default;
    virtual bool SendMessage(s64 message, s32 blockType) = 0;
};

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
    bool Contains(const T& item) const {
        for (s32 i = 0; i < count; ++i) {
            if (Get(i) == item) return true;
        }
        return false;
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

    void RequestDisplayUpdate() { std::atomic_ref<u32>(flagsFc).fetch_or(FlagFc_UpdateDisplay); }
};
static_assert(NN_OFFSETOF(PlacementGrid, flagsFc) == 0xfc);

/// The stage's box file
struct PrecomputedCullingBoxFile {
    static constexpr u32 Status_None = 0;
    static constexpr u32 Status_Requested = 1;
    static constexpr u32 Status_Ready = 2;
    static constexpr s32 Use_None = -10000;

    /// (not ported) Asks for the file; false when it cannot be.
    bool Request(const char* pPath);

    /// A use of the table, unless it is being given back
    bool Acquire();
    void Release();
    /// False when the table is in use
    bool Close();
    void Reset();

    u8 reserved00[8] = {};
    u32 status = Status_None;                       // +0x08
    s32 useCount = Use_None;                        // +0x0c: below 0: not to be used
    PrecomputedCullingBoxTable* pTable = nullptr;   // +0x10
    gsys::ResourceLoadHandle load;                  // +0x18
};
static_assert(NN_OFFSETOF(PrecomputedCullingBoxFile, pTable) == 0x10);
static_assert(NN_OFFSETOF(PrecomputedCullingBoxFile, load) == 0x18);

/// The event that runs: its cuts, each with a name
struct PrecomputedCullingEvent {
    struct Cut {
        u8 reserved00[8] = {};
        char* pName = nullptr;   // +0x08
        s32 nameSize = 0;        // +0x10
    };

    u8 reserved000[0xeb0] = {};
    s32 cutCount = 0;                // +0xeb0
    u8 reservedeb4[4] = {};
    Cut* const* ppCuts = nullptr;    // +0xeb8
    u8 reservedec0[0xf18 - 0xec0] = {};
    s32 cutIndex = 0;                // +0xf18

    /// Empty when there is no cut
    const char* GetCutName() const;
};
static_assert(NN_OFFSETOF(PrecomputedCullingEvent, ppCuts) == 0xeb8);
static_assert(NN_OFFSETOF(PrecomputedCullingEvent, cutIndex) == 0xf18);

/// The events, their part the culling reads
struct PrecomputedCullingEvents {
    u8 reserved00[0x68] = {};
    PrecomputedCullingEvent* pRunning = nullptr;   // +0x68
};
static_assert(NN_OFFSETOF(PrecomputedCullingEvents, pRunning) == 0x68);

/// The player's component 0x1f, its part the culling reads
struct PlayerComponent1f {
    u8 reserved000[0x9bc] = {};
    u8 unk9bc = 0;   // +0x9bc
    u8 unk9bd = 0;   // +0x9bd
};
static_assert(NN_OFFSETOF(PlayerComponent1f, unk9bd) == 0x9bd);

/// The engine's globals the update reads
struct PrecomputedCullingGlobals {
    PlacementGrid* pGrid = nullptr;
    const PrecomputedCullingEvents* pEvents = nullptr;
    const gsys::StageParamOwner* pStageOwner = nullptr;
    gsys::ResourceReleaseQueue* pReleaseQueue = nullptr;
    const sead::Camera* pCamera = nullptr;                  // null: none
    const GameData* pGameData = nullptr;                    // null: none

    void RequestDisplayUpdate() const {
        if (pGrid != nullptr) pGrid->RequestDisplayUpdate();
    }
};

// The engine's (not ported)
const PlayerComponent1f* GetPlayerComponent1f();            // null: none, or another thread has the player
bool GetStageName(sead::BufferedSafeString* pOut);          // f_805aaac0: false when there is no stage

/// The positions the boxes are found for
struct PrecomputedCullingPositions {
    static constexpr s32 Capacity = 10;

    nn::util::Float3 positions[Capacity] = {};
    s32 count = 0;

    void Add(const nn::util::Float3& position) {
        if (count < Capacity) positions[count++] = position;
    }
};

/// (not ported) Gives a table back to the heap it is of.
void FreePrecomputedCullingTable(u64* pTable, sead::Heap* pHeap);

/// The stage's name in its box file's path, from its parameter file's path
std::string GetPrecomputedCullingStage(std::string_view stagePath);

struct PrecomputedCulling {
    static constexpr u32 Flag48_Enabled = 1u << 1;
    static constexpr u32 Flag48_Loaded = 1u << 12;          // cleared when a list is lost
    static constexpr u32 Flag48_On = 0x1003;                // all of them
    static constexpr u32 Flag48_WasEnabled = 1u << 14;      // the previous update's Flag48_Enabled
    static constexpr u32 Flag48_WasEvent = 1u << 15;        // an event ran at the previous update
    static constexpr u32 Flag48_Unk17 = 1u << 17;           // the boxes' names are written (the engine shows them nowhere)
    static constexpr u32 Flag4c_On = 1u << 6;
    static constexpr u32 Flag4c_Pending = 1u << 7;          // an active box's list is not loaded yet
    static constexpr u32 Flag4c_Off = 1u << 8;
    static constexpr u32 State_None = 0;
    static constexpr u32 State_Failed = 1;                  // the stage has no box file
    static constexpr u32 State_Loading = 2;
    static constexpr u32 State_Loaded = 5;
    static constexpr u32 State_Clearing = 6;                // the lists of the stage before are given back

    u8 reserved00[0x48] = {};
    u32 flags48 = 0;                                        // +0x48: Flag48_*
    u32 flags4c = 0;                                        // +0x4c: Flag4c_*
    u32 state = 0;                                          // +0x50: State_*
    u8 reserved54[4] = {};
    u64 activeLowHashes = 0;                                // +0x58: the active lists' lowHashes
    nn::os::MutexType mutex;                                // +0x60
    nn::os::MutexType basePositionMutex;                    // +0x80
    nn::util::Float3 eye = {};                              // +0xa0: the camera's
    nn::util::Float3 unkac = {};                            // +0xac: its height counts as a second eye's (x NaN: none)
    u8 reservedb8[0xf8 - 0xb8] = {};
    PrecomputedCullingRing<nn::util::Float3> basePositions; // +0xf8: added to the camera eye
    u8 reserved110[0x180 - 0x110] = {};
    PrecomputedCullingBoxFile* pBoxFile = nullptr;          // +0x180
    gsys::GameBancParamResource* pStage = nullptr;          // +0x188: the stage the box file is of
    PrecomputedCullingEntryList entries;                    // +0x190
    PrecomputedCullingCandidate* pCandidates = nullptr;     // +0x1b0
    s32 candidateCapacity = 0;                              // +0x1b8
    s32 candidateCount = 0;                                 // +0x1bc
    PrecomputedCullingBoxRing activeBoxes;                  // +0x1c0: the boxes that hold a base position
    PrecomputedCullingBoxRing previousBoxes;                // +0x1d8: the previous update's
    PrecomputedCullingBoxRing keptBoxes;                    // +0x1f0: the boxes whose lists stay loaded
    u8 reserved208[0x228 - 0x208] = {};
    PrecomputedCullingThread* pThread = nullptr;            // +0x228
    nn::os::MutexType queueMutex;                           // +0x230
    TaskQueue<PrecomputedCullingEntry> queue;               // +0x250: the thread's work
    u8 reserved270[8] = {};
    s32 packedCount = 0;                                    // +0x278: the items of a full queue while it is packed
    s32 packedCapacity = 0;                                 // +0x27c
    PrecomputedCullingEntry** ppPacked = nullptr;           // +0x280

    /// True when every active box's list holds the hash
    bool IsHidden(u64 hash);

    /// Adds a base position unless one is nearer than 0.5.
    void AddBasePosition(const nn::util::Float3& position);

    /// Each frame
    void Update(const PrecomputedCullingGlobals& globals);

    // Its parts
    /// False when a running event turns the culling off
    bool UpdateEvent(const PrecomputedCullingGlobals& globals);
    /// For a stage that is not the one before. False when the box file of that one is in use.
    bool ChangeStage(gsys::GameBancParamResource* pResource, gsys::ResourceReleaseQueue* pReleaseQueue);
    /// Asks for the box file, waits for it, or clears the lists. True when there is a box file.
    bool UpdateState();
    void UpdateEye(const sead::Camera* pCamera);
    /// The eye, with it at the second height and the base positions
    void CollectPositions(PrecomputedCullingPositions* pPositions, bool isEventRunning,
                          const PrecomputedCullingGlobals& globals);
    /// Hands the boxes to load to the thread.
    void RequestLists();
    /// Gives the lists back that are not to be kept.
    void ReleaseLists();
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
    void UpdateStage(gsys::GameBancParamResource* pResource, const PrecomputedCullingGlobals& globals);
    void RequestBoxFile();
    void FinishBoxFile();
    void ClearLists();
    bool QueueEntry(PrecomputedCullingEntry* pEntry);
    void PackQueue();
    void LoseLists();
};
static_assert(NN_OFFSETOF(PrecomputedCulling, mutex) == 0x60);
static_assert(NN_OFFSETOF(PrecomputedCulling, basePositions) == 0xf8);
static_assert(NN_OFFSETOF(PrecomputedCulling, pBoxFile) == 0x180);
static_assert(NN_OFFSETOF(PrecomputedCulling, entries) == 0x190);
static_assert(NN_OFFSETOF(PrecomputedCulling, activeLowHashes) == 0x58);
static_assert(NN_OFFSETOF(PrecomputedCulling, pCandidates) == 0x1b0);
static_assert(NN_OFFSETOF(PrecomputedCulling, keptBoxes) == 0x1f0);
static_assert(NN_OFFSETOF(PrecomputedCulling, pThread) == 0x228);
static_assert(NN_OFFSETOF(PrecomputedCulling, queue) == 0x250);
static_assert(NN_OFFSETOF(PrecomputedCulling, ppPacked) == 0x280);

}  // namespace game
