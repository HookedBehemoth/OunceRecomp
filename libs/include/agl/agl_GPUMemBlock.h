#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_PtrArray.h"
#include "sead/sead_SafeString.h"

// agl's GPU memory: an NVN memory pool with its CPU mapping (MemoryPool), the heap pools gsys allocates from
// (MemoryPoolHeap, made by gpu_pool_create), and a block of such a pool (GPUMemBlockBase), as OoT's code lays them out:
//  - f_834be840 initializes a MemoryPool: nvnMemoryPoolInitialize on +0x00, the nvnMemoryPoolMap pointer to +0x100,
//    the NVN flags | 0x80000000 to +0x108, a serial to +0x10c;
//  - gpu_pool_create makes a MemoryPoolHeap: its storage +0x18, block list +0x20 (node offset +0x34 = 0x20), size
//    +0x38, its MemoryPool at +0x40 (whose owner +0x110 is the heap), its group's list nodes +0x158 and +0x168, a name
//    at +0x178;
//  - f_834bbc80 sets a block up: memory +0x08, pool +0x10, size +0x30, flag 8 at +0x3a, and links it into the heap.
// So "[[ubo+0x38]+0x10]+0x100", the CPU mapping the docs name (docs/graphics/memory.md), is the block's pool's
// cpuAddress. Names: agl's (GPUMemBlockBase) where the engine's strings give them; MemoryPool / MemoryPoolHeap are
// named by what they hold.

namespace agl {
class GPUMemBlockBase;
}  // namespace agl

namespace sead {
class Heap;
}  // namespace sead

namespace agl::detail {

class MemoryPoolHeap;
struct GPUMemLayoutAssert;

/// What a pool is asked for (ubo_heap_block_alloc's, on its stack, for gpu_pool_create and f_834be840): the NVN flags,
/// the unit a heap pool's blocks are counted in, whether the block may share a heap pool
struct MemoryPoolRequest {
    u64 nvnFlags = 0;      // +0x00: the low 32 bits (f_834be840 stores the 8 bytes, the high 4 then overwritten)
    u64 unit = 0;          // +0x08
    bool shares = false;   // +0x10
};

/// A block's memory attributes (agl_memory_pool_create's and ubo_heap_block_alloc's last word) that pick the pool's flags
/// beyond the settings' masks (MemoryPoolFlagsOf)
/// (the attribute words stay u32: the settings' masks and a block's kind hold bits these do not name)
enum class MemoryAttribute : u32 {
    None = 0,
    Compressible = 1u << 2,
    CpuCached = 1u << 3,
    GpuTimestamps = 1u << 4,   // the GPU time stamps' reports (agl::perf::GPUTimeStampArray)
    Physical = 1u << 8,
    SyncEvents = 1u << 11,     // agl::driver::QueueArray(SyncEvent)'s words
};
NN_UTIL_ENUM_FLAGS(MemoryAttribute)
/// The NVN flags of a pool for a block's attributes, as agl_memory_pool_create and ubo_heap_block_alloc compute them
/// (agl_GPUMemBlock.cpp)
u32 MemoryPoolFlagsOf(u32 attributes);

/// An NVN memory pool and its CPU mapping.
class MemoryPool {
public:
    /// The flags word's own bits above the NVN flags (which are its low 28 bits)
    enum class Flag : u32 {
        Mirror = 0x40000000u,   // of memory mapped elsewhere, with no NVN pool (InitializeMapped: the unit tests')
        Initialized = 0x80000000u,
    };

    vk::MemoryPool* GetNativePool() { return &m_NativePool; }
    const vk::MemoryPool* GetNativePool() const { return &m_NativePool; }
    /// Whether the NVN pool object was made (a mirror of a pool has none)
    bool HasNativePool() const { return IsInitialized() && (m_Flags & nn::util::ToUnderlying(Flag::Mirror)) == 0; }
    void* GetCpuAddress() const { return m_pCpuAddress; }
    /// nn::gfx::MemoryPoolProperty the pool was made with
    u32 GetNvnFlags() const { return m_Flags & 0x0fffffffu; }
    bool IsInitialized() const { return (m_Flags & nn::util::ToUnderlying(Flag::Initialized)) != 0; }
    /// the global counter's value when the pool was made
    u32 GetSerial() const { return m_Serial; }
    MemoryPoolHeap* GetHeap() const { return m_pHeap; }

    /// Makes the NVN pool over the storage (agl_memory_pool_init): the builder's defaults, the device, the request's NVN flags (their
    /// low 28 bits) and the storage; the pool initialized and mapped, the flags with Flag::Initialized, the next serial
    void Initialize(void* pStorage, u64 size, const MemoryPoolRequest& request, const nn::gfx::PoolMaker& maker);
    /// The same with the builder's flags and the flags kept given apart (agl_GPUMemBlock.cpp)
    void Make(void* pStorage, u64 size, u32 builderFlags, u32 flags, const nn::gfx::PoolMaker& maker);
    /// The fields after the NVN pool cleared, as agl_memory_pool_create clears them before it makes the pool
    void Reset() {
        m_pCpuAddress = nullptr;
        m_Flags = 0;
        m_Serial = 0;
        m_pHeap = nullptr;
    }
    /// Its NVN pool finalized, the serial and Flag::Initialized cleared (the pool's end, inlined in the game)
    void Finalize();

