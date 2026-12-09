#pragma once

#include <atomic>
#include <cstddef>

#include "engine/engine_Job.h"
#include "engine/engine_Waits.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"

namespace sead {
class Heap;
class SafeString;
}

// The engine's resource system: handles, the units that hold loaded resources, and the manager's free units
// (work/handover/asset-loading.md)

namespace engine::res {

/// Its source's (unit +0x18) description
struct ResourceSourceInfo {
    u8 unk00[0x20];
    const char* pName;   // +0x20: "Audio...", "Sound..." mark failures by kind
};
static_assert(offsetof(ResourceSourceInfo, pName) == 0x20);

/// What the units' resources are made as (the engine's resource classes; their virtual functions are not ported)
struct Resource {
    const void* pVirtuals;
    void* pData;           // +0x08: the file
    u32 size;              // +0x10
    u8 unk14[0x20 - 0x14];
    sead::Heap* pHeap;     // +0x20: set while the resource is made or set up

    /// Its virtual function +0x58: what the file holds set up (false: failed)
    bool SetUp();
};
static_assert(offsetof(Resource, pData) == 0x08);
static_assert(offsetof(Resource, pHeap) == 0x20);

/// The engine's binary file resource class
struct BinaryResource : Resource {
    /// Its virtual function +0x48: the resource made of the file with the allocator (false: failed)
    bool Create(void* pFileData, u32 fileSize, void* pAllocator);
};

/// A heap that keeps its blocks in 64 KB pages of 4 KB cells, larger blocks in a tree (an engine class)
struct PagedHeap {
    static constexpr u32 Flag_Locked = 1u << 0;

    /// A large block (the tree is ordered by address: smaller ones on the left)
    struct Block {
        const Block* pLeft;
        const Block* pRight;     // +0x08
        u8 unk10[8];
        uintptr_t address;       // +0x18
        u64 size;                // +0x20
    };

    /// The size of the block at the address: a cell's count (4 KB each) in its page's table at +0x14 (a nibble a cell),
    /// else the tree's block, which is there
    u64 GetBlockSize(uintptr_t address);

    u8 unk00[0x88];
    nn::os::MutexType mutex;     // +0x88: taken when Flag_Locked
    u32 flags;                   // +0xa8
    u8 unkac[0xf8 - 0xac];
    const Block* pBlocks;        // +0xf8
};
static_assert(offsetof(PagedHeap, mutex) == 0x88);
static_assert(offsetof(PagedHeap, flags) == 0xa8);
static_assert(offsetof(PagedHeap, pBlocks) == 0xf8);
static_assert(offsetof(PagedHeap::Block, address) == 0x18);

/// Whose memory a unit's resource takes (unit +0x20)
struct ResourceOwner {
    static constexpr u16 Flag_PagedHeap = 1u << 5;   // its heap is a PagedHeap

    u8 unk00[0x10];
    u16 flags;           // +0x10
    u8 unk12[6];
    void* pHeap;         // +0x18
};
static_assert(offsetof(ResourceOwner, flags) == 0x10);
static_assert(offsetof(ResourceOwner, pHeap) == 0x18);

/// What a unit's file comes from (unit +0x18)
struct ResourceSource {
    static constexpr u16 Flag_Quiet = 1u << 0;        // a load that does not end is not reported
    static constexpr u16 Flag_CountsKind = 1u << 2;   // such a load marks the manager's failed kinds

