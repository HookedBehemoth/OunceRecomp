#pragma once

#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_PtrArray.h"

namespace agl {

class CompactibleHeap;
struct TextureMemory;

/// A block record's flags, its low four bits (the high four: its alignment's log2 less 1, HeapBlock::AlignmentShift)
enum class HeapBlockFlag : u8 {
    None = 0,
    Locked = 1 << 0,      // its texture is being written: it may not move
    Evictable = 1 << 1,   // its texture is in the cache
    Unk2 = 1 << 2,        // a texture memory's Unk2, carried along (nothing in the port sets it first)
    Freed = 1 << 3,       // freed while a job moves it (the job's Freed)
};
NN_UTIL_ENUM_FLAGS(HeapBlockFlag)

/// A block's record ("aglTextureDataMgr::CompactibleHeap" keeps its blocks' records apart from the memory they describe:
/// a pool of them after its tables). The links are relative: in 8 bytes from the record, 0 for none (or itself, in a ring).
struct HeapBlock {
    /// What the record is
    enum class Magic : u32 {
        Free = 0xd15ab1ed,
        Used = 0xad000d1e,       // a block in use, and the heap's two bounds
        Released = 0xdeadc0de,   // back in the record pool
    };
    using Flag = HeapBlockFlag;
    static constexpr u32 AlignmentShift = 4;            // the flags' high bits: the alignment's log2, less 1

    /// A free block's ring of its size class
    struct ClassLinks {
        s32 next;
        s32 prev;
    };
    /// A used block's own
    struct UseInfo {
        u32 owner;        // the texture's place in the manager, in 8 bytes
        u16 headerSize;   // the bytes before the texels
        u16 tailPad;      // the bytes after the allocation
    };

    Magic magic;            // +0x00 (in the record pool: the next free record, 8 bytes)
    s32 next;               // +0x04: the next block by address
    s32 prev;               // +0x08
    s32 tableNext;          // +0x0c: the ring of its bucket in the heap's address table
    s32 tablePrev;          // +0x10
    u32 reserved14;
    u64 address;            // +0x18
    u64 size;               // +0x20
    union {
        ClassLinks links;
        UseInfo use;
    } info;                 // +0x28
    Flag flags;             // +0x30
    u8 job;                 // +0x31: the mover's job that moves it, + 1 (0: none)
    u16 headPad;            // +0x32: the allocation is at address + headPad
    u32 reserved34;
    sead::ListNode link;    // +0x38: the heap's list of its records

    bool IsUsed() const { return magic == Magic::Used; }
    bool IsFree() const { return magic == Magic::Free; }
    HeapBlock* At(s32 units) { return reinterpret_cast<HeapBlock*>(reinterpret_cast<u8*>(this) + static_cast<s64>(units) * 8); }
    HeapBlock* GetNext() { return next != 0 ? At(next) : nullptr; }
    HeapBlock* GetPrev() { return prev != 0 ? At(prev) : nullptr; }
    bool Contains(u64 point) const { return address <= point && point < address + size; }
};
static_assert(NN_OFFSETOF(HeapBlock, address) == 0x18);
static_assert(NN_OFFSETOF(HeapBlock, info) == 0x28);
static_assert(NN_OFFSETOF(HeapBlock, flags) == 0x30);
static_assert(NN_OFFSETOF(HeapBlock, headPad) == 0x32);
static_assert(NN_OFFSETOF(HeapBlock, link) == 0x38);
static_assert(sizeof(HeapBlock) == 0x48);

/// The heap's blocks of one kind (free or used) by address: 32 buckets of 32 slots of the heap's range, each a ring
struct HeapBlockTable {
    u32 bucketBits;                // +0x0000
    u32 slotBits[32];              // +0x0004
    u32 reserved84;
    HeapBlock* pSlots[32][32];     // +0x0088
};
static_assert(NN_OFFSETOF(HeapBlockTable, pSlots) == 0x88);
static_assert(sizeof(HeapBlockTable) == 0x2088);

struct HeapMoveJob;

/// A move record's flags
enum class HeapMoveRecordFlag : u8 {
    None = 0,
    Active = 1 << 0,    // (its job's Active)
    Applied = 1 << 1,   // the frame update rebound its texture
};
NN_UTIL_ENUM_FLAGS(HeapMoveRecordFlag)

/// A move the frame update applies to its texture (the mover's list of them)
struct HeapMoveRecord {
    using Flag = HeapMoveRecordFlag;