    /// A virtual pool of the size (dta_virtual_pool_create): no storage, the flags' kinds beyond the CPU's with Virtual and
    /// CPU no access (0x201), the flags with Flag::Initialized, the next serial
    void MakeVirtual(u64 size, u32 flags);
    /// The flags word as it is (the NVN flags and Flag::Initialized)
    u32 GetFlags() const { return m_Flags; }
    void SetHeap(MemoryPoolHeap* pHeap) { m_pHeap = pHeap; }

    /// The state f_834be840 leaves for a pool that is already mapped (a mirror of a pool made elsewhere): the CPU
    /// mapping, the NVN flags with Flag::Initialized, no heap. (The NVN pool object itself is not made.)
    void InitializeMapped(void* pCpuAddress, u32 nvnFlags) {
        m_pCpuAddress = pCpuAddress;
        m_Flags = nvnFlags | nn::util::ToUnderlying(Flag::Initialized) | nn::util::ToUnderlying(Flag::Mirror);
        m_pHeap = nullptr;
    }

private:
    vk::MemoryPool m_NativePool = {};   // +0x000
    void* m_pCpuAddress = nullptr;     // +0x100: nvnMemoryPoolMap
    u32 m_Flags = 0;                   // +0x108: the NVN flags | Flag::Initialized
    u32 m_Serial = 0;                  // +0x10c: a global counter at creation
    MemoryPoolHeap* m_pHeap = nullptr; // +0x110: the heap pool holding it, or null

    friend struct GPUMemLayoutAssert;
};
static_assert(sizeof(MemoryPool) == 0x118);

/// gpu_pool_create's flags: no sharing, and the peak kept (bits 1 and 3: the heap manager's, not read there)
enum class MemoryPoolCreateFlag : u32 {
    None = 0,
    Private = 1u << 0,
    TrackPeak = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(MemoryPoolCreateFlag)

/// A heap pools' group's flags
enum class MemoryPoolHeapGroupFlag : u32 {
    None = 0,
    SharesPools = 1u << 0,   // its pools may take several blocks
    Listed = 1u << 1,        // in its owner's list, which its destructor then takes it out of
};
NN_UTIL_ENUM_FLAGS(MemoryPoolHeapGroupFlag)

/// The heap pools of one heap (0x90 bytes, a sead::IDisposer: the heap's end destroys it), which gpu_pool_create carves
/// blocks from
class MemoryPoolHeapGroup {
public:
    using Flag = MemoryPoolHeapGroupFlag;

    /// The group of the heap, listed among its disposers, with no pool (inlined in gpu_pool_group_lock)
    void Construct(sead::Heap* pHeap);
    /// Its pools finalized and destroyed, not freed, and itself out of its owner's list and of its heap's disposers
    GUEST_REPLACE(gpu_pool_group_destruct) void Destruct();
    bool IsEmpty() const { return m_Pools.empty(); }
    void SetListed(bool isListed) { m_Flags = nn::util::WithFlags(m_Flags, Flag::Listed, isListed); }

    /// The heap whose pools it holds (an engine::HeapHeader: its lock taken when Flag_Locked)
    sead::Heap* GetHeap() const { return m_pHeap; }
    /// The group's mutex taken when its heap's lock is enabled: the mutex, else null
    nn::os::MutexType* LockIfEnabled();
    /// Given back when the heap's lock is enabled
    void UnlockIfEnabled();

    /// The block's range given back to its heap pool (gpu_pool_group_block_free): the pool unlinked, finalized and
    /// freed when it holds no block any more. Whether that left the group without a pool
    GUEST_REPLACE(gpu_pool_group_block_free) bool FreeBlock(GPUMemBlockBase& block);
    /// A block of the request's pool (gpu_pool_create), under the group's lock when the heap's is enabled: where the
    /// group and the request let it share and the flags do not forbid it, the pool of the request's NVN flags with room
    /// that has the fewest free units left; else a new pool of the size (at least the minimum, in pages) over storage of
    /// the heap, of one block, bumped blocks or a range heap's blocks (MemoryPoolHeap), added to the group's lists. With
    /// MemoryPoolCreateFlag::TrackPeak the group's most used bytes kept. Its low bit: whether the block got memory
    GUEST_REPLACE(gpu_pool_create) u32 CreateBlock(GPUMemBlockBase& block, u64 poolSize, s32 poolAlignment, u64 size,
                                                   s32 alignment, u64 minPoolSize, const MemoryPoolRequest& request,
                                                   const char* pName, MemoryPoolCreateFlag flags);

private:
    /// The bytes its pools give out, kept in m_PeakUsed when more
    void TrackPeak();