    u8 unk00[0x10];
    u16 flags;                          // +0x10
    u8 unk12[6];
    const ResourceSourceInfo* pInfo;    // +0x18
    u8 unk20[0x48];
    s32 hasFailed;                      // +0x68: set once (0 to 1)
    u8 unk6c[0xa0 - 0x6c];
    u64 countedSizes[2];                // +0xa0: its units' allocators' memory (ResourceUnit::CountMemory)
};
static_assert(offsetof(ResourceSource, flags) == 0x10);
static_assert(offsetof(ResourceSource, pInfo) == 0x18);
static_assert(offsetof(ResourceSource, hasFailed) == 0x68);
static_assert(offsetof(ResourceSource, countedSizes) == 0xa0);

/// A unit: one loaded (or loading) resource; the manager's array holds them
struct ResourceUnit {
    static constexpr s32 Status_Reading = 7;
    static constexpr s32 Status_Read = 8;          // the file is in; the resource is not made yet
    static constexpr s32 Status_Making = 10;
    static constexpr s32 Status_MakeFailed = 12;
    static constexpr s32 Status_SettingUp = 13;
    static constexpr s32 Status_Ready = 14;
    static constexpr s32 Status_SetUpFailed = 15;
    static constexpr u32 FailedStatuses = 0x9200;  // 9, 12 and 15
    static constexpr u8 Flag04_SetUp = 1u << 4;
    static constexpr u8 Flag04_SecondState = 1u << 7;   // the load settles with the second job instead of the status
    static constexpr u32 Flag0c_Uncounted = 1u << 0;    // its memory is not counted: marked counted (bit 3) instead
    static constexpr u32 Flag0c_CountedFirst = 1u << 1;
    static constexpr u32 Flag0c_CountedSecond = 1u << 2;
    static constexpr u32 Flag0c_Counted = 1u << 3;
    static constexpr u32 Flag0c_CountLater = 1u << 18;   // counted by the manager's count ring (+0x448)
    static constexpr u32 Flag0c_Holds = 1u << 19;        // a failed resource lets one holder go
    static constexpr u32 Flag0c_NeedsSetUp = 1u << 23;   // a binary resource: made of the file, then set up
    static constexpr u8 Kind_OwnHeapA = 2;               // kinds whose resource is made with the unit's own heap (+0x70)
    static constexpr u8 Kind_OwnHeapB = 5;

    /// Ready (14), or read (8) with its resource and set up
    bool IsResourceReady() const;
    /// Its resource made of the file and set up, by the first of its handles to finish; the others wait (from
    /// f_80387710). False when that failed
    bool MakeResource(sead::Heap* pHeap);
    /// Its memory counted (or queued for counting, or marked counted) after the resource is made or failed
    void CountOrQueue(u32 flagsSeen);
    /// A failed resource lets go of the holder it had (Flag0c_Holds)
    void DropHolder();
    /// Its allocator's memory added to its source's counts, each once (f_801b6540)
    void CountMemory();
    /// Its allocator's memory: the owner's paged heap's block, else the allocator's own size
    u64 GetMemorySize() const;

    u8 unk00[2];
    u8 unk02;                   // +0x02: cleared when another handle takes the unit; bit 0: no second count
    u8 unk03;
    u8 flags04;                 // +0x04
    u8 unk05[2];
    u8 kind;                    // +0x07: Kind_*
    u8 unk08[4];
    u32 flags0c;                // +0x0c: bits 7..15 why it failed (Handle::TakeFailure); Flag0c_*
    s32 status;                 // +0x10
    u8 unk14[4];
    ResourceSource* pSource;    // +0x18
    ResourceOwner* pOwner;      // +0x20
    u8 unk28[8];
    void* pResource;            // +0x30: what was made of the file (Resource)
    u8 unk38[0x70 - 0x38];
    sead::Heap* pOwnHeap;       // +0x70: Kind_OwnHeapA / B's
    u8 unk78[0x90 - 0x78];
    s32 holders;                // +0x90: the handles given it by a shared load argument
    s32 users;                  // +0x94: the handles that hold it, less one
    u8 unk98[0xd0 - 0x98];
    engine::Job loadJob;        // +0xd0: reads the file
    engine::Job secondJob;      // +0x158
    u8 unk1e0[0x2a8 - 0x1e0];
    s32 finishers;              // +0x2a8: the handles that finished it (the first makes the resource)
    u8 unk2ac[0x2d0 - 0x2ac];
    nn::os::LightEventType madeEvent;   // +0x2d0: the first finisher is done
    u8 unk2dc[0x2e0 - 0x2dc];
    char* pPath;                // +0x2e0
    s32 pathCapacity;           // +0x2e8
    u8 unk2ec[0x390 - 0x2ec];
    void* pAllocator;           // +0x390: the resource's
};
static_assert(offsetof(ResourceUnit, flags04) == 0x04);
static_assert(offsetof(ResourceUnit, flags0c) == 0x0c);
static_assert(offsetof(ResourceUnit, status) == 0x10);
static_assert(offsetof(ResourceUnit, kind) == 0x07);
static_assert(offsetof(ResourceUnit, pSource) == 0x18);
static_assert(offsetof(ResourceUnit, pOwner) == 0x20);
static_assert(offsetof(ResourceUnit, pOwnHeap) == 0x70);
static_assert(offsetof(ResourceUnit, finishers) == 0x2a8);
static_assert(offsetof(ResourceUnit, madeEvent) == 0x2d0);
static_assert(offsetof(ResourceUnit, pAllocator) == 0x390);
static_assert(offsetof(ResourceUnit, pResource) == 0x30);
static_assert(offsetof(ResourceUnit, holders) == 0x90);
static_assert(offsetof(ResourceUnit, users) == 0x94);
static_assert(offsetof(ResourceUnit, loadJob) == 0xd0);
static_assert(offsetof(ResourceUnit, secondJob) == 0x158);
static_assert(offsetof(ResourceUnit, pPath) == 0x2e0);
static_assert(offsetof(ResourceUnit, pathCapacity) == 0x2e8);
static_assert(sizeof(ResourceUnit) == 0x398);

/// A handle's wait for the job that loads its resource (the engine's job queue)
struct ResourceTicket {
    static constexpr s32 State_Pending = 1;
    static constexpr s32 State_Failed = 3;