    u64 oldAddress;        // +0x00: the allocation's address before
    u64 newAddress;        // +0x08
    u64 size;              // +0x10
    u32 alignment;         // +0x18
    u16 headerSize;        // +0x1c
    u8 state;              // +0x1e
    Flag flags;            // +0x1f
    u32 owner;             // +0x20
    u32 reserved24;
    HeapMoveJob* pJob;     // +0x28
};
static_assert(sizeof(HeapMoveRecord) == 0x30);

/// A move job's flags (its block's Locked, Evictable, Unk2 and Unk3 carried as Locked, Evictable, Unk3 and Freed)
enum class HeapMoveJobFlag : u8 {
    None = 0,
    Active = 1 << 0,
    Locked = 1 << 1,
    Evictable = 1 << 2,
    Unk3 = 1 << 3,    // its block's Unk2
    Freed = 1 << 4,   // its block was freed while it moved
};
NN_UTIL_ENUM_FLAGS(HeapMoveJobFlag)

/// One block's move (the compaction's): its block, the block it goes to, and its copy through the work area
struct HeapMoveJob {
    using Flag = HeapMoveJobFlag;
    static constexpr Flag AllFlags = Flag::Active | Flag::Locked | Flag::Evictable | Flag::Unk3 | Flag::Freed;   // (bits 5..7 kept)
    /// Where its copy is (the frame update's: once the texture is over its new block, Moved becomes MovedRebound and
    /// MovedFromWork MovedFromWorkRebound)
    enum class State : u8 {
        Chosen = 0,                 // the compaction's start picked it
        ToWork = 1,                 // being copied into the work area
        Moved = 2,                  // in the work area
        MovedRebound = 3,
        ToWorkAgain = 4,            // written while it was copied: copied again
        MovedAgain = 5,
        FromWork = 6,               // being copied from the work area to its new block
        MovedFromWork = 7,
        MovedFromWorkRebound = 8,
        FromWorkAgain = 9,          // written while it was copied from the work area: copied again
        MovedFromWorkAgain = 10,
        Reserved = 11,              // a part of a free block taken to keep it out of the moves (its job freed after)
    };

    State state;                // +0x00
    State lockedState;          // +0x01: the state when its texture was locked
    u8 reserved02[6];
    HeapBlock* pSource;         // +0x08
    HeapBlock* pTarget;         // +0x10
    Flag flags;                 // +0x18
    u8 index;                   // +0x19: its place, + 1
    u16 reserved1a;
    s32 alignment;              // +0x1c: negative: placed from the end
    u16 headerSize;             // +0x20
    u16 headPad;                // +0x22
    u32 reserved24;
    u64 size;                   // +0x28
    u32 owner;                  // +0x30
    u32 reserved34;
    u64 newAddress;             // +0x38
    u64 workAddress;            // +0x40: the allocation's copy in the work area while it moves
    HeapMoveRecord* pRecord;    // +0x48
    nn::os::MutexType mutex;    // +0x50
};
static_assert(NN_OFFSETOF(HeapMoveJob, flags) == 0x18);
static_assert(NN_OFFSETOF(HeapMoveJob, owner) == 0x30);
static_assert(NN_OFFSETOF(HeapMoveJob, mutex) == 0x50);
static_assert(sizeof(HeapMoveJob) == 0x70);

/// What orders a compaction's moves (a mover's own; the tera manager's movers have one)
struct GUEST_CLASS(vt_tera_move_comparator) HeapMoveComparator {
    /// Which of two moves goes first, by their copies in the work area (as a heapsort's comparison: negative, 0 or
    /// positive) (+0x0)
    GUEST_VIRTUAL(0x0) s32 Compare(u64 firstWork, u64 secondWork) const;
};

/// The compaction's mover: its jobs, the moves made, and the work area the moves copy through
struct HeapMover {
    /// With room for the count's jobs, their records and the sort buffer, from the heap (null: the current one); what gets
    /// no memory stays empty
    GUEST_REPLACE(texheap_mover_construct) void Construct(sead::Heap* pParent, s32 count);
    /// The work area of its compactions, unless one runs
    GUEST_REPLACE(texheap_mover_set_work) void SetWork(u64 address, u64 size);
    /// Its memory given back, before its own
    GUEST_REPLACE(texheap_mover_destruct) void Destruct();