    const void* m_pVirtuals;       // +0x00
    sead::Heap* m_pHeap;           // +0x08
    u8 reserved10[0x10];
    Flag m_Flags;                  // +0x20
    u8 reserved24[4];
    sead::OffsetList<MemoryPoolHeap> m_Pools;          // +0x28: every pool (node +0x158)
    sead::OffsetList<MemoryPoolHeap> m_PoolsWithRoom;  // +0x40: the pools a block may still go in (node +0x168)
    nn::os::MutexType m_Mutex;     // +0x58
    u64 m_PeakUsed;                // +0x78: the most bytes its pools gave out (MemoryPoolCreateFlag::TrackPeak)
    u8 reserved80[0x10];

    friend struct GPUMemLayoutAssert;
};

/// The heap pools' owner's flags (bits 2 to 4 beyond these: gpu_pool_create's flags 2, 4 and 8)
enum class MemoryPoolHeapMgrFlag : u8 {
    None = 0,
    OwnPools = 1u << 0,   // a block takes a pool of its own, made over memory of the block's heap right after the block's
    Shares = 1u << 1,     // a block may share a heap pool (the request's shares)
};
NN_UTIL_ENUM_FLAGS(MemoryPoolHeapMgrFlag)

/// The gsys GPU heap's pools' owner (s_pMemoryPoolHeapMgr): the pool groups by heap (gpu_pool_group_lock finds them),
/// how its blocks take pools, and a count of the pools made, each pool's serial
struct MemoryPoolHeapMgr {
    using Flag = MemoryPoolHeapMgrFlag;
    /// Its flags' bits 2 to 4 are gpu_pool_create's flags 2, 4 and 8: shifted down by PoolFlagsShift, then masked
    static constexpr u8 PoolFlagsShift = 1;
    static constexpr MemoryPoolCreateFlag PoolFlagsOfMgr = static_cast<MemoryPoolCreateFlag>(0xeu);

    /// The block memory of the size (the request's alignment and attributes, ubo_heap_block_alloc): with Flag::OwnPools
    /// a pool of its own after the block's memory in the heap, else a block of a pool of the heap's group
    /// (gpu_pool_create, which takes the name, the minimum pool size or else the owner's, and the pool flags beyond the
    /// owner's bits). Whether the block got memory
    GUEST_REPLACE(ubo_heap_block_alloc) bool AllocBlock(GPUMemBlockBase& block, sead::Heap* pHeap, u64 size, s32 alignment,
                                                        u32 attributes, u64 minPoolSize, const char* pName, MemoryPoolCreateFlag poolFlags);
    /// The heap's group, found by its heap in the sorted list or made and added, locked when the heap's lock is enabled
    /// (gpu_pool_group_lock; the owner's own lock +0x08 held meanwhile)
    GUEST_REPLACE(gpu_pool_group_lock) MemoryPoolHeapGroup* LockGroup(sead::Heap* pHeap);
    /// The heap's group taken out of the list and destroyed when it has no pool left (gpu_pool_group_remove_empty);
    /// whether it was
    GUEST_REPLACE(gpu_pool_group_remove_empty) bool RemoveEmptyGroup(sead::Heap* pHeap);
    /// A group that goes with its heap taken out of the list, under the owner's lock (inlined or f_834bd600)
    void RemoveGroup(const MemoryPoolHeapGroup& group);

private:
    /// The place of the heap's group in the list (sorted by the heaps' addresses), or -1
    s32 FindGroup(const sead::Heap* pHeap) const;
    void EraseGroup(s32 index);

public:

