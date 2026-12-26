#pragma once

#include "engine/engine_Boundary.h"
#include <cstddef>

#include "engine/engine_Job.h"
#include "engine/engine_Waits.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/os/os_Thread.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_Heap.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_SafeString.h"
#include "sead/sead_TreeMap.h"

namespace sead {
class FileDevice;
class Heap;
}
namespace gsys {
struct ThreadObject;
struct ThreadRegistry;
}

// The engine's resource system: handles, the units that hold loaded resources, and the manager's free units

namespace engine::res {

/// What the engine sets of a heap of its own (HeapHeader::flags, PagedHeap::flags)
enum class HeapFlag : u32 {
    None = 0,
    Locked = 1u << 0,      // its mutex is taken
    Disposing = 1u << 1,   // set before what was made in it is destroyed or finalized
};
NN_UTIL_ENUM_FLAGS(HeapFlag)

/// ResourceSource::flags
enum class ResourceSourceFlag : u16 {
    None = 0,
    Quiet = 1u << 0,        // a load that does not end is not reported; its cache cleared first
    CountsKind = 1u << 2,   // such a load marks the manager's failed kinds
    CastsHeap = 1u << 4,    // a clear casts its heap (CastSourceHeap) and drops the answer
    PagedHeap = 1u << 5,    // its heap is a PagedHeap
    HasWanted = 1u << 6,    // a clear (of no count) found the wanted free size
    BelowHigh = 1u << 7,    // and every free part it saw was below highFree
};
NN_UTIL_ENUM_FLAGS(ResourceSourceFlag)

/// A load argument's class (LoadArg::kind; the handle's kind)
enum class LoadArgKind : u8 {
    None = 0,
    File = 1,     // FileLoadArg
    Owned = 2,    // OwnedLoadArg
    Shared = 3,   // another handle's unit (SharedLoadArg); its statuses are not reported
};

/// A handle's status (Handle::status): what its request answered, then how its load ended. The failures (5..15) are
/// reported to the listener (ResourceListener::OnStatus); a failed unit's reason (UnitFlag bits 7..15) picks one
enum class HandleStatus : s32 {
    NoReason = -1,         // a failed unit of no reason (also: a caller's status before its load)
    None = 0,
    Loaded = 1,            // Queued, once its unit is ready
    Shared = 2,            // the unit was there and another handle holds it too (a shared load's)
    FirstHolder = 3,       // the unit was there: the handle is its first holder
    Queued = 4,            // a unit allocated and its load job queued
    NotFound = 5,          // the file is not there (not in the pack; UnitFlag::NotFound)
    UnkReason9 = 6,           // UnitFlag::UnkReason9
    NoMemory = 7,          // no unit, or no source gave the file's memory (UnitFlag::NoAllocator): the source marked failed
    Busy = 8,              // a load is asked already, or the unit is busy (also: made its own holder)
    UnitFailed = 9,        // its resource not made or not set up (UnitFlag::UnkReason10)
    UnkReason11 = 10,
    UnkReason12 = 11,
    NoOwnHeap = 12,        // UnitFlag::NoOwnHeap
    UnkReason14 = 13,
    UnkReason15 = 14,
    NoUnit = 15,           // the load ended without its unit (its ticket failed, or its load job is done)
};

/// Handle::flags: its state (one of Idle, Requested, Released) and whether that is final
enum class HandleFlag : u8 {
    None = 0,
    Idle = 1u << 0,        // the constructor's
    Requested = 1u << 1,   // a load was asked and not let go
    Released = 1u << 2,    // let go
    Done = 1u << 3,        // the state is final
    StateMask = Idle | Requested | Released,
    KeptMask = 0xf0,       // what a new request keeps
};
NN_UTIL_ENUM_FLAGS(HandleFlag)

/// Why a unit failed (ResourceUnit::unitFlags bits 7..15; Handle::TakeFailure reports them as statuses) and the unit's
/// other flags. The Unk ones are not read where libs knows of
enum class UnitFlag : u32 {
    None = 0,
    Uncounted = 1u << 0,      // its memory is not counted: marked Counted instead
    CountedFirst = 1u << 1,
    CountedSecond = 1u << 2,
    Counted = 1u << 3,
    SizeGiven = 1u << 4,      // the request gave the file's size
    Probed = 1u << 5,         // its device is of the marked class: its file looked for (FindFile) and read at once when
                              // found
    Unk6 = 1u << 6,           // the request's settings' unk1c
    NoAllocator = 1u << 7,    // (why it failed) no source gave its file's memory: HandleStatus::NoMemory
    NotFound = 1u << 8,       // (why it failed) its file's size or its file not found: HandleStatus::NotFound
    UnkReason9 = 1u << 9,     // (why it failed: no writer known yet; HandleStatus::UnkReason9 and on)
    UnkReason10 = 1u << 10,
    UnkReason11 = 1u << 11,
    UnkReason12 = 1u << 12,
    NoOwnHeap = 1u << 13,     // (why it failed) its own heap not made of the allocator: HandleStatus::NoOwnHeap
    UnkReason14 = 1u << 14,
    UnkReason15 = 1u << 15,
    Dropped = 1u << 16,       // no longer found: a request allocates another
    KeptUnheld = 1u << 17,    // stays in its tree with no holder (with UnitHoldFlag::Kept and UnitCacheFlag::KeepsResource, not failed)
    CountLater = 1u << 18,    // counted by the manager's count ring (+0x448)
    Holds = 1u << 19,         // a failed resource lets one holder go
    PrefersAlt = 1u << 21,    // the listener's alternative source first (UnitMemoryDesc)
    SecondPairsThread = 1u << 22,  // the second job's description's pairsThread
    NeedsSetUp = 1u << 23,    // a binary resource: made of the file, then set up
    ReadFailed = NoAllocator | NotFound,   // waited for, then let go
};
NN_UTIL_ENUM_FLAGS(UnitFlag)

/// ResourceUnit::treeFlags
enum class UnitTreeFlag : u8 {
    None = 0,
    InTree = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(UnitTreeFlag)

/// ResourceUnit::loadFlags
enum class UnitLoadFlag : u8 {
    None = 0,
    Unlisted = 1u << 0,      // not in its source's units; its read keeps the thread's file priority
    CompressionMask = 7u << 1,   // its extension's entry's compression, one bit each of 1..3 (UnitDesc::compression)
    SetUp = 1u << 4,
    HeapKindA = 1u << 5,     // (UnitDesc::heapKind 1) the allocator's heap kind
    HeapKindB = 1u << 6,     // (heapKind 2)
    SecondState = 1u << 7,   // the load settles with the second job instead of the status
};
NN_UTIL_ENUM_FLAGS(UnitLoadFlag)

/// ResourceUnit::holdFlags
enum class UnitHoldFlag : u8 {
    None = 0,
    Kept = 1u << 0,       // the description's isKept: kept with no holder (UnitFlag::KeptUnheld)
    SelfHeld = 1u << 1,   // held by itself (no handle): a holder more
};
NN_UTIL_ENUM_FLAGS(UnitHoldFlag)

/// ResourceUnit::cacheFlags
enum class UnitCacheFlag : u8 {
    None = 0,
    KeepsResource = 1u << 0,   // kept with no holder and its resource still made: cleared once cleaned up or failed
};
NN_UTIL_ENUM_FLAGS(UnitCacheFlag)

/// A unit's status (ResourceUnit::status)
enum class UnitStatus : s32 {
    None = 0,
    Unloaded = 1,         // its resource let go (UnloadResource)
    Finalizing = 4,
    CleanUpPending = 5,   // its resource's clean-up said not yet
    CleaningUp = 6,
    Reading = 7,
    Read = 8,             // the file is in; the resource is not made yet
    Failed = 9,
    Making = 10,
    Made = 11,            // made, not set up (or its set-up cleaned up)
    MakeFailed = 12,
    SettingUp = 13,
    Ready = 14,
    SetUpFailed = 15,
};

/// A failed unit's status: Failed, MakeFailed or SetUpFailed
constexpr bool IsFailedStatus(UnitStatus status) {
    const u32 value = static_cast<u32>(status);
    return value < 0x10 && ((0x9200u >> value) & 1) != 0;
}

/// How a unit's resource gets its heap (ResourceUnit::kind)
enum class UnitKind : u8 {
    None = 0,
    NoHeap = 1,      // allocated without a heap: the next taker's becomes its own
    OwnHeapA = 2,    // kinds whose resource is made with the unit's own heap (+0x70)
    MakesHeap = 3,   // its own heap is made of the next taker's
    NoOwnHeap = 4,
    OwnHeapB = 5,
};

/// The kinds of failed loads the manager saw (ResourceMgr::failedKinds)
enum class FailedKind : u32 {
    None = 0,
    DropsHolder = 0x4,   // (not a failure) a failed resource's unit lets its holder go
    Audio = 0x800,
    Other = 0x1400,
};
NN_UTIL_ENUM_FLAGS(FailedKind)

struct Factory;
struct Handle;
struct PathString;
struct UnitDesc;
struct UnitPathCall;
struct UnitRequest;
struct UnitTree;
class ResourceMgr;

/// What the engine reads of a source's heap (ResourceSource::pHeap): its name
struct ResourceSourceInfo {
    u8 reserved00[0x20];
    const char* pName;   // +0x20: "Audio...", "Sound..." mark failures by kind
};
static_assert(NN_OFFSETOF(ResourceSourceInfo, pName) == 0x20);

/// The heap a unit's resource is made with: a request's (one of the manager's heap pool's objects), or the unit's own
/// copy of it in the unit's allocator; the resource reads it while it is made or set up. An engine class, not a sead
/// heap (its first slots are its class's, its destructors +0x10 and +0x18); its virtual functions are the game's
struct GUEST_CLASS(vt_res_unit_heap) UnitHeap {
    /// Destroyed in place (a pool object's end)
    GUEST_VIRTUAL(0x10) void Finalize();
    /// Destroyed and deleted
    GUEST_VIRTUAL(0x18) void Destroy();
    /// The size a copy of it takes (the engine's class: 0x610 bytes); a unit's own heap is allocated this large
    GUEST_VIRTUAL(0x20) s32 GetCopySize() const;
    /// A copy of it made in the buffer (its names, its +0x20 and +0x21), or null when size is below GetCopySize
    GUEST_VIRTUAL(0x28) UnitHeap* MakeCopy(void* pBuffer, u64 size) const;
};

/// What the units' resources are made as: the engine's resource classes, whose root's table the binary resources' and
/// the pack's tables begin like (the class check, the destructor, the load data alignment). Their virtual functions
/// are the game's
struct GUEST_CLASS(vt_res_root, vt_res_binary, vt_res_binary_b, vt_res_pack) Resource {
    const void* pVirtuals;
    void* pData;           // +0x08: the file
    u32 size;              // +0x10
    u8 reserved14[0x20 - 0x14];
    UnitHeap* pHeap;       // +0x20: set while the resource is made or set up