    nn::os::MutexType mutex;            // +0x00
    nn::os::MutexType recordMutex;      // +0x20
    s32 jobCapacity;                    // +0x40
    u32 reserved44;
    HeapMoveJob* pJobs;                 // +0x48
    s32 jobCount;                       // +0x50
    u32 reserved54;
    sead::PtrArray<void> sortBuffer;    // +0x58
    HeapMoveComparator* pComparator;    // +0x68: with one, the moves are placed in its order (the tera manager's movers
                                        //  have one, agl_memory_pool_create_b; the texture heap's has none)
    sead::PtrArray<HeapMoveRecord> records;   // +0x70
    HeapMoveRecord* pFreeRecords;       // +0x80
    HeapMoveRecord* pRecordStorage;     // +0x88
    void* pCopier;                      // +0x90: a copier of the moved bytes: none (no code of the game's sets one; the
                                        //  movers' constructor leaves it), so the movers copy themselves
    u64 workAddress;                    // +0x98
    u32 workSize;                       // +0xa0
    u8 readyAtStart;                    // +0xa4: bit 0: a started compaction's records ready at once
    u8 minFrames;                       // +0xa5
    u8 movesReady;                      // +0xa6: the frame update has moves to apply
    u8 reservedA7;
    CompactibleHeap* pHeap;             // +0xa8: the heap it compacts now

    /// The job of a place (null past the capacity, as the engine computes it)
    HeapMoveJob* GetJob(u32 index) { return index < static_cast<u32>(jobCapacity) ? &pJobs[index] : nullptr; }
    /// The active job whose allocation is in the work area at the address
    HeapMoveJob* FindWorkJob(u64 address);
};
static_assert(NN_OFFSETOF(HeapMover, jobCapacity) == 0x40);
static_assert(NN_OFFSETOF(HeapMover, jobCount) == 0x50);
static_assert(NN_OFFSETOF(HeapMover, records) == 0x70);
static_assert(NN_OFFSETOF(HeapMover, workAddress) == 0x98);
static_assert(NN_OFFSETOF(HeapMover, movesReady) == 0xa6);
static_assert(NN_OFFSETOF(HeapMover, pHeap) == 0xa8);
static_assert(sizeof(HeapMover) == 0xb0);

/// The heap's compaction: its mover and its state, after the heap
struct HeapCompaction {
    /// The step the worker takes next
    enum class State : u8 {
        ToWork = 0,      // the moves copied into the work area (MoveToWork)
        ToTargets = 1,   // the old blocks freed and the moves copied to their new ones (MoveToTargets)
        Finish = 2,      // the jobs let go (FinishMoves)
        Idle = 3,
    };