    const void* pVirtuals;                          // +0x00: the image's
    nn::os::MutexType mutex;                        // +0x08
    sead::PtrArray<MemoryPoolHeapGroup> groups;     // +0x28: sorted by their heaps' addresses
    u64 minPoolSize;  // +0x38: a new heap pool's least size where the block gives none
    Flag flags;       // +0x40
    u8 reserved41[3];
    u32 logFlags;     // +0x44: (what a log of the pools was for: the game only ends the filters' text by them)
    u32 poolSerial;   // +0x48
    u8 reserved4c[4];
    sead::FixedSafeString<0x20> logFilters[2];      // +0x50
};
static_assert(NN_OFFSETOF(MemoryPoolHeapMgr, groups) == 0x28);
static_assert(NN_OFFSETOF(MemoryPoolHeapMgr, logFilters) == 0x50);
static_assert(sizeof(MemoryPoolHeapMgr) == 0xb0);
static_assert(NN_OFFSETOF(MemoryPoolHeapMgr, minPoolSize) == 0x38);
static_assert(NN_OFFSETOF(MemoryPoolHeapMgr, flags) == 0x40);
static_assert(NN_OFFSETOF(MemoryPoolHeapMgr, poolSerial) == 0x48);
__attribute__((weak)) extern MemoryPoolHeapMgr* s_pMemoryPoolHeapMgr;

/// nvnMemoryPoolFlushMappedRange on the pool's mapping (the host's memory is coherent: a no-op unless a test supplies one)
void FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size);
/// The CPU's cache of the pool's range written back, to whole cache lines, where the pool is CPU-cached (its NVN flags
/// asked), as agl's blocks and textures flush a range they wrote
void FlushCpuCache(MemoryPool* pPool, u64 offset, u64 size);
/// The same made stale: what the CPU reads next comes from the memory
void InvalidateCpuCache(MemoryPool* pPool, u64 offset, u64 size);
/// nvnMemoryPoolInvalidateMappedRange (a no-op as well)
void InvalidateMappedRange(MemoryPool* pPool, s64 offset, s64 size);

/// A heap pool's flags
enum class MemoryPoolHeapFlag : u32 {
    None = 0,
    NoBlockSize = 1u << 0,        // made for blocks of no size
    /// The empty functions of the storage (gpu_pool_storage_attach, gpu_pool_storage_detach) skipped: gpu_pool_create's
    /// pools all have it, so those are never called
    SkipStorageCalls = 1u << 1,
    HasRoom = 1u << 2,            // a block may still go in (in the group's m_PoolsWithRoom)
    NotShared = 1u << 3,          // made for a block that could not share
};
NN_UTIL_ENUM_FLAGS(MemoryPoolHeapFlag)

/// A heap pool: storage blocks are carved from, the MemoryPool over it. gpu_pool_create makes it of one of three
/// classes: for one block (vt_gpu_pool_heap, 0x180 bytes), for blocks bumped from its start (vt_gpu_pool_heap_fixed,
/// MemoryPoolHeapFixed: where the heap cannot give a block's memory back alone) or for blocks of a range heap of its
/// own (vt_gpu_pool_heap_ranged, MemoryPoolHeapRanged).
class GUEST_CLASS(vt_gpu_pool_heap, vt_gpu_pool_heap_fixed, vt_gpu_pool_heap_ranged) MemoryPoolHeap {
public:
    using Flag = MemoryPoolHeapFlag;

    /// A block's memory (the alignment's magnitude); Flag::HasRoom kept as what is left allows
    GUEST_VIRTUAL(0x0) void* Alloc(u64 size, u32 alignment);
    /// Whether a block of the size fits (the ranged class's gpu_pool_ranged_can_alloc, which gpu_pool_create inlines,
    /// keeps the largest block and the free units of the alignment it was last asked)
    GUEST_VIRTUAL(0x8) bool CanAlloc(u64 size, u32 alignment);
    /// A block of its taken back (its node and its range); whether it holds none any more and may go
    GUEST_VIRTUAL(0x10) bool FreeBlock(GPUMemBlockBase& block);
    /// The bytes it has left
    GUEST_VIRTUAL(0x18) u64 GetFreeSize();
    /// What gpu_pool_create picks the fullest pool by (the ranged class's gpu_pool_ranged_free_units: the largest
    /// block's records' worth; the others' 0)
    GUEST_VIRTUAL(0x20) u64 GetFreeUnits();

    /// The destructor of its class (its memory is the caller's to free)
    GUEST_VIRTUAL(0x48) void Destruct();

    /// Its blocks cleared (gpu_mem_block_clear) and the list emptied, its NVN pool finalized when made, and its storage
    /// given back to the group's heap (gpu_pool_heap_finalize)
    GUEST_REPLACE(gpu_pool_heap_finalize) void Finalize();

    void* GetStorage() const { return m_pStorage; }
    u64 GetSize() const { return m_Size; }
    MemoryPool& GetMemoryPool() { return m_MemoryPool; }
    MemoryPoolHeapFlag GetFlags() const { return m_Flags; }
    /// The group that made it (gpu_pool_create)
    MemoryPoolHeapGroup* GetGroup() const { return m_pGroup; }
    /// The block linked at the end of its list (f_834bbc80)
    void LinkBlock(GPUMemBlockBase& block);

protected:
    friend class MemoryPoolHeapGroup;

    /// The fields gpu_pool_create gives each new pool, vt_gpu_pool_heap's table and the MemoryPool made over the storage
    void Make(MemoryPoolHeapGroup* pGroup, void* pStorage, u64 size, u64 blockSize, const MemoryPoolRequest& request);

    const void* m_pVirtuals = nullptr;   // +0x00
    Flag m_Flags = Flag::None;           // +0x08
    u32 reserved0c = 0;
    MemoryPoolHeapGroup* m_pGroup = nullptr;    // +0x10: the group that made it
    void* m_pStorage = nullptr;          // +0x18
    sead::OffsetList<GPUMemBlockBase> m_Blocks{};   // +0x20: its blocks (count +0x30, node offset +0x34 = 0x20)
    u64 m_Size = 0;                      // +0x38
    MemoryPool m_MemoryPool;             // +0x40
    sead::ListNode m_GroupNode{};        // +0x158: in the group's m_Pools
    sead::ListNode m_RoomNode{};         // +0x168: in the group's m_PoolsWithRoom
    const char* m_pName = nullptr;       // +0x178