    /// The resource as the class of the type object (a guarded static of the game's: the cast compares its address),
    /// that class or one derived from it, else null (+0x0; Resource::CastTo)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
    /// Destroyed (deleted)
    GUEST_VIRTUAL(0x18) void Destroy();
    /// The alignment its file wants (the engine's classes: 4)
    GUEST_VIRTUAL(0x20) s32 GetLoadDataAlignment();
};
static_assert(NN_OFFSETOF(Resource, pData) == 0x08);
static_assert(NN_OFFSETOF(Resource, pHeap) == 0x20);

/// The engine's binary file resources: made of their file, then set up (the base class's functions answer true)
struct GUEST_CLASS(vt_res_binary, vt_res_binary_b) BinaryResource : Resource {
    /// The resource made of the file with the allocator (false: failed)
    GUEST_VIRTUAL(0x48) bool Create(void* pFileData, u32 fileSize, sead::Heap* pAllocator);
    /// What was made of the file let go, with the unit's allocator the current heap
    GUEST_VIRTUAL(0x50) void Finalize();
    /// What the file holds set up (false: failed)
    GUEST_VIRTUAL(0x58) bool SetUp();
    /// Its set-up undone (false: not yet; the unit tries again later)
    GUEST_VIRTUAL(0x60) bool CleanUp();
};

/// A pack's resource: its files by name
struct GUEST_CLASS(vt_res_pack) PackResource : Resource {
    /// The pack's file of the name (its index by the name, then the file of the index), or null
    GUEST_VIRTUAL(0x30) void* FindFile(const sead::SafeString& name, void* pUnk);
    /// The name of its file of the index (false: no such file)
    GUEST_VIRTUAL(0x40) bool GetFileName(sead::SafeString* pName, s32 index) const;

    u8 reserved28[0x38 - 0x28];
    s32 fileCount;         // +0x38
};
static_assert(NN_OFFSETOF(PackResource, fileCount) == 0x38);

/// What the engine reads and sets of a heap of its own (a sead heap: a unit's allocator, a paged heap): its lock and
/// flags
struct HeapHeader {
    u8 reserved00[0x88];
    nn::os::MutexType mutex;     // +0x88: taken when HeapFlag::Locked
    HeapFlag flags;              // +0xa8
};
static_assert(NN_OFFSETOF(HeapHeader, mutex) == 0x88);
static_assert(NN_OFFSETOF(HeapHeader, flags) == 0xa8);

/// A heap that keeps its blocks in 64 KB pages of 4 KB cells, larger blocks in a tree (an engine class, a sead heap)
struct PagedHeap : sead::Heap {
    /// A large block (the tree is ordered by address: smaller ones on the left)
    struct Block {
        const Block* pLeft;
        const Block* pRight;     // +0x08
        u8 reserved10[8];
        uintptr_t address;       // +0x18
        u64 size;                // +0x20
    };
    /// What the engine reads of a page
    struct Page {
        u8 reserved00[0x18];
        u64 freeSize;            // +0x18
    };

    /// The size of the block at the address: a cell's count (4 KB each) in its page's table at +0x14 (a nibble a cell),
    /// else the tree's block, which is there
    u64 GetBlockSize(uintptr_t address);

    u8 reserved00[0x88];
    nn::os::MutexType mutex;     // +0x88: taken when HeapFlag::Locked
    HeapFlag flags;              // +0xa8
    u8 reservedac[0xb0 - 0xac];
    sead::OffsetList<Page> pages;   // +0xb0: its pages (the engine reads them from the last)
    u8 reservedc8[0xf8 - 0xc8];
    const Block* pBlocks;        // +0xf8
};
static_assert(NN_OFFSETOF(PagedHeap, mutex) == 0x88);
static_assert(NN_OFFSETOF(PagedHeap, flags) == 0xa8);
static_assert(NN_OFFSETOF(PagedHeap, pages) == 0xb0);
static_assert(NN_OFFSETOF(PagedHeap, pBlocks) == 0xf8);
static_assert(NN_OFFSETOF(PagedHeap::Block, address) == 0x18);
static_assert(NN_OFFSETOF(PagedHeap::Page, freeSize) == 0x18);

struct ResourceUnit;

/// A heap the units' files are loaded into and the units whose memory it holds (a unit's pSource, whose memory counts,
/// and pOwner, whose heap holds its allocator; the manager's sources, +0x6f0): those no handle holds are its cache,
/// let go when it is cleared
struct ResourceSource {
    /// Its units no handle holds let go (ResourceMgr::DiscardUnit), the oldest first: count of them, or all for a
    /// negative count, or (0) until its heap has wantedFree; how many (count, all the let go ones for a negative
    /// count; 0 for 0) (f_80fcabe0)
    GUEST_REPLACE(resource_source_clear_cache) s32 ClearCache(s32 count);
    /// A unit's allocator given back to its heap (HeapRelease): the unit off its lists first, the allocator a paged heap
    /// unless the unit's factory says otherwise; freeSize what the heap answers, the allocator cleared (f_836d6160)
    GUEST_REPLACE(resource_source_release_allocator) void ReleaseAllocator(sead::Heap** ppAllocator, ResourceUnit* pUnit);
    /// An allocator of size made on its heap (a frame heap for heap kind 2, else an exp heap; aligned 8 a direction,
    /// named), its cache reclaimed (Reclaim) and the make tried again when that let a unit go or the source casts its
    /// heap, then while units go (100 times); a made one puts the unit (without UnitLoadFlag::Unlisted) in its units. Null
    /// without a heap (f_836d5cd0)
    GUEST_REPLACE(resource_source_make_allocator) sead::Heap* MakeAllocator(u8 heapKind, u64 size, const sead::SafeString* pName, s32 direction, ResourceUnit* pUnit);
    /// Its cached units let go (the oldest first, as ClearCache's) until the heap answered at least size; false when
    /// it ran out of them (f_836d5f30)
    GUEST_REPLACE(resource_source_reclaim) bool Reclaim(u64 size);
    /// What the engine reads of its heap: its name
    const ResourceSourceInfo* GetHeapInfo() const { return reinterpret_cast<const ResourceSourceInfo*>(pHeap); }

    u8 reserved00[0x10];
    ResourceSourceFlag flags;           // +0x10
    u8 reserved12[6];
    sead::Heap* pHeap;                  // +0x18
    u64 wantedFree;                     // +0x20: a clear of no count lets units go until the heap has this (0: none)
    u64 highFree;                       // +0x28
    u8 reserved30[8];
    sead::OffsetList<ResourceUnit> units;    // +0x38: the units whose allocator its heap holds
    sead::OffsetList<ResourceUnit> unheld;   // +0x50: those of them no handle holds (its cache), the oldest first
    s32 hasFailed;                      // +0x68: set once (0 to 1)
    u8 reserved6c[4];
    nn::os::MutexType mutex;            // +0x70
    u64 freeSize;                       // +0x90: what the heap answered when a unit's allocator was last given back
    u8 reserved98[8];
    u64 countedSizes[2];                // +0xa0: its units' allocators' memory (ResourceUnit::CountMemory)
};
static_assert(NN_OFFSETOF(ResourceSource, flags) == 0x10);
static_assert(NN_OFFSETOF(ResourceSource, pHeap) == 0x18);
static_assert(NN_OFFSETOF(ResourceSource, wantedFree) == 0x20);
static_assert(NN_OFFSETOF(ResourceSource, units) == 0x38);
static_assert(NN_OFFSETOF(ResourceSource, unheld) == 0x50);
static_assert(NN_OFFSETOF(ResourceSource, hasFailed) == 0x68);
static_assert(NN_OFFSETOF(ResourceSource, mutex) == 0x70);
static_assert(NN_OFFSETOF(ResourceSource, freeSize) == 0x90);
static_assert(NN_OFFSETOF(ResourceSource, countedSizes) == 0xa0);

/// A handle's wait for the job that loads its resource (the engine's job queue)
using ResourceTicket = engine::JobTicket;

/// A load's argument: the engine's classes, the kind telling which (and the handle's kind)
struct LoadArg {
    const void* pVirtuals = nullptr;   // +0x00: the engine's class
    LoadArgKind kind = LoadArgKind::File;   // +0x08
    u8 priority = 1;                   // +0x09: the load job's
    u8 unk0a = 1;                      // +0x0a: 1 in every argument made (no reader known)
    u8 reserved0b[5] = {};
};
static_assert(sizeof(LoadArg) == 0x10);

/// What a game object keeps of a resource it asked for (0x28 bytes; the game's constructor leaves flags 1, the rest 0)
struct Handle {
    /// Asks for the file (or takes a shared load argument's unit) unless a load is asked already (status 8), then the
    /// resource when it is ready, else null; pStatus gets the status (texres_load_file)
    GUEST_REPLACE(texres_load_file) void* Load(const sead::SafeString& path, const LoadArg* pArg, HandleStatus* pStatus);
    /// The load's state made final once it settled: true when it is (f_80383bc0). The resource is made with pHeap.
    GUEST_REPLACE(resource_handle_update) bool Update(UnitHeap* pHeap = nullptr);
    /// A requested load that settled and is not final yet (f_836d7aa0)
    GUEST_REPLACE(resource_handle_is_load_done) bool IsLoadDone() const;
    /// A load that ended without its resource (f_80717dd0)
    GUEST_REPLACE(resource_handle_is_failed) bool IsFailed() const;
    /// A final load whose resource is there (f_801b13c0)
    GUEST_REPLACE(resource_handle_is_ready) bool IsReady() const;
    /// The engine's: the resource of a requested load once its unit settled (a failed one's: null), else null
    GUEST_CALL(resource_handle_resource) Resource* GetResource() const;
    /// The status to the manager's listener, with the unit's path (f_80387ce0)
    GUEST_REPLACE(resource_handle_report) void ReportStatus();
    /// The status from why the unit failed, reported; then Unload (f_81038b90)
    GUEST_REPLACE(resource_handle_take_failure) void TakeFailure();
    /// The unit's resource made once (MakeResource; the other handles wait for it), then the status reported; a
    /// failure (status 9) reported and unloaded (f_80387710). The resource is made with pHeap
    GUEST_REPLACE(resource_unit_finish) void FinishUnit(UnitHeap* pHeap);
    /// The ticket's job still runs
    bool IsTicketPending() const;
    /// The unit no longer changes under it (inlined by the queries)
    bool IsUnitSettled() const;

    /// Waits until the load's jobs have run: the ticket's, then the unit's two (f_8080c610)
    GUEST_REPLACE(resource_handle_wait_load) bool WaitLoad();
    /// Lets the resource go: waits for a pending load's job; the unit goes back to the manager (f_801b4090)
    GUEST_REPLACE(resource_handle_unload) void Unload();
    /// Unload, then the ticket's job is waited for and let go (texres_handle_release)
    GUEST_REPLACE(texres_handle_release) void Finalize();
    /// Lets the resource go as Unload does, the unit's holder let go by a job of the manager's when this is not its
    /// thread (f_801b5430)
    GUEST_CALL(res_handle_unload_queued) void UnloadQueued();