    s32 state;
    s32 waiters;
    void* pJob;     // +0x08: the job, while there is one
    void* pQueue;   // +0x10: its queue
};
static_assert(sizeof(ResourceTicket) == 0x18);

/// A load's argument: the engine's classes, the kind telling which (and the handle's kind)
struct LoadArg {
    static constexpr u8 Kind_File = 1;     // FileLoadArg
    static constexpr u8 Kind_Owned = 2;    // OwnedLoadArg
    static constexpr u8 Kind_Shared = 3;   // another handle's unit (SharedLoadArg); its statuses are not reported

    const void* pVirtuals = nullptr;   // +0x00: the engine's class
    u8 kind = Kind_File;               // +0x08
    u8 priority = 1;                   // +0x09: the load job's
    u8 unk0a = 1;
    u8 unk0b[5] = {};
};
static_assert(sizeof(LoadArg) == 0x10);

/// What a game object keeps of a resource it asked for (0x28 bytes; the game's constructor leaves flags 1, the rest 0)
struct Handle {
    static constexpr u8 StateMask = 7;
    static constexpr u8 State_Loading = 2;
    static constexpr u8 State_Released = 4;
    static constexpr u8 Flag_Requested = 1u << 1;   // (State_Loading's bit) a load was asked and not let go
    static constexpr u8 Flag_Done = 1u << 3;        // the state is final
    static constexpr s32 Status_None = 0;
    static constexpr s32 Status_Busy = 8;
    static constexpr s32 Status_UnitFailed = 9;
    static constexpr s32 Status_NoUnit = 0xf;      // also: the load failed; 5..15 are failures

    /// Asks for the file (or takes a shared load argument's unit) unless a load is asked already (status 8), then the
    /// resource when it is ready, else null; pStatus gets the status (texres_load_file)
    void* Load(const sead::SafeString& path, const LoadArg* pArg, s32* pStatus);
    /// The load's state made final once it settled: true when it is (f_80383bc0). The resource is made with pHeap.
    bool Update(sead::Heap* pHeap = nullptr);
    /// A requested load that settled and is not final yet (f_836d7aa0)
    bool IsLoadDone() const;
    /// A load that ended without its resource (f_80717dd0)
    bool IsFailed() const;
    /// A final load whose resource is there (f_801b13c0)
    bool IsReady() const;
    /// The status to the manager's listener, with the unit's path (f_80387ce0)
    void ReportStatus();
    /// The status from why the unit failed, reported; then Unload (f_81038b90)
    void TakeFailure();
    /// The unit's resource made once (MakeResource; the other handles wait for it), then the status reported; a
    /// failure (status 9) reported and unloaded (f_80387710). The resource is made with pHeap
    void FinishUnit(sead::Heap* pHeap);
    /// The ticket's job still runs
    bool IsTicketPending() const;
    /// The unit no longer changes under it (inlined by the queries)
    bool IsUnitSettled() const;