    friend struct GPUMemLayoutAssert;
};

/// vt_gpu_pool_heap_fixed's pool: blocks bumped from the start of its range (0x190 bytes)
class MemoryPoolHeapFixed : public MemoryPoolHeap {
    friend class MemoryPoolHeapGroup;
    friend struct GPUMemLayoutAssert;

    u64 m_Used = 0;           // +0x180: the bytes given out
    u32 m_AllocCount = 0;     // +0x188
    u32 reserved18c = 0;
};

/// A ranged heap pool's heap of offsets in its range (a sead heap of the game's class vt_gpu_pool_range_heap,
/// gpu_pool_range_heap_construct, from offset 0x100000, a record of 0x20 bytes for each block after its 0xe0 bytes)
class GUEST_CLASS(vt_gpu_pool_range_heap) PoolRangeHeap {
public:
    /// sead's getMaxAllocatableSize: the largest block one allocation at the alignment could get
    GUEST_VIRTUAL(0x90) u64 GetMaxAllocatableSize(s32 alignment);
    /// Its records (+0xd8): as many blocks as it can hold
    u32 GetRecordCount() const { return *reinterpret_cast<const u32*>(reinterpret_cast<const u8*>(this) + 0xd8); }

    static constexpr u64 HeaderSize = 0xe0;
    static constexpr u64 RecordSize = 0x20;
    /// Its offsets start here (so that 0 is no block)
    static constexpr u64 Start = 0x100000;
};
/// The range heap made in place (gpu_pool_range_heap_construct): (name, place, its bytes with the records, the first
/// offset, the range's size, whether its lock is enabled, the heap it belongs to)
GUEST_CALL(gpu_pool_range_heap_construct) PoolRangeHeap* ConstructPoolRangeHeap(const char* const* ppName, void* pPlace,
                                                                               u64 size, u64 start, u64 rangeSize,
                                                                               bool enableLock, void* pParent);

/// vt_gpu_pool_heap_ranged's pool: blocks of its range heap, made after it (0x198 bytes and the range heap's)
class MemoryPoolHeapRanged : public MemoryPoolHeap {
    friend class MemoryPoolHeapGroup;
    friend struct GPUMemLayoutAssert;

    PoolRangeHeap* m_pRanges = nullptr;   // +0x180: its range heap (+0x198)
    u32 m_MaxAllocatable = 0;             // +0x188: the largest block at m_Alignment
    u32 m_FreeUnits = 0;                  // +0x18c: m_MaxAllocatable in the range heap's records
    s32 m_Alignment = 0;                  // +0x190: the alignment those were found for (-1: none)
    u32 reserved194 = 0;
};

}  // namespace agl::detail

namespace agl {

struct GPUMemBlockDesc;
struct GPUMemAddress;

/// A GPU memory block's flags
enum class GPUMemBlockFlag : u8 {
    None = 0,
    PoolInPlace = 1u << 0,      // its pool lies in the caller's memory (agl_memory_pool_create)
    OwnsPool = 1u << 1,         // its pool is its own, given back with it
    /// Free gives back only the pool it owns and clears it: the memory is not its own to give back (cleared with the
    /// block's pool; who sets it was not found)
    MemoryNotOwned = 1u << 2,
    HasPool = 1u << 3,
};
NN_UTIL_ENUM_FLAGS(GPUMemBlockFlag)

/// A block of GPU memory: its CPU address and the pool it lies in.
class GPUMemBlockBase {
public:
    GPUMemBlockBase() = default;
    explicit GPUMemBlockBase(void* pHeap) : m_pHeap(pHeap) {}
    virtual ~GPUMemBlockBase() = default;

    /// Made in place as the engine makes a block it allocated: the class's table (an image address), the heap, no
    /// memory, pool, list, size, kind or flags (the byte after the flags left as it was)
    void Construct(const void* pVirtuals, void* pHeap);

    void* GetMemory() const { return m_pMemory; }
    detail::MemoryPool* GetMemoryPool() const { return m_pMemoryPool; }
    u64 GetSize() const { return m_Size; }
    /// The block's offset in its pool: from the heap's storage, 0 for a pool of its own.
    u64 GetMemoryPoolOffset() const;
    /// The heap's block list node (f_834bbc80 links a block at the list's head): the next and previous nodes
    void* GetListNext() const { return m_pListNext; }
    void* GetListPrev() const { return m_pListPrev; }
    using Flag = GPUMemBlockFlag;
    Flag GetFlags() const { return m_Flags; }
    /// The heap it was made for
    void* GetHeap() const { return m_pHeap; }
    u16 GetKind() const { return m_Kind; }
    void SetKind(u16 kind) { m_Kind = kind; }