    HandleFlag flags = HandleFlag::Idle;     // +0x00
    LoadArgKind kind = LoadArgKind::None;    // +0x01: the load argument's
    HandleStatus status = HandleStatus::None;   // +0x04
    ResourceUnit* pUnit = nullptr;   // +0x08
    ResourceTicket ticket = {};      // +0x10
};
static_assert(NN_OFFSETOF(Handle, status) == 0x04);
static_assert(NN_OFFSETOF(Handle, pUnit) == 0x08);
static_assert(NN_OFFSETOF(Handle, ticket) == 0x10);
static_assert(sizeof(Handle) == 0x28);

/// LoadArgKind::Shared's
struct SharedLoadArg : LoadArg {
    const char* pOwnerName = nullptr;   // +0x10
    const Handle* pShared = nullptr;   // +0x18: whose unit is taken
    UnitHeap* pHeap = nullptr;         // +0x20: what the handle's update makes its resource with
};
static_assert(NN_OFFSETOF(SharedLoadArg, pShared) == 0x18);
static_assert(NN_OFFSETOF(SharedLoadArg, pHeap) == 0x20);

/// A unit's link in its table's tree, ordered by the path's hash, then the path (the engine's red-black tree)
struct UnitTreeNode : sead::TreeNode {
    u32 hash;               // +0x18: the path's CRC-32 (0: empty)
    const char* pKey;       // +0x20: the unit's path
    ResourceUnit* pUnit;    // +0x28
    UnitTree* pTree;        // +0x30: the tree it was linked in
};
static_assert(NN_OFFSETOF(UnitTreeNode, hash) == 0x18);
static_assert(NN_OFFSETOF(UnitTreeNode, pTree) == 0x30);
static_assert(sizeof(UnitTreeNode) == 0x38);

/// The units of a table by path (the engine's tree: its own insert, InsertUnitNode, and erase, EraseUnitNode)
struct UnitTree {
    /// The node of the path (by its hash, then the path), or null (inlined by f_801bb8e0)
    UnitTreeNode* Find(u32 hash, const char* pPath) const;

    void* unk00;
    sead::TreeNode* pRoot;   // +0x08
    s32 count;               // +0x10
};
static_assert(NN_OFFSETOF(UnitTree, pRoot) == 0x08);
static_assert(NN_OFFSETOF(UnitTree, count) == 0x10);

/// The units of one share of the paths (the owner picks it by the path)
struct UnitTable {
    /// The unit of the request's path: one in the tree taken for the handle (2: another holds it too, 3: the
    /// handle is its first holder) or made its own holder (8, also: busy, or an owned load without one); else one
    /// allocated (7: none), put in the tree and its load job queued (4); 5: the file is not in the pack (f_801bb8e0)
    GUEST_REPLACE(resource_unit_find_or_allocate) HandleStatus FindOrAllocate(UnitRequest& request);

    u8 reserved00[8];
    UnitTree tree;   // +0x08
};
static_assert(NN_OFFSETOF(UnitTable, tree) == 0x08);

/// A unit: one loaded (or loading) resource; the manager's array holds them
struct ResourceUnit {
    /// The second job queued, once, when the unit settles with it (UnitLoadFlag::SecondState): the pack's resource taken
    /// first (f_836e4f20)
    GUEST_REPLACE(resource_unit_submit_second) void SubmitSecondJob(u8 priority, bool isLoaded, const Handle* pPack);
    /// One more handle took the unit: the request's heap given to it (or freed to the manager's pool), then the second
    /// job (f_836e4b00)
    GUEST_REPLACE(resource_unit_take_heap) void TakeHeap(u8 priority, UnitHeap* pHeap, const Handle* pPack);
    /// The highest priority a load asked; the queued load job moved up with it (f_836e6350)
    GUEST_REPLACE(resource_unit_raise_priority) void RaisePriority(engine::JobQueue* pLoadQueue, engine::JobQueue* pQueue, u8 newPriority);
    /// The unit's flags, kind and heap set from the allocation's description and its request
    void Fill(const UnitDesc& desc);
    /// Marked in the manager's taken units, then its release job waited for (f_801bc280)
    GUEST_REPLACE(resource_unit_take_back) bool TakeBack();
    /// A unit no handle holds: off the manager's cache and its tree, its release job queued (f_836e48f0)
    GUEST_REPLACE(resource_unit_release) void Release();
    /// Its release job queued again ("ClearCache"); the result marked resubmitted (f_836e4a50)
    GUEST_REPLACE(resource_unit_queue_release) void QueueRelease(engine::JobDoneResult& result, const engine::JobDoneMessage& message);
    /// Off its table's tree, under the tree's lock (inlined by its callers)
    void LeaveTree();

    /// Its status, read as other threads may write it (relaxed)
    UnitStatus LoadStatus() const {
        return nn::os::AtomicRef<UnitStatus>(const_cast<UnitStatus&>(status)).load(nn::os::MemoryOrder_Relaxed);
    }
    /// Ready (14), or read (8) with its resource and set up
    bool IsResourceReady() const;
    /// Its resource made of the file and set up, by the first of its handles to finish; the others wait (from
    /// f_80387710). False when that failed
    bool MakeResource(UnitHeap* pHeap);
    /// Made once: the first to ask makes the resource (MakeResource), the others wait for it; false when it failed
    /// (f_836e50d0; inlined by Handle::FinishUnit)
    GUEST_REPLACE(resource_unit_make) bool Make(UnitHeap* pHeap);
    /// The second job's work, on an "ARes Compose" thread (its group's function): the resource made (Make, no heap)
    /// with the unit's pack as the thread's, then the pack let go (f_836e6ca0); true
    GUEST_REPLACE(resource_unit_run_second_job) bool RunSecondJob();
    /// Its memory counted (or queued for counting, or marked counted) after the resource is made or failed
    void CountOrQueue(UnitFlag flagsSeen);
    /// A failed resource lets go of the holder it had (UnitFlag::Holds)
    void DropHolder();
    /// Its allocator's memory added to its source's counts, each once (f_801b6540)
    GUEST_REPLACE(resource_unit_count_memory) void CountMemory();
    /// A unit popped off the manager's count ring: with an allocator, the allocator told (SettleAllocator), the unit
    /// marked counted and its memory counted; true (resource_unit_count_queued)
    GUEST_REPLACE(resource_unit_count_queued) bool CountQueued();
    /// Its allocator's memory: the owner's paged heap's block, else the allocator's own size
    u64 GetMemorySize() const;
    /// Its resource let go when no one holds it (false: held, already let go, or its clean-up not done): its load
    /// waited for and its pack let go; unless the load settled, its second job taken off (running: the unit back in the
    /// manager's cache, false) and a made resource cleaned up and finalized; then, with an allocator, its counts
    /// dropped, the resource destroyed with the allocator current and the allocator given back to its owner
    /// (f_801bdae0)
    GUEST_REPLACE(resource_unit_unload) bool UnloadResource();
    /// Once its release job ran (the count ring's drain): its second count dropped; a unit kept with no holder
    /// (UnitFlag::KeptUnheld) has its resource cleaned up but stays loaded, others are let go as UnloadResource's first
    /// part; a unit out of its tree is then unloaded (UnitFlag::Dropped), one in it goes on its owner's cache; false when
    /// its clean-up or second job is not done (f_801b71b0)
    GUEST_REPLACE(resource_unit_teardown) bool Teardown();
    /// Off its table's tree when no one holds it; whether no one does. (A held unit's return leaves the trees' lock
    /// taken, as the engine's.) (f_801b90b0)
    GUEST_REPLACE(resource_unit_leave_tree_if_unheld) bool LeaveTreeIfUnheld();

    /// The heap kind its allocator is made as (UnitMemoryDesc::heapKind): 1 for UnitLoadFlag::HeapKindA, else 2 for
    /// UnitLoadFlag::HeapKindB, else 0
    u8 GetHeapKind() const {
        return NN_UTIL_HAS_ANY(loadFlags, UnitLoadFlag::HeapKindA) ? 1 : (nn::util::ToUnderlying(loadFlags) >> 5) & 2;
    }
    /// The call tried with the compressed name its extension's entry says (".szs" for 1, ".zs" for 2; the entry of the
    /// pack's group when inPack, else of the files in none), then with the path as it is, until the call answers true
    /// (the path then keeps that name); nothing for an empty path (f_836e5fe0)
    GUEST_REPLACE(resource_unit_try_paths) void TryPaths(PathString& path, bool inPack, UnitPathCall& call);
    /// Its file's size: from its pack (when it has one and no device: the pack let go when the file is not there), else
    /// from the manager's device; 0 when neither has it (f_801b61a0)
    GUEST_REPLACE(resource_unit_read_file_size) u64 ReadFileSize();
    /// Whether its file is found (UnitFlag::Probed): on its device (of the marked class), else in its pack; not found:
    /// the pack let go and the flag cleared (f_801b23b0)
    GUEST_REPLACE(resource_unit_find_file) bool FindFile();
    /// Its file read (fs priority 2, or 1 for the argument's priority; not with UnitLoadFlag::Unlisted): from its device, else
    /// from its pack (not there: the pack let go and the manager's device tried), else from the manager's device;
    /// then a made unit resource (CastUnitResource) to be made later is status 8, a failed read 9, else its memory
    /// counted and status 8, the made event signalled. True for status 8 (f_801b7d30)
    GUEST_REPLACE(resource_unit_load) bool Load(const LoadArg* pArg);