    HeapMover* pMover;        // +0x000
    State state;              // +0x008
    u8 direction;             // +0x009
    u8 failures;              // +0x00a
    u8 modeAndFlag;           // +0x00b: the worker's mode (7 bits)
    u32 frames;               // +0x00c
    u64 history[256];         // +0x010
    s32 historyIndex;         // +0x810
    u32 reserved814;
};
static_assert(NN_OFFSETOF(HeapCompaction, historyIndex) == 0x810);
static_assert(sizeof(HeapCompaction) == 0x818);

/// A compactible heap's address tables
enum class CompactibleHeapMode : u8 {
    None = 0,
    SortedFree = 1 << 0,   // the free blocks' address table keeps its rings by address
    SortedUsed = 1 << 1,
    Texture = 3,           // both
    NoTables = 4,
};
NN_UTIL_ENUM_FLAGS(CompactibleHeapMode)

/// "aglTextureDataMgr::CompactibleHeap": a two-level segregated fit allocator over a range (the texture memory pool's),
/// its blocks' records apart from it, with address tables of its free and used blocks, compacted on a thread by its mover.
/// Game code outside the manager walks its records (the first block's record to the last bound, by their links).
class CompactibleHeap {
public:
    using Mode = CompactibleHeapMode;
    /// Allocate's search
    enum class Search : s32 {
        ByAddress = 0,   // the lowest address (negative alignment: the highest)
        BySize = 1,      // the size classes
    };
    static constexpr u64 ObjectSize = 0x1f48;

    /// The bytes the heap, its tables and its records take for so many blocks (f_80f6db80)
    GUEST_REPLACE(texheap_calc_record_area_size) static u64 CalcRecordAreaSize(s32 blockCount, Mode mode, bool hasMover);
    /// The heap made in place, over [start, start + size): its object, tables and records in the record area
    /// (texheap_compactible_create)
    GUEST_REPLACE(texheap_compactible_create) static CompactibleHeap* Create(const char* const* ppName, u8* pPlace, u64 recordAreaSize, u64 start, u64 size, Mode mode,
                                   HeapMover* pMover, bool isGpuOnly);

    // ---- its virtual functions ----
    /// The heap's object given up (virtual +0x08, f_80dc9e40)
    GUEST_REPLACE(texheap_destroy) void Destroy();
    /// A free block's front (or end, an offset below 0) taken for an allocation; the rest stays free (virtual +0x18)
    GUEST_REPLACE(texheap_take_block) HeapBlock* TakeBlock(HeapBlock& block, u64 size, s64 offset, u32 alignment, u16 headerSize, bool locked);
    /// A record joined into the block before it and back to the pool (virtual +0x20)
    GUEST_REPLACE(texheap_release_record) void ReleaseRecord(HeapBlock& block);
    /// The tables and the compaction let go (virtual +0x28)
    GUEST_REPLACE(texheap_finalize) void Finalize();
    /// One free block over the whole range (virtual +0x30)
    GUEST_REPLACE(texheap_reset) void Reset();
    /// The compaction's history cleared (virtual +0x38)
    GUEST_REPLACE(texheap_reset_history) void ResetHistory();
    /// An allocation of the size whose texels (headerSize bytes in) have the alignment (negative: from the end); 0: none
    /// (virtual +0x40)
    GUEST_REPLACE(texheap_allocate) u64 Allocate(u64 size, s32 alignment, u32 headerSize, Search search, bool locked);
    /// The allocation back, or the move of it stopped (virtual +0x48)
    GUEST_REPLACE(texheap_free) void Free(u64 address);

    // ---- its blocks ----
    /// The block that holds the address (f_8079ac40)
    GUEST_REPLACE(texheap_find_block) HeapBlock* FindBlock(u64 address);
    /// A block freed and joined with its free neighbours (f_83498c00)
    GUEST_REPLACE(texheap_free_block) HeapBlock* FreeBlock(HeapBlock& block);
    /// The free blocks (f_83538560: the walk of the records the game's jobs make)
    GUEST_REPLACE(texheap_count_free_blocks) s32 CountFreeBlocks();
    /// The block of a texture's allocation, or its move's: locked (texheap_block_lock)
    GUEST_REPLACE(texheap_block_lock) bool IsLocked(u64 address);
    GUEST_REPLACE(texheap_set_locked) void SetLocked(u64 address, bool locked);       // f_807999d0
    void SetEvictable(u64 address, bool evictable); // texheap_mark_evictable's
    GUEST_REPLACE(texheap_owner_tag) void SetOwner(u64 address, u32 owner);          // texheap_owner_tag
    /// A texture memory of the allocation (texheap_describe)
    GUEST_REPLACE(texheap_describe) bool Describe(TextureMemory& memory, u64 address);
    /// The allocation's move held while its texture is rebound (f_807980e0, f_80797fe0)
    GUEST_REPLACE(texheap_lock_move) bool LockMove(u64 address);
    GUEST_REPLACE(texheap_unlock_move) void UnlockMove(u64 address);