    /// The block's memory, its size and its pool (f_834bbc80): with a pool, Flag::HasPool, the pool's range flushed and the
    /// block linked at the head of the pool's heap's list
    GUEST_REPLACE(gpu_mem_block_set_up) void SetUp(void* pMemory, u64 size, detail::MemoryPool* pMemoryPool);
    /// No memory, pool or kind, and of the flags only the ones beyond the pool's (as the game ends a block's memory)
    void Clear() {
        m_Size = 0;
        m_pMemory = nullptr;
        m_pMemoryPool = nullptr;
        m_Kind = 0;
        m_Flags = m_Flags & ~(Flag::PoolInPlace | Flag::MemoryNotOwned | Flag::HasPool);
    }
    /// The fields SetUp sets for a block of a mirrored pool (MemoryPool::InitializeMapped: no NVN pool to flush, no heap)
    void SetUpMapped(void* pMemory, u64 size, detail::MemoryPool* pMemoryPool) {
        m_Size = size;
        m_pMemory = pMemory;
        m_pMemoryPool = pMemoryPool;
        if (pMemoryPool != nullptr) m_Flags = m_Flags | Flag::HasPool;
    }
    /// The pool the block owns (Flag::OwnsPool) finalized and given back (f_80f6cbb0)
    GUEST_REPLACE(gpu_mem_block_own_pool_free) void FreeOwnPool();
    /// The pool it owns given back and the block cleared (gpu_mem_block_clear: a heap pool's blocks at its end)
    GUEST_REPLACE(gpu_mem_block_clear) void Reset();
    /// A virtual pool of the size over the physical block's start (dta_virtual_pool_create, agl's DynamicTextureAllocator's
    /// pool record): the block's memory the physical block's, a pool of its own (Flag::OwnsPool) from the heap (null: the
    /// thread's), its flags from the attributes, the physical pool mapped into it in the storage class. Nothing for size 0
    GUEST_REPLACE(dta_virtual_pool_create) void CreateVirtualPool(u64 size, void* pHeap, u32 attributes,
                                                                  const GPUMemAddress& physical, u32 storageClass);
    /// The block's memory given back (gpu_mem_block_free): a block of a heap pool's range to its pool's group, else its
    /// pool's NVN pool finalized and the memory deleted unless it lies in the caller's place or the block's own pool;
    /// the pool it owns given back too, then the block cleared. With Flag::MemoryNotOwned only its own pool and the clearing
    GUEST_REPLACE(gpu_mem_block_free) void Free();
    /// Free when the block has memory or is linked in a heap's list (gfx_memory_pool_finalize_b)
    GUEST_REPLACE(gfx_memory_pool_finalize_b) void Release();
    /// The block's end (agl_memory_pool_destruct, agl::GPUMemBlockBase's destructor): the class's virtuals stored, the
    /// block released and the pool it owns given back. The derived classes' destructors are the same code (their own
    /// table's store dropped): vt_gpu_mem_block's (gpu_mem_block_destruct) and the occlusion queries' report block's
    /// (occlusion_query_memory_destruct)
    GUEST_REPLACE(agl_memory_pool_destruct) GUEST_REPLACE(gpu_mem_block_destruct)
    GUEST_REPLACE(occlusion_query_memory_destruct) void Destruct();
    /// The nn::gfx view of its pool (agl_memory_pool_bind_context): the NVN pool, and the memory of the pool's heap or the
    /// block's
    void AttachPoolTo(nn::gfx::MemoryPool& view) const;
    /// The pool it owns finalized when made and its object given back, the block's fields left as they are
    /// (FreeOwnPool's work, which a deleting destructor ends with before the object goes)
    void DeleteOwnPool();
    /// Memory for copies times the request's size (ubo_object_block_alloc): the pool it owned given back and the block
    /// cleared, then with a size a block of the GPU heap's owner (MemoryPoolHeapMgr::AllocBlock) on the request's heap or
    /// the thread's, the request's kind taken when it got one. Whether it got memory (true for size 0). (The copies a whole
    /// register: the game multiplies all of x2)
    GUEST_REPLACE(ubo_object_block_alloc) bool Allocate(const GPUMemBlockDesc& desc, s64 copies);
    /// A pool of the block's own in place (agl_memory_pool_create): the pool it owned given back, the block cleared, and
    /// with a size its memory and a pool over it at the place (the next multiple of 8), its flags from the attributes
    void CreateOwnPool(u64 size, u8* pMemory, u8* pPoolPlace, u32 attributes, const nn::gfx::PoolMaker& maker);
    /// The game's own calls: agl's pools are both the CPU's and the GPU's
    GUEST_REPLACE(agl_memory_pool_create) void CreateOwnPool(u64 size, void* pMemory, void* pPoolPlace, u32 attributes) {
        CreateOwnPool(size, static_cast<u8*>(pMemory), static_cast<u8*>(pPoolPlace), attributes,
                      {nn::gfx::PoolRole::Shared, "agl_memory_pool_create"});
    }

private:
    void* m_pMemory = nullptr;                    // +0x08
    detail::MemoryPool* m_pMemoryPool = nullptr;  // +0x10
    void* m_pHeap = nullptr;                      // +0x18
    void* m_pListNext = nullptr;                  // +0x20: the heap's block list: the next node
    void* m_pListPrev = nullptr;                  // +0x28: the previous node (the list's head for the first)
    u64 m_Size = 0;                               // +0x30
    u16 m_Kind = 0;                               // +0x38
    Flag m_Flags = Flag::None;                    // +0x3a