    u8 priority;                // +0x00: the highest a load asked (0..4)
    u8 isUnheld;                // +0x01: allocated without a handle
    u8 isReleased;              // +0x02: let go (no holder, or its resource cleaned up): its owner's cache may drop it; cleared
                                //        when a handle takes it; set: no second count
    UnitTreeFlag treeFlags;         // +0x03
    UnitLoadFlag loadFlags;         // +0x04
    UnitHoldFlag holdFlags;         // +0x05
    UnitCacheFlag cacheFlags;   // +0x06
    UnitKind kind;              // +0x07
    u8 unk08;                   // +0x08: 0 (no reader known)
    u8 reserved09[3];
    UnitFlag unitFlags;           // +0x0c: bits 7..15 why it failed (Handle::TakeFailure)
    UnitStatus status;          // +0x10
    s32 alignment;              // +0x14: the request's, else the factory's, else its heap's
    ResourceSource* pSource;    // +0x18
    ResourceSource* pOwner;     // +0x20: its allocator is of this source's heap; in its lists
    ResourceSource* pRequestedSource;   // +0x28: the request's source, where its memory is asked first
    Resource* pResource;        // +0x30: what was made of the file
    Handle packHandle;          // +0x38: the pack's unit, taken (a shared load)
    PackResource* pPackResource;   // +0x60
    UnitTable* pTable;          // +0x68
    UnitHeap* pOwnHeap;         // +0x70: UnitKind::OwnHeapA / B's (the request's heap when allocated)
    const Factory* pFactory;    // +0x78
    sead::FileDevice* pDevice;  // +0x80: the request's: the device its file is read from (null: its pack's or the
                                //        manager's)
    u64 fileSize;               // +0x88: the request's (0: looked up when it is read)
    s32 holders;                // +0x90: the handles given it by a shared load argument
    s32 users;                  // +0x94: the handles that hold it, less one
    s32 sizeExtra;              // +0x98: the request's: what a looked-up size adds (its magnitude at least 32)
    u8 reserved9c[0xb0 - 0x9c];
    sead::ListNode unheldNode;  // +0xb0: unlinked: its owner's unheld list may take it (PrepareUnitLoad)
    sead::ListNode cacheNode;   // +0xc0: in the manager's cache (+0x4b8)
    engine::Job loadJob;        // +0xd0: reads the file
    engine::Job secondJob;      // +0x158
    engine::Job releaseJob;     // +0x1e0
    u8 reserved268[0x270 - 0x268];
    UnitTreeNode treeNode;      // +0x270
    s32 finishers;              // +0x2a8: the handles that finished it (the first makes the resource)
    s32 secondJobUsers;         // +0x2ac: less the allocation's isUnheld; the first queues the second job
    u8 unk2b0[0x2d0 - 0x2b0];
    nn::os::LightEventType madeEvent;   // +0x2d0: the first finisher is done
    u8 reserved2dc[0x2e0 - 0x2dc];
    char* pPath;                // +0x2e0
    s32 pathCapacity;           // +0x2e8
    u8 reserved2ec[0x390 - 0x2ec];
    sead::Heap* pAllocator;     // +0x390: the resource's
};
static_assert(NN_OFFSETOF(ResourceUnit, loadFlags) == 0x04);
static_assert(NN_OFFSETOF(ResourceUnit, unitFlags) == 0x0c);
static_assert(NN_OFFSETOF(ResourceUnit, status) == 0x10);
static_assert(NN_OFFSETOF(ResourceUnit, kind) == 0x07);
static_assert(NN_OFFSETOF(ResourceUnit, pSource) == 0x18);
static_assert(NN_OFFSETOF(ResourceUnit, pOwner) == 0x20);
static_assert(NN_OFFSETOF(ResourceUnit, pOwnHeap) == 0x70);
static_assert(NN_OFFSETOF(ResourceUnit, finishers) == 0x2a8);
static_assert(NN_OFFSETOF(ResourceUnit, madeEvent) == 0x2d0);
static_assert(NN_OFFSETOF(ResourceUnit, pAllocator) == 0x390);
static_assert(NN_OFFSETOF(ResourceUnit, pResource) == 0x30);
static_assert(NN_OFFSETOF(ResourceUnit, holders) == 0x90);
static_assert(NN_OFFSETOF(ResourceUnit, users) == 0x94);
static_assert(NN_OFFSETOF(ResourceUnit, loadJob) == 0xd0);
static_assert(NN_OFFSETOF(ResourceUnit, secondJob) == 0x158);
static_assert(NN_OFFSETOF(ResourceUnit, pPath) == 0x2e0);
static_assert(NN_OFFSETOF(ResourceUnit, alignment) == 0x14);
static_assert(NN_OFFSETOF(ResourceUnit, packHandle) == 0x38);
static_assert(NN_OFFSETOF(ResourceUnit, pPackResource) == 0x60);
static_assert(NN_OFFSETOF(ResourceUnit, pTable) == 0x68);
static_assert(NN_OFFSETOF(ResourceUnit, pFactory) == 0x78);
static_assert(NN_OFFSETOF(ResourceUnit, sizeExtra) == 0x98);
static_assert(NN_OFFSETOF(ResourceUnit, cacheNode) == 0xc0);
static_assert(NN_OFFSETOF(ResourceUnit, unheldNode) == 0xb0);
static_assert(NN_OFFSETOF(ResourceUnit, pDevice) == 0x80);
static_assert(NN_OFFSETOF(ResourceUnit, fileSize) == 0x88);
static_assert(NN_OFFSETOF(ResourceUnit, releaseJob) == 0x1e0);
static_assert(NN_OFFSETOF(ResourceUnit, treeNode) == 0x270);
static_assert(NN_OFFSETOF(ResourceUnit, secondJobUsers) == 0x2ac);
static_assert(NN_OFFSETOF(ResourceUnit, pathCapacity) == 0x2e8);
static_assert(sizeof(ResourceUnit) == 0x398);

/// LoadArgKind::Owned's
struct OwnedLoadArg : LoadArg {
    const char* pOwnerName = nullptr;   // +0x10
    const char* pLabel = nullptr;       // +0x18
    UnitHeap* pHeap = nullptr;          // +0x20: what the handle's update makes the resource with
};
static_assert(NN_OFFSETOF(OwnedLoadArg, pLabel) == 0x18);
static_assert(NN_OFFSETOF(OwnedLoadArg, pHeap) == 0x20);

/// A file load's settings (FileLoadArg's; a request copies them whole)
struct FileLoadSettings {
    u8 unk18 = 0;                   // +0x18: agl's texture requests set it for their second request (no reader known)
    u8 unk19[2] = {1, 1};
    u8 skipsPackCheck = 1;          // +0x1b: clear: a file not in the pack fails before a unit is allocated (NotFound)
    u8 unk1c = 0;                   // +0x1c: UnitFlag::Unk6
    u8 isPackRelative = 1;          // +0x1d: its path in the pack is under the pack's name, its extension's entry the pack's
    u8 isKept = 1;                  // +0x1e: with holds clear: kept with no holder (UnitFlag::KeptUnheld)
    u8 usesSecondQueue = 1;         // +0x1f: a resource set up by the second job (UnitLoadFlag::SecondState); cleared on a
                                    //        loader thread
    u8 countsLater = 1;             // +0x20: UnitFlag::CountLater
    u8 holds = 1;                   // +0x21: UnitFlag::Holds; kept only on a thread of the manager's list
    u8 prefersAlt = 0;              // +0x22: UnitFlag::PrefersAlt
    u8 reserved23 = 0;
    s32 sizeExtra = 0;              // +0x24: what a looked-up size adds (0: the factory's)
    u64 fileSize = 0;               // +0x28: the file's size (0: looked up when it is read)
    const Factory* pFactory = nullptr;   // +0x30: what makes the resource (null: the manager's table's, by the path)
    sead::FileDevice* pDevice = nullptr;   // +0x38: the device the file is read from; set: no pack is looked for
    ResourceSource* pSource = nullptr;     // +0x40: where the unit's memory is asked first
    const Handle* pPack = nullptr;  // +0x48: the pack's handle the file may be in
    void* pPackSkip = nullptr;      // +0x50: its +0x10 set: asked whether the file is left out of the pack
    UnitHeap* pHeap = nullptr;      // +0x58: what the handle's update makes the resource with
};
static_assert(sizeof(FileLoadSettings) == 0x48);

/// LoadArgKind::File's, and the manager's request (0x68 bytes; the engine's constructor's values)
struct FileLoadArg : LoadArg {
    FileLoadArg();

    const char* pOwnerName;      // +0x10: the engine's empty string
    FileLoadSettings settings;   // +0x18
    const char* pLabel;          // +0x60: the engine's empty string: the request takes the path
};
static_assert(NN_OFFSETOF(FileLoadArg, pOwnerName) == 0x10);
static_assert(NN_OFFSETOF(FileLoadArg, settings) == 0x18);
static_assert(NN_OFFSETOF(FileLoadArg, settings) + NN_OFFSETOF(FileLoadSettings, pPack) == 0x48);
static_assert(NN_OFFSETOF(FileLoadArg, settings) + NN_OFFSETOF(FileLoadSettings, pHeap) == 0x58);
static_assert(NN_OFFSETOF(FileLoadArg, pLabel) == 0x60);
static_assert(sizeof(FileLoadArg) == 0x68);

/// The manager's load job's description: the request run for the handle
struct LoadJobArg : engine::JobArg {
    Handle* pHandle = nullptr;           // +0x48
    const char* pLabel = nullptr;        // +0x50
    FileLoadArg* pRequest = nullptr;     // +0x58
    bool isOwned = false;                // +0x60: the argument was an OwnedLoadArg
};
static_assert(NN_OFFSETOF(LoadJobArg, pHandle) == 0x48);
static_assert(NN_OFFSETOF(LoadJobArg, isOwned) == 0x60);
static_assert(sizeof(LoadJobArg) == 0x68);

/// A pool's job that holds a handle (the engine's base of the manager's pool jobs)
struct GUEST_CLASS(vt_res_handle_job) HandleJob : engine::PoolJob {
    /// Whether a pool's job is of this class (a class test, as the engine's code makes it on any pool job)
    GUEST_VIRTUAL_IS(0x50, job_release_handle) bool ReleasesHandle() const;

    u8 reserved98[0xa0 - 0x98];
    Handle handle;   // +0xa0

    /// Its own part of the run (PoolJob::OnRun's default): the handle's unit let go, as Handle::Unload does, on the
    /// manager's main thread: one holder less (ChangeUnitHolders), the unit's release queued when none is left;
    /// elsewhere by an "Unload(ForSync)" job for the main thread (job_release_handle)
    GUEST_REPLACE(job_release_handle) void ReleaseHandle();
};
static_assert(NN_OFFSETOF(HandleJob, handle) == 0xa0);

/// A table's object of one thread, in the table's tree by the thread
struct ThreadContextNode : sead::TreeNode {
    uintptr_t thread;   // +0x18: the key (the gsys thread object)
    void* pContext;     // +0x20
};
static_assert(NN_OFFSETOF(ThreadContextNode, pContext) == 0x20);

/// A table of objects, one per thread, made on a thread's first ask (GetThreadContext): the calling
/// thread's object cached in a TLS slot, else found in the tree by the thread under the mutex
struct ThreadContextTable {
    nn::os::TlsSlot slot;                        // +0x00: the calling thread's object, once found
    const gsys::ThreadRegistry* pRegistry;       // +0x08: whose slot holds the calling thread
    nn::os::MutexType mutex;                     // +0x10
    ThreadContextNode* pRoot;                    // +0x30

    /// The calling thread's object when it has one (not made; cached in the slot when found), else null (from
    /// f_801b2640)
    void* Find();
    /// The thread's node in the tree, or null (under the mutex)
    const ThreadContextNode* FindNode(uintptr_t thread) const;
};
static_assert(NN_OFFSETOF(ThreadContextTable, pRegistry) == 0x08);
static_assert(NN_OFFSETOF(ThreadContextTable, mutex) == 0x10);
static_assert(NN_OFFSETOF(ThreadContextTable, pRoot) == 0x30);

/// The manager's per-thread context that raises a load's priority while depth > 0
struct PriorityContext {
    u8 reserved00[0x28];
    s32 depth;   // +0x28
};

/// The manager's per-thread context that makes a load wait for the manager's holds when state is 1
struct HoldContext {
    u8 reserved00[0x2c];
    s32 state;   // +0x2c
};

/// The load job's data (job +0x98): what f_801bb8e0 finds or allocates the unit for
struct UnitRequest {
    u8 reserved00[0x30];
    Handle* pHandle;       // +0x30: null: the unit holds itself
    u8 reserved38[0xe8 - 0x38];
    FileLoadArg request;   // +0xe8: its label (+0x148) the path
    u8 priority;           // +0x150: 0..4
    u8 isOwned;            // +0x151: an OwnedLoadArg's: only a unit already there
};
static_assert(NN_OFFSETOF(UnitRequest, pHandle) == 0x30);
static_assert(NN_OFFSETOF(UnitRequest, request) == 0xe8);
static_assert(NN_OFFSETOF(UnitRequest, priority) == 0x150);
static_assert(NN_OFFSETOF(UnitRequest, isOwned) == 0x151);

/// What a unit is allocated with (ResourceMgr::AllocateUnit)
struct UnitDesc {
    u8 needsSetUp;         // +0x00: UnitFlag::NeedsSetUp
    u8 settlesSecond;      // +0x01: UnitLoadFlag::SecondState
    u8 secondPairsThread;  // +0x02: UnitFlag::SecondPairsThread (the factory's)
    u8 isUnlisted;         // +0x03: UnitLoadFlag::Unlisted
    u8 reserved04[2];
    u8 isKept;             // +0x06: with holds clear: UnitHoldFlag::Kept, UnitCacheFlag::KeepsResource, UnitFlag::KeptUnheld
    u8 holds;              // +0x07: UnitFlag::Holds
    u8 isUnheld;           // +0x08
    u8 prefersAlt;         // +0x09: UnitFlag::PrefersAlt
    u8 priority;           // +0x0a
    u8 heapKind;           // +0x0b: 1, 2: UnitLoadFlag::HeapKindA, B
    s32 compression;       // +0x0c: the extension's entry's (0..3: UnitLoadFlag::CompressionMask)
    s32 alignment;         // +0x10: 0: the request heap's
    u8 reserved14[4];
    Handle* pHandle;       // +0x18
    UnitTable* pTable;     // +0x20
    void* unk28;
    sead::Heap* pAllocator;   // +0x30
    const FileLoadArg* pRequest;   // +0x38
    ResourceSource* pSource;   // +0x40: the request's
    u64 fileSize;          // +0x48: the request's
    const char* pPath;     // +0x50
    u8 reserved58;
    u8 reserved59[7];
    const char* pName;     // +0x60
};
static_assert(NN_OFFSETOF(UnitDesc, compression) == 0x0c);
static_assert(NN_OFFSETOF(UnitDesc, pHandle) == 0x18);
static_assert(NN_OFFSETOF(UnitDesc, pRequest) == 0x38);
static_assert(NN_OFFSETOF(UnitDesc, pPath) == 0x50);
static_assert(sizeof(UnitDesc) == 0x68);

struct UnitAllocArg {
    const UnitDesc* pDesc;
    ResourceSource* pSource;   // the request's
};

/// A lock-free list of free indices of an array: each entry's low word the next free one, the head a tag (counting
/// pushes, against ABA) above the first index (0xffffffff: none)
struct IndexList {
    static constexpr u32 None = 0xffffffff;