    /// Waits until the load's jobs have run: the ticket's, then the unit's two (f_8080c610)
    bool WaitLoad();
    /// Lets the resource go: waits for a pending load's job; the unit goes back to the manager (f_801b4090)
    void Unload();
    /// Unload, then the ticket's job is waited for and let go (texres_handle_release)
    void Finalize();

    u8 flags = 1;               // +0x00: the state (bits 0..2), Flag_Requested, bit 3 the state final
    u8 kind = 0;                // +0x01: the load argument's kind
    s32 status = 0;             // +0x04
    ResourceUnit* pUnit = nullptr;   // +0x08
    ResourceTicket ticket = {};      // +0x10
};
static_assert(offsetof(Handle, status) == 0x04);
static_assert(offsetof(Handle, pUnit) == 0x08);
static_assert(offsetof(Handle, ticket) == 0x10);
static_assert(sizeof(Handle) == 0x28);

/// LoadArg::Kind_Shared's
struct SharedLoadArg : LoadArg {
    u8 unk10[8] = {};
    const Handle* pShared = nullptr;   // +0x18: whose unit is taken
    sead::Heap* pHeap = nullptr;       // +0x20: what the handle's update makes its resource with
};
static_assert(offsetof(SharedLoadArg, pShared) == 0x18);
static_assert(offsetof(SharedLoadArg, pHeap) == 0x20);

/// LoadArg::Kind_Owned's
struct OwnedLoadArg : LoadArg {
    const char* pOwnerName = nullptr;   // +0x10
    const char* pLabel = nullptr;       // +0x18
    sead::Heap* pHeap = nullptr;        // +0x20: what the handle's update makes the resource with
};
static_assert(offsetof(OwnedLoadArg, pLabel) == 0x18);
static_assert(offsetof(OwnedLoadArg, pHeap) == 0x20);

/// A file load's settings (FileLoadArg's; a request copies them whole)
struct FileLoadSettings {
    u8 unk18 = 0;                   // +0x18
    u8 unk19[3] = {1, 1, 1};
    u8 unk1c = 0;
    u8 unk1d = 1;
    u8 unk1e = 1;
    u8 unk1f = 1;                   // +0x1f: cleared on a loader thread
    u8 unk20 = 1;
    u8 unk21 = 1;                   // +0x21: kept only on a thread of the manager's list
    u8 unk22[2] = {};
    u32 unk24 = 0;                  // +0x24
    u8 unk28[8] = {};
    const void* pTarget = nullptr;  // +0x30
    const void* unk38 = nullptr;    // +0x38: set: no pack is looked for
    u8 unk40[8] = {};
    const Handle* pPack = nullptr;  // +0x48: the pack's handle the file may be in
    u8 unk50[8] = {};
    sead::Heap* pHeap = nullptr;    // +0x58: what the handle's update makes the resource with
};
static_assert(sizeof(FileLoadSettings) == 0x48);

/// LoadArg::Kind_File's, and the manager's request (0x68 bytes; the engine's constructor's values)
struct FileLoadArg : LoadArg {
    FileLoadArg();