    friend struct detail::GPUMemLayoutAssert;
};

/// A resource heap memory's flags
enum class ResourceHeapMemoryFlag : u8 {
    None = 0,
    PoolMade = 1u << 0,   // the pool is made (cleared with it)
    NoPool = 1u << 1,     // the block got no pool
};
NN_UTIL_ENUM_FLAGS(ResourceHeapMemoryFlag)

/// The memory of a pair of compactible heaps over one pool of its own (f_80f6d830 makes it: the terrain's "Terrain GPU
/// Res" and "Terrain Host Res" heaps): its range, an nn::gfx view of its agl pool, the block and the pool's place
struct ResourceHeapMemory {
    /// The block's own pool over the range (CPU-cached), an nn::gfx view of it, and Flag::PoolMade (agl_res_memory_pool_create;
    /// the pool's role Host: never bound, docs/direct/pool-claims.md)
    GUEST_REPLACE(agl_res_memory_pool_create) void CreatePool();

    using Flag = ResourceHeapMemoryFlag;

    u64 start = 0;                     // +0x000: the range's first byte
    u64 size = 0;                      // +0x008
    nn::gfx::MemoryPool gfxPool;       // +0x010
    GPUMemBlockBase block;             // +0x130: the game's (agl_memory_pool_construct)
    u8 poolPlace[0x120] = {};          // +0x170: its pool's place (a detail::MemoryPool), zeroed before
    Flag flags = Flag::None;           // +0x290
};
static_assert(NN_OFFSETOF(ResourceHeapMemory, gfxPool) == 0x10);
static_assert(NN_OFFSETOF(ResourceHeapMemory, block) == 0x130);
static_assert(NN_OFFSETOF(ResourceHeapMemory, flags) == 0x290);

/// A block as the engine makes it in place (Construct with engine::pGpuMemBlockVirtuals, vt_gpu_mem_block's table); its
/// destructor is GPUMemBlockBase::Destruct
struct GUEST_CLASS(vt_gpu_mem_block) GameGPUMemBlock : GPUMemBlockBase {
    /// One made in the heap (null: the thread's), without memory
    static GameGPUMemBlock* New(void* pHeap);
    /// The deleting destructor (gpu_mem_block_delete): GPUMemBlockBase's end (its table stored), the pool it owns deleted
    /// without the block's fields cleared, then the object's 0x40 bytes freed
    GUEST_REPLACE(gpu_mem_block_delete) void Delete();
};

/// A request for a block's memory
struct GPUMemBlockDesc {
    u64 size = 0;                // +0x00
    void* pHeap = nullptr;       // +0x08: null: the thread's current heap
    u32 alignment = 0;           // +0x10
    u32 kind = 0;                // +0x14: the block's kind, and the attributes its pool's flags come from
    u64 minPoolSize = 0;         // +0x18: a new heap pool's least size (0: the heap manager's)
    const char* pName = nullptr; // +0x20
    u64 poolFlags = 0;           // +0x28: a detail::MemoryPoolCreateFlag in its low word; only Private counts
};
static_assert(NN_OFFSETOF(GPUMemBlockDesc, pName) == 0x20);

namespace detail {
/// Memory of the heap (null: the thread's current heap) as sead's allocation does it, inlined where the engine
/// allocates: the game's aligned_alloc before the heap manager is made; null when there is no heap or it is full
/// (agl_UniformBlockAlloc.cpp)
void* AllocHeapMemory(void* pHeap, u64 size, s32 alignment);
}  // namespace detail

/// GPUMemBlockBase::Allocate, then the block takes the request's kind, memory or none (ubo_object_block_alloc_b)
GUEST_REPLACE(ubo_object_block_alloc_b) void AllocGPUMemBlockOfKind(GPUMemBlockBase& block, const GPUMemBlockDesc& desc,
                                                                 s32 copies);

/// A place in GPU memory: the pool with the offset in it, and the block it was taken as. Copied member by member, as
/// the game copies it (dta_alloc_b, texture_sampler_show_default): the four bytes after poolSerial are left as they were
struct GPUMemAddress {
    u64 offset = 0;                              // +0x00: in the pool
    u32 poolSerial = 0;                          // +0x08
    detail::MemoryPool* pPool = nullptr;         // +0x10
    const GPUMemBlockBase* pBlock = nullptr;     // +0x18: the range's owner