    u64* pEntries;
    u64 head;   // +0x08

    /// The first entry taken off (cleared), or null when there is none
    u64* Pop();
    /// The entry put back at the front
    void Push(u64* pEntry);
};
static_assert(sizeof(IndexList) == 0x10);

/// A ring of unit numbers (index + 1; 0 is none) many threads push to and pop from
struct UnitRing {
    static constexpr u64 BusyBit = u64{1} << 63;   // in a sequence: the cell is being popped

    struct Cell {
        u64 value;
        u64 sequence;   // the position that may be pushed (popped: one more) here
    };

    s32 capacity;   // +0x00: a power of two
    Cell* pCells;   // +0x08
    u64 head;       // +0x10
    u64 tail;       // +0x18

    /// False when it is full; waits for a cell that is still being pushed or popped
    bool Push(u64 value) { return Push(value, true); }
    /// The number pushed at the tail (false for 0); a full ring fails when failsWhenFull, else waits for a pop
    /// (f_801bd840)
    GUEST_REPLACE(resource_unit_ring_push) bool Push(u64 value, bool failsWhenFull);
    /// The first number (0 when it is empty and stopsWhenEmpty, else it waits for one); *pRemaining the numbers left
    /// behind it (f_801ae2a0)
    GUEST_REPLACE(resource_unit_ring_pop) u64 Pop(s32* pRemaining, bool stopsWhenEmpty);
    /// The first of its numbers (head to tail) that is the value cleared to 0 (a unit's count dropped)
    void Clear(u64 value);

private:
    Cell& GetCell(u64 position) const;
};
static_assert(NN_OFFSETOF(UnitRing, pCells) == 0x08);
static_assert(sizeof(UnitRing) == 0x20);

/// The manager's units: those never used on the free list, the let go ones on the ring
struct UnitPool {
    IndexList freeList;      // +0x00
    s32 capacity;            // +0x10
    UnitRing recycled;       // +0x18: its released units (index + 1), once their release job ran
    u8 reserved38[8];
    s32 count;               // +0x40
    ResourceUnit* pUnits;    // +0x48

    /// A free unit, else a released one (its release job waited for, it goes on the free list), else null (f_801aef70)
    GUEST_REPLACE(resource_unit_pool_take) ResourceUnit* Take();
};
static_assert(NN_OFFSETOF(UnitPool, capacity) == 0x10);
static_assert(NN_OFFSETOF(UnitPool, recycled) == 0x18);
static_assert(NN_OFFSETOF(UnitPool, count) == 0x40);
static_assert(NN_OFFSETOF(UnitPool, pUnits) == 0x48);

/// The manager's pool of request heaps (+0x20): fixed-size objects
struct HeapPool {
    IndexList freeList;     // +0x00
    u8 reserved10[8];
    s32 count;              // +0x18
    s32 stride;             // +0x1c
    u8* pObjects;           // +0x20

    /// The object destroyed in place (UnitHeap::Finalize) and its entry freed; one outside the pool is left (false)
    bool Free(UnitHeap* pObject);
};
static_assert(NN_OFFSETOF(HeapPool, count) == 0x18);
static_assert(NN_OFFSETOF(HeapPool, pObjects) == 0x20);

/// A registered factory, whatever its class: its extension at +0x40. Its virtual functions are the game's (the
/// factories' root: vt_res_factory)
struct GUEST_CLASS(vt_res_factory) Factory {
    Factory() = delete;

    /// The factory as the class of the type object (a guarded static of the game's: the cast compares its address), that
    /// class or one derived from it, else null (+0x10; Factory::CastTo)
    GUEST_VIRTUAL(0x10) const void* Cast(const void* pType) const;

    u8 reserved00[0x40];
    sead::BufferedSafeString name;  // +0x40: the extension it makes resources of (no dot)
};
static_assert(NN_OFFSETOF(Factory, name) == 0x40);
static_assert(sizeof(Factory) == 0x50);

/// What a factory gives a load (the resource factory class; FactoryEntry the table's)
struct ResourceFactory : Factory {
    ResourceFactory() = delete;

    u8 reserved50[0x7c - 0x50];
    s32 sizeExtra;      // +0x7c: the request's when it has none
    s32 alignment;      // +0x80
    u8 heapKind;        // +0x84: UnitDesc::heapKind
    u8 secondPairsThread;   // +0x85: its units' second job pairs its thread (UnitFlag::SecondPairsThread)
    u8 noSetUp;         // +0x86
};
static_assert(NN_OFFSETOF(ResourceFactory, name) == 0x40);
static_assert(NN_OFFSETOF(ResourceFactory, alignment) == 0x80);
static_assert(NN_OFFSETOF(ResourceFactory, noSetUp) == 0x86);

/// The factory table's entry of a path (its extension's): a factory's settings. In the table's pool a free one's first
/// word links the next free one
struct FactoryEntry {
    const Factory* pFactory;
    s32 sizeExtra;      // +0x08: ResourceFactory's
    s32 alignment;      // +0x0c
    u8 heapKind;        // +0x10: ResourceFactory's
    u8 secondPairsThread;   // +0x11: ResourceFactory's
    u8 noSetUp;         // +0x12
    u8 reserved13[5];
};
static_assert(NN_OFFSETOF(FactoryEntry, noSetUp) == 0x12);
static_assert(sizeof(FactoryEntry) == 0x18);

/// The table's index of an extension's hash (sorted by hash)
struct FactoryHashEntry {
    u32 hash;         // +0x00: murmur3 of the factory's extension
    u8 index;         // +0x04: its entry's (0xff: none)
    u8 isCollided;    // +0x05: 1: other factories have the hash (they are in the names' index)
    u8 reserved06[2];
};
static_assert(sizeof(FactoryHashEntry) == 8);

/// The table's index of the extensions whose hash an earlier one has (sorted by name)
struct FactoryNameEntry {
    sead::FixedSafeString<32> name;  // +0x00
    u8 index;                        // +0x30: its entry's (0xff: none)
    u8 reserved31[7];
};
static_assert(NN_OFFSETOF(FactoryNameEntry, index) == 0x30);
static_assert(sizeof(FactoryNameEntry) == 0x38);

/// A registered factory in its registry's list
using FactoryRegistryNode = sead::TListNode<const Factory*>;
static_assert(NN_OFFSETOF(FactoryRegistryNode, data) == 0x10);

/// Where the factories are registered: a list of them (node +0x10 the factory), its lock and its version
struct FactoryRegistry {
    sead::TList<const Factory*> list;    // +0x00
    nn::os::ReaderWriterLockType lock;   // +0x18
    s32 version;                         // +0x48: moves when the list changes
};
static_assert(NN_OFFSETOF(FactoryRegistry, lock) == 0x18);
static_assert(NN_OFFSETOF(FactoryRegistry, version) == 0x48);

/// The manager's factories by extension (+0x000), rebuilt when its registry's version moved
struct FactoryTable {
    s32 version;                              // +0x00: the registry's when it was built
    u8 reserved04[4];
    s32 entryCount;                           // +0x08
    s32 entryCapacity;                        // +0x0c
    FactoryEntry** ppEntries;                 // +0x10: the entries in the registry's order
    FactoryEntry* pFreeEntries;               // +0x18: the pool's free ones
    u8 reserved20[8];
    u32 lastHash;                             // +0x28: the last lookup's (-1: none)
    FactoryEntry* pLastEntry;                 // +0x30: its entry
    u8 hashCount;                             // +0x38
    sead::Buffer<FactoryHashEntry> hashes;    // +0x40
    u8 nameCount;                             // +0x50
    sead::Buffer<FactoryNameEntry> names;     // +0x58
    FactoryRegistry* pRegistry;               // +0x68
    const Factory* pReplacedFactory;          // +0x70: its entry gets pReplacement instead
    const Factory* pReplacement;              // +0x78
};
static_assert(NN_OFFSETOF(FactoryTable, ppEntries) == 0x10);
static_assert(NN_OFFSETOF(FactoryTable, lastHash) == 0x28);
static_assert(NN_OFFSETOF(FactoryTable, hashCount) == 0x38);
static_assert(NN_OFFSETOF(FactoryTable, hashes) == 0x40);
static_assert(NN_OFFSETOF(FactoryTable, nameCount) == 0x50);
static_assert(NN_OFFSETOF(FactoryTable, names) == 0x58);
static_assert(NN_OFFSETOF(FactoryTable, pRegistry) == 0x68);
static_assert(NN_OFFSETOF(FactoryTable, pReplacement) == 0x78);

/// The table rebuilt from its registry: its entries (the registry's factories, from the pool), the hashes' index and
/// the colliding names' index, both sorted (f_836e2190)
GUEST_REPLACE(res_factories_rebuild) void RebuildFactories(FactoryTable* pTable);
/// The path's factory entry: its first extension (after a dot, without a space or slash) the table has, from the left;
/// else the table's for no extension (f_8070ac00)
GUEST_REPLACE(res_factory_find) const FactoryEntry* FindFactory(FactoryTable* pTable, const sead::SafeString* pPath);
/// The extension's entry: by its hash (the last one's cached), by name when the hash collided; null when none
/// (f_8070ad40)
const FactoryEntry* FindFactoryByExtension(FactoryTable* pTable, const sead::SafeString& extension);
/// The names' index heap-sorted up to the last (f_836e2720)
void SortFactoryNames(sead::Buffer<FactoryNameEntry>& names, s32 last);

/// An extension's entry in its group (FindExtension)
struct ExtensionEntry {
    sead::FixedSafeString<16> name;   // +0x00: the extension (no dot)
    s32 compression;                  // +0x20: its files' (1: .szs, 2: .zs; UnitDesc::compression)
};
static_assert(NN_OFFSETOF(ExtensionEntry, compression) == 0x20);
static_assert(sizeof(ExtensionEntry) == 0x28);

/// A pack's extensions (by the pack's name), ordered by name
struct ExtensionGroup {
    sead::FixedSafeString<16> name;           // +0x00
    sead::Buffer<ExtensionEntry> entries;     // +0x20: ordered by name
};
static_assert(NN_OFFSETOF(ExtensionGroup, entries) == 0x20);
static_assert(sizeof(ExtensionGroup) == 0x30);

/// The manager's extensions (+0x48): the packs' groups, ordered by name, and the group of the files in none
struct ExtensionTable {
    sead::Buffer<const char*> tableNames;  // +0x00: the extensions with a unit table of their own, ordered (table i + 1)
    sead::Buffer<ExtensionGroup> groups;   // +0x10
    u8 reserved20[0x10];
    ExtensionGroup* pDefault;              // +0x30
};
static_assert(NN_OFFSETOF(ExtensionTable, tableNames) == 0x00);
static_assert(NN_OFFSETOF(ExtensionTable, groups) == 0x10);
static_assert(NN_OFFSETOF(ExtensionTable, pDefault) == 0x30);

/// The engine's fixed string of the pack's path (f_836dcb50)
struct PathBuffer {
    char* pString;
    s32 length;         // +0x08
    s32 capacity;       // +0x0c
    char buffer[0xa1];  // +0x10
};

/// Whether a file is left out of the pack (f_836decd0)
struct PackSkip {
    u8 isSkipped;
    s32 reserved04;
};

/// The threads of the manager's list (+0x160)
struct ThreadList {
    s32 count;
    const void* const* ppThreads;   // +0x08
};

/// The "ClearCaches" job's tag: how many units each source lets go, and the source's name (empty: any)
struct ClearCachesTag {
    const void* pVirtuals;
    s32 count;           // +0x08
    const char* pName;   // +0x10
};
static_assert(NN_OFFSETOF(ClearCachesTag, count) == 0x08);
static_assert(NN_OFFSETOF(ClearCachesTag, pName) == 0x10);

/// The engine's string of a known length over a buffer (a path being built: the size tables' key, a unit's read)
struct PathString {
    char* pString;
    s32 length;     // +0x08
    s32 capacity;   // +0x0c