    // ---- its address tables (f_80f6e460, f_83498950, f_83498a50, f_8079b0d0) ----
    GUEST_REPLACE(texheap_insert_in_table) void InsertInTable(HeapBlock& block);
    GUEST_REPLACE(texheap_remove_from_table) void RemoveFromTable(HeapBlock& block);
    GUEST_REPLACE(texheap_find_below) HeapBlock* FindBelow(HeapBlockTable& table, u64 address, bool sorted, bool ownSlot);
    GUEST_REPLACE(texheap_find_above) HeapBlock* FindAbove(HeapBlockTable& table, u64 address, bool sorted, bool ownSlot);
    /// The free block whose end fits the allocation, from the highest address (f_83498700); its offset (<= 0)
    HeapBlock* FindFromEnd(u64 size, u32 alignment, u32 headerSize, s64* pOffset);

    // ---- its compaction (agl_HeapCompaction.cpp): the worker's step and the steps it runs ----
    /// A step of the compaction (texheap_compaction_worker): a new one started when the last is over, else the next of its
    /// moves. direction: 1 toward the start, 2 toward the end, 3 each in turn by the heap's free space; selection: which used
    /// blocks move (3 all); fromEnd: a moved block placed from the end of its new room; wholeRange: every block from the
    /// bound, past the last free one. mode: the worker's, which chooses how long it waits for the heap's lock. True when a
    /// step ran.
    GUEST_REPLACE(texheap_compaction_worker) bool Compact(u32 direction, u32 selection, bool fromEnd, bool wholeRange, u8 mode);
    /// The (nth + 1)-th largest free part, its start aligned, of the free blocks of the largest size class that has that
    /// many (texheap_find_free): its block; pUsable, if given, its bytes
    HeapBlock* FindFree(u32 alignment, u64* pUsable, s32 nth);
    /// The address tables walked from their first blocks, as the Compaction thread does after a step when the manager's
    /// flag asks for it (f_83538650, f_83538970): the reads only, nothing changes
    void WalkTables();

    nn::os::ReaderWriterLockType& GetLock() { return m_Lock; }
    u64 GetStart() const { return m_pHead->address; }
    u64 GetEnd() const { return m_pTail->address; }
    bool Contains(u64 address) const { return GetStart() <= address && address < GetEnd(); }
    u64 GetFreeSize() const { return m_FreeSize; }
    HeapCompaction* GetCompaction() { return m_pCompaction; }
    HeapMover& GetMover() { return *m_pCompaction->pMover; }
    bool IsGpuOnly() const { return m_IsGpuOnly; }

private:
    void Construct(u64 objectSize, u8* pBase, u64 recordAreaSize, u64 start, u64 size, Mode mode, bool isGpuOnly);
    void ResetBlocks(bool resetHistory);
    HeapBlock* NewRecord();
    void InsertAfter(HeapBlock& block, HeapBlock& next);
    void InsertInClass(HeapBlock& block);
    void RemoveFromClass(HeapBlock& block);
    HeapBlock* FindIn(HeapBlockTable& table, bool sorted, u64 address);
    /// The heap's read lock unless this thread writes it: the lock taken, or null
    nn::os::ReaderWriterLockType* LockToRead();
    /// The compaction's steps (texheap_compaction_start, texheap_compaction_move_a, _b, _c)
    bool StartCompaction(u32 direction, u32 selection, bool fromEnd, bool wholeRange);
    bool MoveToWork();
    bool MoveToTargets();
    bool FinishMoves();
    /// The heap's write lock, asked for again after a wait of the worker's mode until it is had
    void AcquireWriteLockWaiting();
    /// A moved allocation's bytes copied, as the movers copy them: through the mover's copier, or when the heap's memory is
    /// the GPU's (m_IsGpuOnly), by the host (CopyMovedBytes)
    void CopyMoved(u64 to, u64 from, u64 size);
    void WalkTablesLocked();