    const char* pOwnerName;      // +0x10: the engine's empty string
    FileLoadSettings settings;   // +0x18
    const char* pLabel;          // +0x60: the engine's empty string: the request takes the path
};
static_assert(offsetof(FileLoadArg, pOwnerName) == 0x10);
static_assert(offsetof(FileLoadArg, settings) == 0x18);
static_assert(offsetof(FileLoadArg, settings) + offsetof(FileLoadSettings, pPack) == 0x48);
static_assert(offsetof(FileLoadArg, settings) + offsetof(FileLoadSettings, pHeap) == 0x58);
static_assert(offsetof(FileLoadArg, pLabel) == 0x60);
static_assert(sizeof(FileLoadArg) == 0x68);

/// The manager's load job's description: the request run for the handle
struct LoadJobArg : engine::JobArg {
    Handle* pHandle = nullptr;           // +0x48
    const char* pLabel = nullptr;        // +0x50
    FileLoadArg* pRequest = nullptr;     // +0x58
    bool isOwned = false;                // +0x60: the argument was an OwnedLoadArg
};
static_assert(offsetof(LoadJobArg, pHandle) == 0x48);
static_assert(offsetof(LoadJobArg, isOwned) == 0x60);
static_assert(sizeof(LoadJobArg) == 0x68);

/// A table of objects, one per thread, made on a thread's first ask (not ported)
struct ThreadContextTable;

/// The manager's per-thread context that raises a load's priority while depth > 0
struct PriorityContext {
    u8 unk00[0x28];
    s32 depth;   // +0x28
};

/// The manager's per-thread context that makes a load wait for the manager's holds when state is 1
struct HoldContext {
    u8 unk00[0x2c];
    s32 state;   // +0x2c
};

/// What the manager's holds are (+0x78)
struct LoadHold {
    static constexpr u8 Flag_Blocks = 1u << 3;

    u8 unk00[0xd4];
    u8 flags;   // +0xd4
};

/// The threads of the manager's list (+0x160)
struct ThreadList {
    s32 count;
    const void* const* ppThreads;   // +0x08
};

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
    bool Push(u64 value);

private:
    Cell& GetCell(u64 position) const;
};
static_assert(offsetof(UnitRing, pCells) == 0x08);
static_assert(sizeof(UnitRing) == 0x20);

class ResourceListener;

/// The resource system's manager (one, s_pResourceMgr)
class ResourceMgr {
public:
    static constexpr u32 Failed_Audio = 0x800;
    static constexpr u32 Failed_Other = 0x1400;

    /// The load of a file for the handle: a shared argument's handle updated, else the request filled from the
    /// argument, its job run on the queue and waited for, the handle updated and the listener told; the status
    /// (f_80383e80)
    s32 RequestLoad(Handle& handle, const sead::SafeString& path, const LoadArg* pArg);
    /// The request from the argument; a file's request gets a ready pack (the thread's or the manager's, which then
    /// counts a user in *ppPackOwner) (f_836dc5b0)
    void FillRequest(FileLoadArg& request, ResourceMgr** ppPackOwner, const sead::SafeString& path, const LoadArg* pArg,
                     bool checksLoaderThread);
    /// The unit's number pushed on the count ring, for the manager to count its memory (f_803875b0)
    void QueueCount(ResourceUnit& unit);
    /// The handle's unit taken from it; when it was its last holder the unit is free again (f_80387170)
    void ReleaseUnit(Handle& handle);
    /// The unit's number in the array, -1 for one outside it
    s32 GetUnitIndex(const ResourceUnit* pUnit) const;