    /// The string copied, cut to the buffer; its length (0..capacity - 1)
    void Assign(const char* pOther);
    /// The string's first characters (at most capacity - 1) copied: the length GetBoundedLength gives; nothing for none
    void AssignBounded(const char* pOther);
    /// The string appended, cut to the buffer
    void Append(const char* pOther);
    /// Its last characters (count, at most the length) cut off
    void Cut(s32 count);
};
static_assert(sizeof(PathString) == 0x10);

/// PathString with its buffer in the object (at +0x10), empty
template <s32 N>
struct FixedPathString : PathString {
    FixedPathString() : PathString{buffer, 0, N} { buffer[0] = '\0'; }
    FixedPathString(const FixedPathString&) = delete;
    FixedPathString& operator=(const FixedPathString&) = delete;

    char buffer[N];   // +0x10
};

/// A call a unit's path is tried with (ResourceUnit::TryPaths): the engine's lambda delegates over the unit, their
/// answer and what they read through (their tables: s_UnitFileSizeCallVirtuals, s_UnitLoadCallVirtuals,
/// s_UnitFindCallVirtuals). Their functions read the device or the pack and are the game's
struct GUEST_CLASS(vt_res_unit_size_call, vt_res_unit_load_call, vt_res_unit_find_call) UnitPathCall {
    const void* pVirtuals;
    ResourceUnit* pUnit;     // +0x08
    void* pResult;           // +0x10: the size (u64), or whether it was found or read (bool)
    sead::FileDevice** ppDevice = nullptr;   // +0x18: a load's: the device read from (the pack device is one)

    /// Its function with the path: true when it is done
    GUEST_VIRTUAL(0x0) bool Invoke(bool inPack, const char* pPath, s32 compression);
};
static_assert(NN_OFFSETOF(UnitPathCall, ppDevice) == 0x18);

/// The manager's pack device (+0x598): a unit's pack resource read as a device
struct PackDevice {
    u8 reserved00[0x60];
    PackResource* pPackResource;   // +0x60: the reading unit's pack's
};
static_assert(sizeof(PackDevice) == 0x68);

/// A table of files' sizes: by the path's CRC-32 (sorted), then by the path (sorted)
struct FileSizeTable {
    struct HashEntry {
        u32 hash;
        s32 size;   // +0x04
    };
    struct NameEntry {
        char name[0xa0];
        s32 size;   // +0xa0
    };

    /// The size of the path's file: the hashes' entry when it is positive, else the names' entry (a negative one 0);
    /// 0 when neither has it (f_836e3d30)
    GUEST_REPLACE(resource_file_size_table_find) s32 Find(const char* const* ppPath) const;

    u8 reserved00[8];
    s32 hashCount;               // +0x08
    const HashEntry* pHashes;    // +0x10
    s32 nameCount;               // +0x18
    const NameEntry* pNames;     // +0x20
};
static_assert(NN_OFFSETOF(FileSizeTable, pHashes) == 0x10);
static_assert(NN_OFFSETOF(FileSizeTable, pNames) == 0x20);
static_assert(sizeof(FileSizeTable::NameEntry) == 0xa4);

/// The manager's size tables' entry (+0x760)
struct FileSizeTableEntry {
    u8 reserved00[0x10];
    const FileSizeTable* pTable;   // +0x10
};

/// The manager's devices' path prefixes' entry (+0x7a8)
struct DevicePrefixEntry {
    u8 reserved00[0x10];
    const sead::FileDevice* pDevice;   // +0x10
    const char* pPrefix;   // +0x18
};

/// A file's size lookup (ResourceMgr::FindFileSize)
struct FileSizeQuery {
    const char* pPath;
    const sead::FileDevice* pDevice;   // +0x08: its prefix comes first (null: none)
};

/// Its answer
struct FileSizeHit {
    const FileSizeTable* pTable;
    s32 size;   // +0x08
};

/// What a unit's allocator is made for (ResourceMgr::AllocateUnitMemory)
struct UnitMemoryDesc {
    u8 countsMemory = 0;               // +0x00: 1: the source's counts grow by the allocator's size
    u8 reserved01 = 0;
    u8 prefersAlt = 0;                 // +0x02: SourceQuery::prefersAlt
    u8 heapKind = 0;                   // +0x03: ResourceUnit::GetHeapKind
    u32 size = 0;                      // +0x04
    ResourceUnit* pUnit = nullptr;     // +0x08
    const char* pName = nullptr;       // +0x10: the unit's path (the allocator's name)
    ResourceSource* pSource = nullptr; // +0x18: this source, not the listener's
    ResourceSource** ppSource = nullptr;   // +0x20: given the source
    ResourceSource** ppOwner = nullptr;    // +0x28: with it, given the source too
};
static_assert(NN_OFFSETOF(UnitMemoryDesc, size) == 0x04);
static_assert(NN_OFFSETOF(UnitMemoryDesc, ppOwner) == 0x28);

/// What the listener picks a unit's source by (ResourceListener::FindSource)
struct SourceQuery {
    const char* pName;    // the unit's path (empty without a unit)
    u64 size;             // +0x08
    u8 prefersAlt;        // +0x10
};
static_assert(NN_OFFSETOF(SourceQuery, prefersAlt) == 0x10);

class ResourceListener;

/// One of the manager's job objects (a job group or a listener of its own, its table the game's): the table, then what
/// it calls on
template <typename Base>
struct MgrJobObject : Base {
    u8 reserved08[8];
};

/// The resource system's manager (one, s_pResourceMgr)
class ResourceMgr {
public:
    /// The load of a file for the handle: a shared argument's handle updated, else the request filled from the
    /// argument, its job run on the queue and waited for, the handle updated and the listener told; the status
    /// (f_80383e80)
    GUEST_REPLACE(resource_mgr_request) HandleStatus RequestLoad(Handle& handle, const sead::SafeString& path, const LoadArg* pArg);
    /// RequestLoad's request and job, not waited for (f_8002f220)
    GUEST_CALL(res_mgr_request_async) HandleStatus RequestLoadAsync(Handle& handle, const sead::SafeString& path, const LoadArg* pArg);
    /// The request from the argument; a file's request gets a ready pack (the thread's or the manager's, which then
    /// counts a user in *ppPackOwner) (f_836dc5b0)
    GUEST_REPLACE(resource_mgr_fill_request) void FillRequest(FileLoadArg& request, ResourceMgr** ppPackOwner, const sead::SafeString& path, const LoadArg* pArg,
                     bool checksLoaderThread);
    /// The unit's number pushed on the count ring, for the manager to count its memory (f_803875b0)
    GUEST_REPLACE(resource_mgr_queue_count) void QueueCount(ResourceUnit& unit);
    /// The handle's unit taken from it; when it was its last holder the unit is free again (f_80387170)
    GUEST_REPLACE(resource_mgr_release_unit) void ReleaseUnit(Handle& handle);
    /// The unit's number in the array, -1 for one outside it
    s32 GetUnitIndex(const ResourceUnit* pUnit) const;
    /// A cached unit no one holds let go: marked dropped, taken back, off its tree and its resource unloaded; an
    /// unloaded one's pack let go and its number back on the pool's ring of released units; *ppUnit cleared (f_836dca10)
    GUEST_REPLACE(resource_mgr_discard_unit) void DiscardUnit(ResourceUnit** ppUnit);
    /// The unit put back at the end of the cache (f_801bd480)
    GUEST_REPLACE(resource_mgr_cache_unit) void CacheUnit(ResourceUnit& unit);

    /// A unit for the request (the pool's, else after the main thread ran its queue's urgent jobs, else after the
    /// caches were cleared), filled from the description (f_801ae480)
    GUEST_REPLACE(resource_mgr_allocate_unit) ResourceUnit* AllocateUnit(const UnitAllocArg& arg);
    /// The unit let go by a holder: the last one puts it back on the free ring (f_801adf90)
    GUEST_REPLACE(resource_mgr_release_unit_of) void ReleaseUnit(ResourceUnit& unit);
    /// The count ring's units counted (ResourceUnit::CountQueued) until it is empty, then the message's tag given to
    /// ResourceUnit::Teardown; its answer (DrainResourceCountRing: a JobFunctionGroup's function)
    bool DrainCountRing(engine::JobRunMessage::Info& info);
    /// The count ring's units counted (ResourceUnit::CountQueued) until it is empty; true (f_801adae0: a member function
    /// of the manager's group at +0x478; DrainCountRing and ClearCaches begin with it)
    GUEST_REPLACE(resource_mgr_count_queued) bool CountQueuedUnits();

    /// The load job's work (the member function of the manager's group at +0x360; its message's tag the job's
    /// UnitRequest): the free ring drained and the unloads queued first; the request's unit found in, or allocated
    /// for, the unit table of its path's extension, the answer given to the request's handle; with an answer of 5 or
    /// more the request's heap (one of the heap pool's) freed; true (f_836db800)
    GUEST_REPLACE(resource_mgr_run_load_job) bool RunLoadJob(engine::JobRunMessage::Info& info);
    /// The "ClearCaches" job's work (the member function of the group at +0x320; its tag a ClearCachesTag): the count
    /// ring drained, then the sources of the tag's name have their caches cleared, the quiet ones first, until one lets
    /// a unit go; true (f_836db580)
    GUEST_REPLACE(resource_mgr_clear_caches) bool ClearCaches(engine::JobRunMessage::Info& info);
    /// The units on the free ring (let go by their last user): their users handed to their holders
    /// (ChangeUnitHolders), and a unit no one holds queued for release (f_801b4630)
    GUEST_REPLACE(resource_mgr_drain_free_units) void DrainFreeUnits();
    /// The units on the unload ring given their release job ("Unload"), unless they were taken back meanwhile (that
    /// unit's mark cleared); a unit whose second job is running on another thread goes back on the ring (f_801c0500)
    GUEST_REPLACE(resource_mgr_submit_unloads) void SubmitUnloads();
    /// The unit table of the path's first extension (after a dot, without a space or slash) or a later one that has
    /// one: its index in the extension table's tableNames + 1; 0 when none (f_836dc260)
    GUEST_REPLACE(resource_mgr_find_unit_table) s32 FindUnitTableIndex(const char* const* ppPath) const;