    GPUMemAddress() = default;
    /// The block's place (without a pool: offset 0, serial 0)
    explicit GPUMemAddress(const GPUMemBlockBase& block);
    GPUMemAddress(u64 newOffset, u32 newPoolSerial, detail::MemoryPool* pNewPool, const GPUMemBlockBase* pNewBlock)
        : offset(newOffset), poolSerial(newPoolSerial), pPool(pNewPool), pBlock(pNewBlock) {}
    GPUMemAddress(const GPUMemAddress& other)
        : offset(other.offset), poolSerial(other.poolSerial), pPool(other.pPool), pBlock(other.pBlock) {}
    GPUMemAddress& operator=(const GPUMemAddress& other) {
        offset = other.offset;
        poolSerial = other.poolSerial;
        pPool = other.pPool;
        pBlock = other.pBlock;
        return *this;
    }

    /// The CPU's cache of the size bytes from the place written back, where its pool is CPU-cached
    GUEST_REPLACE(agl_span_flush) void FlushCpuCache(u64 size) const;
    /// The same made stale: what the CPU reads next comes from the memory
    GUEST_REPLACE(agl_span_invalidate) void InvalidateCpuCache(u64 size) const;
};
static_assert(sizeof(GPUMemAddress) == 0x20);
static_assert(NN_OFFSETOF(GPUMemAddress, pPool) == 0x10);

/// A new block object of the request's heap (null: the thread's) with memory for one copy, and its place. Without
/// memory the block stays, of the request's kind, its place without a pool
GUEST_REPLACE(gpu_mem_block_new) GPUMemAddress NewGPUMemBlock(const GPUMemBlockDesc& desc);
/// The same for a texture's storage: without memory the block goes again, and so does the place's
GUEST_REPLACE(texdata_block_alloc) GPUMemAddress NewTextureBlock(const GPUMemBlockDesc& desc);

inline u64 GPUMemBlockBase::GetMemoryPoolOffset() const {
    const detail::MemoryPoolHeap* pHeap = m_pMemoryPool != nullptr ? m_pMemoryPool->GetHeap() : nullptr;
    if (pHeap == nullptr) return 0;
    return static_cast<u64>(static_cast<const u8*>(m_pMemory) - static_cast<const u8*>(pHeap->GetStorage()));
}

/// The place of an offset in a block (ubo_block_span, inlined where the engine inlines it): the block's offset in its
/// pool plus the offset, the pool's serial (none: 0), the pool and the block
inline GPUMemAddress GetGPUMemAddress(const GPUMemBlockBase& block, u64 offset) {
    detail::MemoryPool* const pPool = block.GetMemoryPool();
    return GPUMemAddress(block.GetMemoryPoolOffset() + offset, pPool != nullptr ? pPool->GetSerial() : 0u, pPool, &block);
}

}  // namespace agl

namespace agl::detail {

struct GPUMemLayoutAssert {
    static_assert(sizeof(MemoryPool) == 0x118);
    static_assert(NN_OFFSETOF(MemoryPool, m_pCpuAddress) == 0x100);
    static_assert(NN_OFFSETOF(MemoryPool, m_Flags) == 0x108);
    static_assert(NN_OFFSETOF(MemoryPool, m_pHeap) == 0x110);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_Flags) == 0x08);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_pStorage) == 0x18);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_Blocks) == 0x20);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_GroupNode) == 0x158);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_RoomNode) == 0x168);
    static_assert(NN_OFFSETOF(MemoryPoolHeapFixed, m_Used) == 0x180);
    static_assert(sizeof(MemoryPoolHeapFixed) == 0x190);
    static_assert(NN_OFFSETOF(MemoryPoolHeapRanged, m_pRanges) == 0x180);
    static_assert(NN_OFFSETOF(MemoryPoolHeapRanged, m_Alignment) == 0x190);
    static_assert(sizeof(MemoryPoolHeapRanged) == 0x198);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_Size) == 0x38);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_MemoryPool) == 0x40);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_pName) == 0x178);
    static_assert(sizeof(MemoryPoolHeap) == 0x180);
    static_assert(NN_OFFSETOF(GPUMemBlockBase, m_pMemory) == 0x08);
    static_assert(NN_OFFSETOF(GPUMemBlockBase, m_pMemoryPool) == 0x10);
    static_assert(NN_OFFSETOF(GPUMemBlockBase, m_pListNext) == 0x20);
    static_assert(NN_OFFSETOF(GPUMemBlockBase, m_Size) == 0x30);
    static_assert(NN_OFFSETOF(GPUMemBlockBase, m_Flags) == 0x3a);
    static_assert(NN_OFFSETOF(MemoryPoolHeapGroup, m_pHeap) == 0x08);
    static_assert(NN_OFFSETOF(MemoryPoolHeapGroup, m_Flags) == 0x20);
    static_assert(NN_OFFSETOF(MemoryPoolHeapGroup, m_Pools) == 0x28);
    static_assert(NN_OFFSETOF(MemoryPoolHeapGroup, m_PoolsWithRoom) == 0x40);
    static_assert(NN_OFFSETOF(MemoryPoolHeapGroup, m_Mutex) == 0x58);
    static_assert(NN_OFFSETOF(MemoryPoolHeapGroup, m_PeakUsed) == 0x78);
    static_assert(sizeof(MemoryPoolHeapGroup) == 0x90);
};

}  // namespace agl::detail