    const void* m_pVirtuals;                    // +0x0000
    nn::os::ReaderWriterLockType m_Lock;        // +0x0008
    Mode m_Mode;                                // +0x0038
    u8 m_SizeBits;                              // +0x0039: the size's bit count
    u8 reserved3a[6];
    u32 m_ClassBits;                            // +0x0040: the size classes' first level
    u32 m_SubclassBits[30];                     // +0x0044
    u32 reservedBc;
    HeapBlock* m_pClasses[30][32];              // +0x00c0: the free blocks by size
    HeapBlockTable* m_pFreeTable;               // +0x1ec0
    HeapBlockTable* m_pUsedTable;               // +0x1ec8
    HeapBlock* m_pFirst;                        // +0x1ed0: the first block
    HeapBlock* m_pHead;                         // +0x1ed8: the bound before it (its address: the start)
    HeapBlock* m_pTail;                         // +0x1ee0: the bound after the last (its address: the end)
    u64 m_FreeSize;                             // +0x1ee8
    sead::ListImpl m_Records;                   // +0x1ef0: the records in use (at HeapBlock::link), their count +0x1f00
    HeapBlock* m_pFreeRecords;                  // +0x1f08
    HeapBlock* m_pRecordArray;                  // +0x1f10
    s32 m_RecordCapacity;                       // +0x1f18
    u32 reserved1f1c;
    bool m_IsInitialized;                       // +0x1f20
    bool m_IsGpuOnly;                           // +0x1f21: the memory pool is GPU-only (1: the compaction's movers copy
                                                //  each moved block's bytes, without a copier: CopyMovedBytes; the
                                                //  texture manager's heap has it: docs/direct/texture-streaming.md)
    u8 reserved1f22[6];
    u64 m_Start;                                // +0x1f28
    u64 m_Size;                                 // +0x1f30
    HeapCompaction* m_pCompaction;              // +0x1f38
    const char* m_pName;                        // +0x1f40

    friend struct CompactibleHeapLayout;
};

struct CompactibleHeapLayout {
    static_assert(NN_OFFSETOF(CompactibleHeap, m_Mode) == 0x38);
    static_assert(NN_OFFSETOF(CompactibleHeap, m_ClassBits) == 0x40);
    static_assert(NN_OFFSETOF(CompactibleHeap, m_pClasses) == 0xc0);
    static_assert(NN_OFFSETOF(CompactibleHeap, m_pFreeTable) == 0x1ec0);
    static_assert(NN_OFFSETOF(CompactibleHeap, m_pFirst) == 0x1ed0);
    static_assert(NN_OFFSETOF(CompactibleHeap, m_pTail) == 0x1ee0);
    static_assert(NN_OFFSETOF(CompactibleHeap, m_FreeSize) == 0x1ee8);
    static_assert(NN_OFFSETOF(CompactibleHeap, m_Records) == 0x1ef0);
    static_assert(NN_OFFSETOF(CompactibleHeap, m_RecordCapacity) == 0x1f18);
    static_assert(NN_OFFSETOF(CompactibleHeap, m_IsGpuOnly) == 0x1f21);
    static_assert(NN_OFFSETOF(CompactibleHeap, m_pCompaction) == 0x1f38);
    static_assert(NN_OFFSETOF(CompactibleHeap, m_pName) == 0x1f40);
    static_assert(sizeof(CompactibleHeap) == CompactibleHeap::ObjectSize);
};

/// The host's copy of a moved block's bytes (the movers' memcpy): the bytes at to end up those at from, exactly; the host
/// may leave pages that were never written unbacked instead of copying their zeros (ounce_HeapCopy.cpp)
void CopyMovedBytes(u64 to, u64 from, u64 size);

/// The heap's virtual function tables: the compactible heap's, and its base's (left when it is destroyed)
__attribute__((weak)) extern const u8 s_CompactibleHeapVirtuals[];
__attribute__((weak)) extern const u8 s_HeapBaseVirtuals[];

}  // namespace agl