    /// The units' load jobs' group function: the count ring drained (CountQueuedUnits), then the message's unit (its
    /// tag) readied for its read (status 7): its file's size (the request's, else the size tables' plus its sizeExtra, else
    /// ReadFileSize), its allocator from a source (AllocateUnitMemory) and, with an alignment, its own heap made in it;
    /// put in its owner's unheld list when kept unheld; a probed unit whose file is found read at once. False (status
    /// 9, the reason in unitFlags) when that failed (f_801b6840)
    bool PrepareUnitLoad(engine::JobRunMessage::Info& info);
    /// The file's size in the size tables: the path behind its device's prefix (with a device), looked up in each
    /// table until one has it; {null, 0} when none does (f_801b6340)
    GUEST_REPLACE(resource_mgr_find_file_size) void FindFileSize(FileSizeHit* pHit, const FileSizeQuery& query);
    /// A unit's allocator: the source of the description, else the listener's for its size and name, made there
    /// (ResourceSource::MakeAllocator); the source given to the unit's fields, its counts grown by the allocator when
    /// asked; null when no source or allocator (f_801b6d70)
    GUEST_REPLACE(resource_mgr_allocate_unit_memory) sead::Heap* AllocateUnitMemory(const UnitMemoryDesc& desc);

    FactoryTable* pFactories;                        // +0x000
    u8 reserved008[8];
    ThreadContextTable* const* ppPriorityContexts;   // +0x010: PriorityContext
    ThreadContextTable* const* ppHoldContexts;       // +0x018: HoldContext
    HeapPool* pHeapPool;                             // +0x020
    u8 reserved028[0x30 - 0x28];
    FailedKind failedKinds;   // +0x030
    u8 reserved034[0x40 - 0x34];
    ResourceListener* pListener;   // +0x040
    ExtensionTable* pExtensions;   // +0x048
    u8 reserved050[0x70 - 0x50];
    s32 threadCount;                         // +0x070
    engine::JobThread* const* ppThreads;     // +0x078: a paused one holds the requests back
    engine::JobThread* pMainThread;   // +0x080: its loads fill the manager's own job (+0x1a0)
    engine::JobThread* pLoadThread;   // +0x088: runs the units' load jobs
    u8 reserved090[0x98 - 0x90];
    const gsys::ThreadObject* pLoaderThreadsBegin;   // +0x098: the loader threads lie in [begin, end]
    const gsys::ThreadObject* pLoaderThreadsEnd;     // +0x0a0
    engine::JobQueue* pSecondQueue;    // +0x0a8: the units' second jobs (null: none settles with it)
    u8 reserved0b0[0x160 - 0xb0];
    const ThreadList* pListedThreads;  // +0x160
    nn::os::MutexType listedThreadsMutex;   // +0x168
    u8 checksListedThreads;        // +0x188: 1: a request keeps its +0x21 only on a listed thread
    u8 reserved189[7];
    engine::JobPool* pJobPool;     // +0x190: the load jobs
    u8 reserved198[8];
    engine::Job* pMainThreadJob;   // +0x1a0
    u8 reserved1a8[0x1c0 - 0x1a8];
    engine::Job* pClearCachesJob;  // +0x1c0
    u8 reserved1c8[0x1e0 - 0x1c8];
    s32 unitTableCount;            // +0x1e0
    UnitTable** ppUnitTables;      // +0x1e8: [0] for a path of no table's extension (ExtensionTable::tableNames)
    MgrJobObject<engine::JobGroup> unitLoadGroup; // +0x1f0: the units' load jobs' group and listeners
    MgrJobObject<engine::JobRunListener> unitLoadRunListener; // +0x200
    MgrJobObject<engine::JobDoneListener> unitLoadDoneListener; // +0x210
    u8 reserved220[0x240 - 0x220];
    MgrJobObject<engine::JobGroup> secondJobGroup; // +0x240
    u8 reserved250[0x260 - 0x250];
    MgrJobObject<engine::JobGroup> unloadGroup;  // +0x260: the "Unload(ForSync)" jobs' group and done listener
    MgrJobObject<engine::JobDoneListener> unloadDoneListener; // +0x270
    MgrJobObject<engine::JobGroup> unitUnloadGroup; // +0x280: the "Unload" jobs' (a unit's release job, SubmitUnloads) group
    MgrJobObject<engine::JobDoneListener> unloadUnitDoneListener; // +0x290
    u8 reserved2a0[0x2c0 - 0x2a0];
    MgrJobObject<engine::JobGroup> releaseGroup; // +0x2c0: the units' release jobs'
    MgrJobObject<engine::JobDoneListener> releaseDoneListener; // +0x2d0
    u8 reserved2e0[0x320 - 0x2e0];
    MgrJobObject<engine::JobGroup> clearCachesGroup; // +0x320
    u8 reserved330[0x360 - 0x330];
    engine::JobGroup loadJobGroup; // +0x360: the load jobs' group (its size not read)
    u8 reserved368[0x3f8 - 0x368];
    UnitPool units;           // +0x3f8
    UnitRing countUnits;      // +0x448: units whose memory is to be counted
    u8 reserved468[0x498 - 0x468];
    nn::os::MutexType cacheMutex;   // +0x498
    sead::OffsetList<ResourceUnit> cache;   // +0x4b8: units no handle holds (their cacheNode)
    UnitRing freeUnits;       // +0x4d0
    u8 reserved4f0[8];
    UnitRing unloadUnits;     // +0x4f8: units whose release job is to be queued (SubmitUnloads)
    u8 reserved518[0x520 - 0x518];
    nn::os::MutexType takenMutex;   // +0x520
    u32 takenCount;           // +0x540: the bits of takenBits
    u8 reserved544[4];
    u32* pTakenBits;          // +0x548: the units taken back (TakeBack), a bit each
    u8 reserved550[0x558 - 0x550];
    ThreadContextTable* const* ppPackContexts;   // +0x558: a thread's pack (Handle)
    Handle packHandle;             // +0x560: the manager's pack
    s32 packUsers;                 // +0x588: the requests that use it; 0: none may
    u8 reserved58c[4];
    sead::FileDevice* pDevice;     // +0x590: the device a unit with none of its own and no pack is read from
    PackDevice packDevice;         // +0x598: a unit's pack read as a device (its resource set for each read)
    u8 reserved600[0x6f0 - 0x600];
    sead::OffsetList<ResourceSource> sources;   // +0x6f0: the units' sources (ClearCaches)
    nn::os::MutexType sourcesMutex;             // +0x708
    u8 reserved728[8];
    nn::os::ReaderWriterLockType sizeTablesLock;   // +0x730
    sead::OffsetList<FileSizeTableEntry> sizeTables;   // +0x760
    nn::os::ReaderWriterLockType prefixesLock;     // +0x778
    sead::OffsetList<DevicePrefixEntry> prefixes;  // +0x7a8: a device's path prefix
};
static_assert(NN_OFFSETOF(ResourceMgr, ppPriorityContexts) == 0x10);
static_assert(NN_OFFSETOF(ResourceMgr, failedKinds) == 0x30);
static_assert(NN_OFFSETOF(ResourceMgr, pListener) == 0x40);
static_assert(NN_OFFSETOF(ResourceMgr, pHeapPool) == 0x20);
static_assert(NN_OFFSETOF(ResourceMgr, pExtensions) == 0x48);
static_assert(NN_OFFSETOF(ResourceMgr, threadCount) == 0x70);
static_assert(NN_OFFSETOF(ResourceMgr, pLoadThread) == 0x88);
static_assert(NN_OFFSETOF(ResourceMgr, pSecondQueue) == 0xa8);
static_assert(NN_OFFSETOF(ResourceMgr, pClearCachesJob) == 0x1c0);
static_assert(NN_OFFSETOF(ResourceMgr, unitLoadGroup) == 0x1f0);
static_assert(NN_OFFSETOF(ResourceMgr, secondJobGroup) == 0x240);
static_assert(NN_OFFSETOF(ResourceMgr, unloadGroup) == 0x260);
static_assert(NN_OFFSETOF(ResourceMgr, unloadDoneListener) == 0x270);
static_assert(NN_OFFSETOF(ResourceMgr, releaseGroup) == 0x2c0);
static_assert(NN_OFFSETOF(ResourceMgr, clearCachesGroup) == 0x320);
static_assert(NN_OFFSETOF(ResourceMgr, units) == 0x3f8);
static_assert(NN_OFFSETOF(ResourceMgr, cacheMutex) == 0x498);
static_assert(NN_OFFSETOF(ResourceMgr, cache) == 0x4b8);
static_assert(NN_OFFSETOF(ResourceMgr, takenMutex) == 0x520);
static_assert(NN_OFFSETOF(ResourceMgr, takenCount) == 0x540);
static_assert(NN_OFFSETOF(ResourceMgr, pTakenBits) == 0x548);
static_assert(NN_OFFSETOF(ResourceMgr, pMainThread) == 0x80);
static_assert(NN_OFFSETOF(ResourceMgr, pLoaderThreadsBegin) == 0x98);
static_assert(NN_OFFSETOF(ResourceMgr, pListedThreads) == 0x160);
static_assert(NN_OFFSETOF(ResourceMgr, listedThreadsMutex) == 0x168);
static_assert(NN_OFFSETOF(ResourceMgr, checksListedThreads) == 0x188);
static_assert(NN_OFFSETOF(ResourceMgr, pJobPool) == 0x190);
static_assert(NN_OFFSETOF(ResourceMgr, pMainThreadJob) == 0x1a0);
static_assert(NN_OFFSETOF(ResourceMgr, loadJobGroup) == 0x360);
static_assert(NN_OFFSETOF(ResourceMgr, countUnits) == 0x448);
static_assert(NN_OFFSETOF(ResourceMgr, freeUnits) == 0x4d0);
static_assert(NN_OFFSETOF(ResourceMgr, ppPackContexts) == 0x558);
static_assert(NN_OFFSETOF(ResourceMgr, packHandle) == 0x560);
static_assert(NN_OFFSETOF(ResourceMgr, packUsers) == 0x588);
static_assert(NN_OFFSETOF(ResourceMgr, unitTableCount) == 0x1e0);
static_assert(NN_OFFSETOF(ResourceMgr, ppUnitTables) == 0x1e8);
static_assert(NN_OFFSETOF(ResourceMgr, unitUnloadGroup) == 0x280);
static_assert(NN_OFFSETOF(ResourceMgr, unloadUnitDoneListener) == 0x290);
static_assert(NN_OFFSETOF(ResourceMgr, unloadUnits) == 0x4f8);
static_assert(NN_OFFSETOF(ResourceMgr, sources) == 0x6f0);
static_assert(NN_OFFSETOF(ResourceMgr, sourcesMutex) == 0x708);
static_assert(NN_OFFSETOF(ResourceMgr, pDevice) == 0x590);
static_assert(NN_OFFSETOF(ResourceMgr, packDevice) == 0x598);
static_assert(NN_OFFSETOF(ResourceMgr, sizeTablesLock) == 0x730);
static_assert(NN_OFFSETOF(ResourceMgr, sizeTables) == 0x760);
static_assert(NN_OFFSETOF(ResourceMgr, prefixesLock) == 0x778);
static_assert(NN_OFFSETOF(ResourceMgr, prefixes) == 0x7a8);

/// Hears of the loads' statuses and picks the units' sources (the manager's +0x40 too); its virtual functions are the
/// game's
class GUEST_CLASS(vt_res_listener) ResourceListener {
public:
    /// A unit's source for the query (the engine's code runs the listener's own, FindOwnSource, inline)
    GUEST_VIRTUAL_DEFAULT(0x70, resource_listener_find_source, FindOwnSource) ResourceSource* FindSource(const SourceQuery& query) const;
    /// The listener's own: the alternative source when asked and set, else its source, else by the size (at most
    /// 512 KB the small one) when both are set, else the default one (f_83badcb0)
    GUEST_REPLACE(resource_listener_find_source) ResourceSource* FindOwnSource(const SourceQuery& query) const;
    /// A load's status (the game's listener's records the path's hash for the status's kind when unk bit 0 is set)
    GUEST_VIRTUAL(0xa8) void OnStatus(HandleStatus status, const char* const* ppPath, s32 unk);
    /// After the manager's request (the game's listener's records the path's hash for the thread)
    GUEST_VIRTUAL(0xb0) void OnRequest(const sead::SafeString& path, const FileLoadArg& request);