    u8 unk000[0x10];
    ThreadContextTable* const* ppPriorityContexts;   // +0x010: PriorityContext
    ThreadContextTable* const* ppHoldContexts;       // +0x018: HoldContext
    u8 unk020[0x30 - 0x20];
    u32 failedKinds;          // +0x030: Failed_*
    u8 unk034[0x40 - 0x34];
    ResourceListener* pListener;   // +0x040
    u8 unk048[0x70 - 0x48];
    s32 holdCount;                 // +0x070
    const LoadHold* const* ppHolds;   // +0x078
    const void* pMainThread;       // +0x080: its loads fill the manager's own job (+0x1a0)
    u8 unk088[0x98 - 0x88];
    const void* pLoaderThreadsBegin;   // +0x098: the loader threads (gsys::ThreadObject) lie in [begin, end]
    const void* pLoaderThreadsEnd;     // +0x0a0
    u8 unk0a8[0x160 - 0xa8];
    const ThreadList* pListedThreads;  // +0x160
    nn::os::MutexType listedThreadsMutex;   // +0x168
    u8 checksListedThreads;        // +0x188: 1: a request keeps its +0x21 only on a listed thread
    u8 unk189[7];
    engine::JobQueue* pJobQueue;   // +0x190
    u8 unk198[8];
    engine::Job* pMainThreadJob;   // +0x1a0
    u8 unk1a8[0x360 - 0x1a8];
    u8 loadJobGroup[8];            // +0x360: the load jobs' group (its size not read)
    u8 unk368[0x438 - 0x368];
    s32 unitCount;            // +0x438
    ResourceUnit* pUnits;     // +0x440
    UnitRing countUnits;      // +0x448: units whose memory is to be counted
    u8 unk468[0x4d0 - 0x468];
    UnitRing freeUnits;       // +0x4d0
    u8 unk4f0[0x558 - 0x4f0];
    ThreadContextTable* const* ppPackContexts;   // +0x558: a thread's pack (Handle)
    Handle packHandle;             // +0x560: the manager's pack
    s32 packUsers;                 // +0x588: the requests that use it; 0: none may
};
static_assert(offsetof(ResourceMgr, ppPriorityContexts) == 0x10);
static_assert(offsetof(ResourceMgr, failedKinds) == 0x30);
static_assert(offsetof(ResourceMgr, pListener) == 0x40);
static_assert(offsetof(ResourceMgr, holdCount) == 0x70);
static_assert(offsetof(ResourceMgr, pMainThread) == 0x80);
static_assert(offsetof(ResourceMgr, pLoaderThreadsBegin) == 0x98);
static_assert(offsetof(ResourceMgr, pListedThreads) == 0x160);
static_assert(offsetof(ResourceMgr, listedThreadsMutex) == 0x168);
static_assert(offsetof(ResourceMgr, checksListedThreads) == 0x188);
static_assert(offsetof(ResourceMgr, pJobQueue) == 0x190);
static_assert(offsetof(ResourceMgr, pMainThreadJob) == 0x1a0);
static_assert(offsetof(ResourceMgr, loadJobGroup) == 0x360);
static_assert(offsetof(ResourceMgr, unitCount) == 0x438);
static_assert(offsetof(ResourceMgr, pUnits) == 0x440);
static_assert(offsetof(ResourceMgr, countUnits) == 0x448);
static_assert(offsetof(ResourceMgr, freeUnits) == 0x4d0);
static_assert(offsetof(ResourceMgr, ppPackContexts) == 0x558);
static_assert(offsetof(ResourceMgr, packHandle) == 0x560);
static_assert(offsetof(ResourceMgr, packUsers) == 0x588);

/// Hears of the loads' statuses (the manager's +0x40 too)
class ResourceListener {
public:
    /// Its virtual functions (not ported)
    void OnStatus(s32 status, const char* const* ppPath, s32 unk);
    /// After the manager's request (virtual +0xb0)
    void OnRequest(const sead::SafeString& path, const FileLoadArg& request);
};

__attribute__((weak)) extern ResourceMgr* s_pResourceMgr;
__attribute__((weak)) extern ResourceListener* s_pResourceListener;
/// The class tables of FileLoadArg and LoadJobArg
__attribute__((weak)) extern const u8 s_FileLoadArgVirtuals[];
__attribute__((weak)) extern const u8 s_LoadJobArgVirtuals[];

// ---- engine calls (not ported: the job queue, the per-thread tables, the making of the resource) ----

/// This thread's object of the table, made on its first ask (f_801b3f60)
void* GetThreadContext(ThreadContextTable* pTable);
/// Waits until the ticket's job has signalled that it ran, the waiters counted; the last lets the job go (f_801b27a0)
void WaitTicketDone(ResourceTicket& ticket);
/// The resource as the engine's binary file resource (its own class check, virtual function 0, against the class's
/// description), or null
BinaryResource* CastBinaryResource(Resource* pResource);
/// The heap as a PagedHeap (its class check, virtual function +0x10, against the class's description)
PagedHeap* CastPagedHeap(void* pHeap);
/// The allocator's size (its virtual function +0x78)
u64 GetAllocatorSize(void* pAllocator);
/// Waits until the ticket's job has run (f_8071e280)
void WaitTicket(ResourceTicket& ticket);
/// Lets the ticket's job go (f_80d99030)
void ReleaseTicket(ResourceTicket& ticket);

}  // namespace engine::res