    u8 reserved00[0x20];
    ResourceSource* pSource;          // +0x20
    ResourceSource* pSmallSource;     // +0x28
    ResourceSource* pLargeSource;     // +0x30
    ResourceSource* pDefaultSource;   // +0x38
    ResourceSource* pAltSource;       // +0x40
};
static_assert(NN_OFFSETOF(ResourceListener, pAltSource) == 0x40);

__attribute__((weak)) extern ResourceMgr* s_pResourceMgr;
__attribute__((weak)) extern ResourceListener* s_pResourceListener;
/// The class tables of FileLoadArg, LoadJobArg and SharedLoadArg
__attribute__((weak)) extern const u8 s_FileLoadArgVirtuals[];
__attribute__((weak)) extern const u8 s_LoadJobArgVirtuals[];
__attribute__((weak)) extern const u8 s_SharedLoadArgVirtuals[];
/// The class table of the cache clear's tag (the "ClearCaches" job's)
__attribute__((weak)) extern const u8 s_ClearCachesTagVirtuals[];
/// The resource code's own empty string (the engine has another one)
__attribute__((weak)) extern const char s_EmptyPath[];
/// The units' trees' lock (recursive) and the lock of their kinds' heaps
__attribute__((weak)) extern nn::os::MutexType s_UnitTreeMutex;
__attribute__((weak)) extern nn::os::MutexType s_UnitHeapMutex;
/// The tables of the units' path calls (UnitPathCall): the file size's, the read's and the find's
__attribute__((weak)) extern const u8 s_UnitFileSizeCallVirtuals[];
__attribute__((weak)) extern const u8 s_UnitLoadCallVirtuals[];
__attribute__((weak)) extern const u8 s_UnitFindCallVirtuals[];

/// The string's length; 0 for a null one or one past the engine's bound on a string
usize GetBoundedLength(const char* pString);
/// The paths' order by their first differing byte (unsigned); equal up to the engine's bound on a string
s32 ComparePaths(const char* pA, const char* pB);
/// The node linked in the tree by its hash, then its path, and the tree balanced; an equal node is replaced by it
/// (cut out, the tree's count one less). The caller blackens the root (f_836e3080)
GUEST_REPLACE(unit_tree_insert) void InsertUnitNode(sead::TreeNode** ppRoot, UnitTreeNode* pNode, UnitTree** ppTree);
/// The extension's entry in the named pack's group, else in the table's default group; null when neither has it
/// (f_836e0860)
GUEST_REPLACE(res_extension_find) ExtensionEntry* FindExtension(ExtensionTable* pTable, const sead::SafeString* pPackName,
                              const sead::SafeString* pExtension);
/// The node unlinked from the tree (the next one in order takes its place when it has both children), the tree
/// balanced by the turns up from the unlinked place (f_801bfff0, inlined here) and its count one less (f_801bb5c0)
GUEST_REPLACE(unit_tree_erase) void EraseUnitNode(sead::TreeNode** ppRoot, UnitTreeNode* pNode, UnitTree** ppTree);
/// This thread's object of the table: found (ThreadContextTable::Find), else under the table's mutex found or made
/// (MakeThreadContext) (f_801b3f60)
GUEST_REPLACE(thread_context_get) void* GetThreadContext(ThreadContextTable* pTable);
/// The unit's holders changed by the count under the units' trees' lock (-1 from 0: not held by itself either); the
/// last of a unit settled by its second job: that job one user less, cancelled by the last; a failed resource's
/// holder let go (UnitFlag::Holds, with the manager's FailedKind::DropsHolder); a unit no one holds leaves its tree unless it
/// is kept (UnitFlag::KeptUnheld, +5 bit 0 and +6 bit 0, not failed) (f_801b50c0)
GUEST_REPLACE(resource_unit_change_holders) bool ChangeUnitHolders(ResourceUnit& unit, s32 count);   // true
/// The game's manager's DrainCountRing (resource_count_ring_drain)
GUEST_REPLACE(resource_count_ring_drain) bool DrainResourceCountRing(engine::JobRunMessage::Info& info);
/// The game's manager's PrepareUnitLoad (resource_mgr_prepare_unit_load)
GUEST_REPLACE(resource_mgr_prepare_unit_load) bool PrepareResourceUnitLoad(engine::JobRunMessage::Info& info);
/// The unloads queued so far submitted (SubmitUnloads, inlined), then the unit's taken mark cleared and its number put
/// on the unload ring (a full ring: not) (f_801bc650)
GUEST_REPLACE(resource_mgr_queue_unit_release) void QueueUnitRelease(ResourceMgr& mgr, ResourceUnit& unit);

// ---- engine calls (still the game's code: the per-thread tables, the job queue's cancel and move, the casts, the heaps'
// and the resources' virtual functions) ----

/// The calling thread's object of the table made (a free node, or a tree's own made) and put in the tree, kept in the
/// TLS slot when caches (f_80dbd050)
GUEST_CALL(thread_context_make) void* MakeThreadContext(ThreadContextTable* pTable, uintptr_t thread, bool caches);
/// The job taken off its queue (pQueue, its own) when queued; with waits a running one waited for; 0 no job, 4 another
/// queue's, 5 settled, 1 taken off, 2 running, 3 waited (f_80b24b10)
GUEST_CALL(job_queue_cancel) s32 CancelJob(engine::JobQueue* pQueue, engine::Job* pJob, bool waits);
/// The calling thread's pack (a Handle of the table) let go when it is ready (f_801b2640)
GUEST_REPLACE(thread_pack_release) void ReleaseThreadPack(ThreadContextTable* const* ppPacks);
/// The second job group's function: the message's unit (its tag) runs its second job (f_836db430)
GUEST_REPLACE(resource_second_job_of_tag) bool RunSecondJobOfTag(engine::JobRunMessage::Info& info);

/// The calling thread's pack replaced for a while (the engine's "ThreadLocalArchiveSetter"): the pack it had is kept
/// in the scope's handle and given back by Leave
struct ThreadPackScope {
    ResourceMgr* pMgr = nullptr;   // +0x00: set while the scope holds the thread's pack
    Handle saved;                  // +0x08: the thread's pack before (a shared load of it)

    /// The thread's ready pack taken into saved and let go; then, without a ready one, the thread's pack made a
    /// shared load of pPack's unit (f_8080bec0). Nothing when the scope holds already
    GUEST_REPLACE(thread_pack_scope_enter) void Enter(const Handle* pPack);
    /// The thread's pack let go; a kept pack given back to the thread (when it has no ready one) and saved unloaded
    /// (f_8080bdf0)
    GUEST_REPLACE(thread_pack_scope_leave) void Leave();
};
static_assert(NN_OFFSETOF(ThreadPackScope, saved) == 0x08);
/// The resource as the engine's binary file resource (its class check, Resource::CastTo, against the class's
/// description, made at its first use as the engine's guarded static), or null
BinaryResource* CastBinaryResource(Resource* pResource);
/// The resource as the class a unit's resource is made as (its class check against the description the units' make
/// and read take: a class derived from the binary file resource's, its table shared with the pack resource class's),
/// or null
BinaryResource* CastUnitResource(Resource* pResource);
/// sead::ExpHeap::create (f_809df710): (size, name, parent, alignment, direction, lock)
GUEST_CALL(sead_exp_heap_create_b) sead::Heap* MakeExpHeap(u64 size, const sead::SafeString* pName, sead::Heap* pParent, s32 alignment, s32 direction, bool enableLock);
/// sead::FrameHeap::create's (f_809e00b0): (size, name, parent, alignment, direction, lock)
GUEST_CALL(sead_frame_heap_create_b) sead::Heap* MakeFrameHeap(u64 size, const sead::SafeString* pName, sead::Heap* pParent, s32 alignment, s32 direction, bool enableLock);
/// The heap as a PagedHeap (its class check, sead::Heap::CastTo, against the class's description)
PagedHeap* CastPagedHeap(sead::Heap* pHeap);
/// The cast a source's cache clear and allocator release make (their own guarded description, its table the paged heap
/// class's: likely another heap class's, folded; the class check compares the description's address, so the paged
/// heap's description does not stand in for it); its pages are read as PagedHeap's
PagedHeap* CastSourcePagedHeap(sead::Heap* pHeap);
/// The pack's unit taken by the handle (a shared load) and its resource as a pack's, or null (f_80c7b180)
GUEST_REPLACE(resource_pack_load) PackResource* LoadPackResource(Handle& handle, const sead::SafeString& path, const LoadArg* pArg, HandleStatus* pStatus);
/// The queued job moved to the priority's place in its queue (f_8071de80)
GUEST_CALL(job_queue_move_job) void MoveJob(engine::JobQueue* pQueue, engine::Job* pJob, u8 priority);
/// Whether the path is left out of the pack (f_836decd0)
GUEST_CALL(res_pack_skip_check) void CheckPackSkip(void* pUnk50, PackSkip* pSkip, const sead::SafeString* pPath);
/// The pack's extension (f_836d7e80); false: none
GUEST_CALL(resource_handle_extension_get) bool GetPackExtension(sead::SafeString* pExtension, const Handle* pPack);
/// The path of the file in the pack (f_836dcb50)
GUEST_CALL(res_pack_path_make) void MakePackPath(ResourceMgr* pMgr, PathBuffer* pPath, const sead::SafeString* pPackName);
/// The factory as the resource factory class (its class check, Factory::CastTo, against the class's description), or
/// null
const ResourceFactory* CastFactory(const Factory* pFactory);
/// The resource as a pack's resource (its class check against the class's description), or null
PackResource* CastPackResource(Resource* pResource);
/// The handle's resource as the class a pack's resource is made as (its class check against the engine's guarded
/// description), or null (f_80fd3640)
GUEST_CALL(res_handle_pack_archive) PackResource* GetPackArchive(const Handle& handle);
/// Whether the request's device (pDevice) is of the class that marks a unit's unitFlags bit 5 (its class check against
/// the class's description)
bool IsMarkedDevice(sead::FileDevice* pDevice);
/// A source's heap cast to the class a cache clear casts it to (ResourceSourceFlag::CastsHeap; the class's description made first, as
/// the engine's guarded static): null for none
sead::Heap* CastSourceHeap(sead::Heap* pHeap);

}  // namespace engine::res
