#pragma once

#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "sead/sead_SafeString.h"

// agl's GPU memory: an NVN memory pool with its CPU mapping (MemoryPool), the heap pools gsys allocates from
// (MemoryPoolHeap, made by gpu_pool_create), and a block of such a pool (GPUMemBlockBase), as OoT's code lays them out:
//  - f_834be840 initializes a MemoryPool: nvnMemoryPoolInitialize on +0x00, the nvnMemoryPoolMap pointer to +0x100,
//    the NVN flags | 0x80000000 to +0x108, a serial to +0x10c;
//  - gpu_pool_create makes a MemoryPoolHeap: its storage +0x18, block list +0x20 (node offset +0x34 = 0x20), size
//    +0x38, its MemoryPool at +0x40 (whose owner +0x110 is the heap), a name at +0x178;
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
constexpr u32 MemoryAttribute_Compressible = 1u << 2;
constexpr u32 MemoryAttribute_CpuCached = 1u << 3;
constexpr u32 MemoryAttribute_Physical = 1u << 8;
/// The NVN flags of a pool for a block's attributes, as agl_memory_pool_create and ubo_heap_block_alloc compute them
/// (agl_GPUMemBlock.cpp)
u32 MemoryPoolFlagsOf(u32 attributes);

/// An NVN memory pool and its CPU mapping.
class MemoryPool {
public:
    void* GetNvnMemoryPool() { return m_NvnMemoryPool; }
    /// Whether the NVN pool object was made (a mirror of a pool has none)
    bool HasNvnMemoryPool() const {
        for (const u8 byte : m_NvnMemoryPool) {
            if (byte != 0) return true;
        }
        return false;
    }
    void* GetCpuAddress() const { return m_pCpuAddress; }
    /// nn::gfx::MemoryPoolProperty the pool was made with
    u32 GetNvnFlags() const { return m_Flags & 0x0fffffffu; }
    bool IsInitialized() const { return (m_Flags & Flag_Initialized) != 0; }
    /// the global counter's value when the pool was made
    u32 GetSerial() const { return m_Serial; }
    MemoryPoolHeap* GetHeap() const { return m_pHeap; }

    /// Makes the NVN pool over the storage (f_834be840): the builder's defaults, the device, the request's NVN flags (their
    /// low 28 bits) and the storage; the pool initialized and mapped, the flags with Flag_Initialized, the next serial
    GUEST_REPLACE(agl_memory_pool_init) void Initialize(void* pStorage, u64 size, const MemoryPoolRequest& request);
    /// The same with the builder's flags and the flags kept given apart (agl_GPUMemBlock.cpp)
    void Make(void* pStorage, u64 size, u32 builderFlags, u32 flags);
    /// The fields after the NVN pool cleared, as agl_memory_pool_create clears them before it makes the pool
    void Reset() {
        m_pCpuAddress = nullptr;
        m_Flags = 0;
        m_Serial = 0;
        m_pHeap = nullptr;
    }
    /// Its NVN pool finalized, the serial and Flag_Initialized cleared (the pool's end, inlined in the game)
    void Finalize();

    /// The state f_834be840 leaves for a pool that is already mapped (a mirror of a pool made elsewhere): the CPU
    /// mapping, the NVN flags with Flag_Initialized, no heap. (The NVN pool object itself is not made.)
    void InitializeMapped(void* pCpuAddress, u32 nvnFlags) {
        m_pCpuAddress = pCpuAddress;
        m_Flags = nvnFlags | Flag_Initialized;
        m_pHeap = nullptr;
    }

    static constexpr u32 Flag_Initialized = 0x80000000u;

private:
    u8 m_NvnMemoryPool[0x100] = {};    // +0x000: the NVNmemoryPool
    void* m_pCpuAddress = nullptr;     // +0x100: nvnMemoryPoolMap
    u32 m_Flags = 0;                   // +0x108: the NVN flags | Flag_Initialized
    u32 m_Serial = 0;                  // +0x10c: a global counter at creation
    MemoryPoolHeap* m_pHeap = nullptr; // +0x110: the heap pool holding it, or null

    friend struct GPUMemLayoutAssert;
};
static_assert(sizeof(MemoryPool) == 0x118);

/// The heap pools of one heap (0x90 bytes, gpu_pool_group_lock makes it), which gpu_pool_create carves blocks from
class MemoryPoolHeapGroup {
public:
    /// The heap whose pools it holds (an engine::HeapHeader: its lock taken when Flag_Locked)
    void* GetHeap() const { return m_pHeap; }
    /// Taken while the heap's is (gpu_pool_group_lock takes it)
    nn::os::MutexType* GetMutex() { return &m_Mutex; }

    /// A block of the request's pool (gpu_pool_create): carved from one of the group's pools of the request's flags
    /// when the request and the flags let it share one, else from a new pool; the pool size and alignment are the
    /// block's rounded to pages, the name stored into a new pool (+0x178). Its low bit: whether the block got memory
    /// The block's range given back to its heap pool (gpu_pool_group_block_free): the pool unlinked, finalized and
    /// freed when it holds no block any more. Its low bit: whether the group has no pool left
    GUEST_CALL(gpu_pool_group_block_free) u32 FreeBlock(GPUMemBlockBase& block);
    GUEST_CALL(gpu_pool_create) u32 CreateBlock(GPUMemBlockBase& block, u64 poolSize, s32 poolAlignment, u64 size,
                                                s32 alignment, void* pUnk18, const MemoryPoolRequest& request,
                                                const char* pName, u32 flags);

private:
    u8 m_Vtable[8];                // +0x00
    void* m_pHeap;                 // +0x08
    u8 unk10[0x48];
    nn::os::MutexType m_Mutex;     // +0x58
    u8 unk78[0x18];

    friend struct GPUMemLayoutAssert;
};

/// The gsys GPU heap's pools' owner (s_pMemoryPoolHeapMgr): the pool groups by heap (gpu_pool_group_lock finds them),
/// how its blocks take pools, and a count of the pools made, each pool's serial
struct MemoryPoolHeapMgr {
    /// A block takes a pool of its own, made over memory of the block's heap right after the block's
    static constexpr u8 Flag_OwnPools = 1u << 0;
    /// A block may share a heap pool (the request's shares)
    static constexpr u8 Flag_Shares = 1u << 1;
    /// (bits 2 to 4: gpu_pool_create's flags 2, 4 and 8)
    static constexpr u8 PoolFlagsShift = 1;
    static constexpr u32 PoolFlagsOfMgr = 0xeu;

    /// The block memory of the size (the request's alignment and attributes, ubo_heap_block_alloc): with Flag_OwnPools
    /// a pool of its own after the block's memory in the heap, else a block of a pool of the heap's group
    /// (gpu_pool_create, which takes the name, pUnk18 or else the owner's, and the pool flags beyond the owner's bits).
    /// Whether the block got memory
    GUEST_REPLACE(ubo_heap_block_alloc) bool AllocBlock(GPUMemBlockBase& block, sead::Heap* pHeap, u64 size, s32 alignment,
                                                        u32 attributes, void* pUnk18, const char* pName, u32 poolFlags);
    /// The heap's group, found by its heap in the sorted list or made and added, locked when the heap's lock is enabled
    /// (gpu_pool_group_lock; the owner's own lock +0x08 held meanwhile)
    GUEST_CALL(gpu_pool_group_lock) MemoryPoolHeapGroup* LockGroup(sead::Heap* pHeap);
    /// The heap's group taken out of the list and destroyed when it has no pool left (gpu_pool_group_remove_empty);
    /// whether it was
    GUEST_CALL(gpu_pool_group_remove_empty) u32 RemoveEmptyGroup(void* pHeap);

    u8 unk0[0x38];
    void* pUnk38;     // +0x38: a block's pUnk18 where it gives none
    u8 flags;         // +0x40: Flag_*
    u8 unk41[7];
    u32 poolSerial;   // +0x48
};
static_assert(NN_OFFSETOF(MemoryPoolHeapMgr, pUnk38) == 0x38);
static_assert(NN_OFFSETOF(MemoryPoolHeapMgr, flags) == 0x40);
static_assert(NN_OFFSETOF(MemoryPoolHeapMgr, poolSerial) == 0x48);
__attribute__((weak)) extern MemoryPoolHeapMgr* const s_pMemoryPoolHeapMgr;

/// nvnMemoryPoolFlushMappedRange on the pool's mapping (the host's memory is coherent: a no-op unless a test supplies one)
void FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size);
/// The CPU's cache of the pool's range written back, to whole cache lines, where the pool is CPU-cached (its NVN flags
/// asked), as agl's blocks and textures flush a range they wrote
void FlushCpuCache(MemoryPool* pPool, u64 offset, u64 size);
/// The same made stale: what the CPU reads next comes from the memory
void InvalidateCpuCache(MemoryPool* pPool, u64 offset, u64 size);
/// nvnMemoryPoolInvalidateMappedRange (a no-op as well)
void InvalidateMappedRange(MemoryPool* pPool, s64 offset, s64 size);

/// A heap pool: storage blocks are carved from, the MemoryPool over it.
class MemoryPoolHeap {
public:
    virtual ~MemoryPoolHeap() = default;

    void* GetStorage() const { return m_pStorage; }
    u64 GetSize() const { return m_Size; }
    MemoryPool& GetMemoryPool() { return m_MemoryPool; }
    s32 GetBlockCount() const { return m_BlockCount; }
    /// 6, or 7 for a pool made without a block size
    u32 GetKind() const { return m_Kind; }
    /// The group that made it (gpu_pool_create)
    MemoryPoolHeapGroup* GetGroup() const { return m_pGroup; }
    /// The blocks' list (self-linked when empty): its head and tail, and the list node's offset in a GPUMemBlockBase
    void* GetBlockListHead() const { return m_pBlockListHead; }
    void* GetBlockListTail() const { return m_pBlockListTail; }
    u32 GetBlockNodeOffset() const { return m_BlockNodeOffset; }
    /// +0x158..+0x170, which gpu_pool_create zeroes (their readers are not found yet)
    u64 GetUnk158() const { return m_Unk158; }
    u64 GetUnk160() const { return m_Unk160; }
    u64 GetUnk168() const { return m_Unk168; }
    u64 GetUnk170() const { return m_Unk170; }
    const sead::SafeString& GetName() const { return m_Name; }
    /// The block linked at the head of the heap's list (f_834bbc80)
    void LinkBlock(GPUMemBlockBase& block);

private:
    u32 m_Kind = 0;                   // +0x08: 6, or 7 for a pool made without a block size
    MemoryPoolHeapGroup* m_pGroup = nullptr;   // +0x10: the group that made it
    void* m_pStorage = nullptr;       // +0x18
    void* m_pBlockListHead = nullptr; // +0x20: the blocks' list (self-linked when empty)
    void* m_pBlockListTail = nullptr; // +0x28
    s32 m_BlockCount = 0;             // +0x30
    u32 m_BlockNodeOffset = 0x20;     // +0x34: the list node's offset in a GPUMemBlockBase
    u64 m_Size = 0;                   // +0x38
    MemoryPool m_MemoryPool;          // +0x40
    u64 m_Unk158 = 0;                 // +0x158
    u64 m_Unk160 = 0;                 // +0x160
    u64 m_Unk168 = 0;                 // +0x168
    u64 m_Unk170 = 0;                 // +0x170
    sead::SafeString m_Name;          // +0x178

    friend struct GPUMemLayoutAssert;
};

}  // namespace agl::detail

namespace agl {

struct GPUMemBlockDesc;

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
    /// The flags: bit 3 set when the block has a pool
    u8 GetFlags() const { return m_Flags; }
    /// The heap it was made for
    void* GetHeap() const { return m_pHeap; }
    u16 GetKind() const { return m_Kind; }
    void SetKind(u16 kind) { m_Kind = kind; }

    /// The block's memory, its size and its pool (f_834bbc80): with a pool, Flag_HasPool, the pool's range flushed and the
    /// block linked at the head of the pool's heap's list
    GUEST_REPLACE(gpu_mem_block_set_up) void SetUp(void* pMemory, u64 size, detail::MemoryPool* pMemoryPool);
    /// No memory, pool or kind, and of the flags only the ones beyond the pool's (as the game ends a block's memory)
    void Clear() {
        m_Size = 0;
        m_pMemory = nullptr;
        m_pMemoryPool = nullptr;
        m_Kind = 0;
        m_Flags &= static_cast<u8>(~(Flag_PoolInPlace | Flag_4 | Flag_HasPool));
    }
    /// The fields SetUp sets for a block of a mirrored pool (MemoryPool::InitializeMapped: no NVN pool to flush, no heap)
    void SetUpMapped(void* pMemory, u64 size, detail::MemoryPool* pMemoryPool) {
        m_Size = size;
        m_pMemory = pMemory;
        m_pMemoryPool = pMemoryPool;
        if (pMemoryPool != nullptr) m_Flags |= Flag_HasPool;
    }
    /// The pool the block owns (Flag_OwnsPool) finalized and given back (f_80f6cbb0)
    GUEST_REPLACE(gpu_mem_block_own_pool_free) void FreeOwnPool();
    /// The block's memory given back (gpu_mem_block_free): a block of a heap pool's range to its pool's group, else its
    /// pool's NVN pool finalized and the memory deleted unless it lies in the caller's place or the block's own pool;
    /// the pool it owns given back too, then the block cleared. With Flag_4 only its own pool and the clearing
    GUEST_REPLACE(gpu_mem_block_free) void Free();
    /// Free when the block has memory or is linked in a heap's list (gfx_memory_pool_finalize_b)
    GUEST_REPLACE(gfx_memory_pool_finalize_b) void Release();
    /// The block's end (agl_memory_pool_destruct, agl::GPUMemBlockBase's destructor): the class's virtuals stored, the
    /// block released and the pool it owns given back
    GUEST_REPLACE(agl_memory_pool_destruct) void Destruct();
    /// Memory for copies times the request's size (ubo_object_block_alloc): the pool it owned given back and the block
    /// cleared, then with a size a block of the GPU heap's owner (MemoryPoolHeapMgr::AllocBlock) on the request's heap or
    /// the thread's, the request's kind taken when it got one. Whether it got memory (true for size 0). (The copies a whole
    /// register: the game multiplies all of x2)
    GUEST_REPLACE(ubo_object_block_alloc) bool Allocate(const GPUMemBlockDesc& desc, s64 copies);
    /// A pool of the block's own in place (agl_memory_pool_create): the pool it owned given back, the block cleared, and
    /// with a size its memory and a pool over it at the place (the next multiple of 8), its flags from the attributes
    GUEST_REPLACE(agl_memory_pool_create) void CreateOwnPool(u64 size, void* pMemory, void* pPoolPlace, u32 attributes);

    static constexpr u8 Flag_PoolInPlace = 1u << 0;   // its pool lies in the caller's memory (agl_memory_pool_create)
    static constexpr u8 Flag_OwnsPool = 1u << 1;      // its pool is its own, given back with it
    static constexpr u8 Flag_4 = 1u << 2;             // (cleared with the block's pool; its meaning not found)
    static constexpr u8 Flag_HasPool = 1u << 3;

private:
    void* m_pMemory = nullptr;                    // +0x08
    detail::MemoryPool* m_pMemoryPool = nullptr;  // +0x10
    void* m_pHeap = nullptr;                      // +0x18
    void* m_pListNext = nullptr;                  // +0x20: the heap's block list: the next node
    void* m_pListPrev = nullptr;                  // +0x28: the previous node (the list's head for the first)
    u64 m_Size = 0;                               // +0x30
    u16 m_Kind = 0;                               // +0x38
    u8 m_Flags = 0;                               // +0x3a: bit 3 set when it has a pool

    friend struct detail::GPUMemLayoutAssert;
};

/// A block as the engine makes it in place (Construct with engine::pGpuMemBlockVirtuals): its table is the game's
struct GUEST_CLASS(vt_gpu_mem_block) GameGPUMemBlock : GPUMemBlockBase {
    /// The deleting destructor: its memory given back, a pool of its own too, and the object freed
    GUEST_VIRTUAL(0x8) void DeleteOfGame();
};

/// A request for a block's memory
struct GPUMemBlockDesc {
    u64 size = 0;                // +0x00
    void* pHeap = nullptr;       // +0x08: null: the thread's current heap
    u32 alignment = 0;           // +0x10
    u32 kind = 0;                // +0x14: the block's kind, and the attributes its pool's flags come from
    u64 unk18 = 0;               // +0x18: the heap pool's pUnk18 (MemoryPoolHeapMgr::AllocBlock)
    const char* pName = nullptr; // +0x20
    u64 unk28 = 0;               // +0x28: its bit 0 the pool flags' bit 0 (the low word read)
};
static_assert(NN_OFFSETOF(GPUMemBlockDesc, pName) == 0x20);

namespace detail {
/// Memory of the heap (null: the thread's current heap) as sead's allocation does it, inlined where the engine
/// allocates: the game's aligned_alloc before the heap manager is made; null when there is no heap or it is full
/// (agl_UniformBlockAlloc.cpp)
void* AllocHeapMemory(void* pHeap, u64 size, s32 alignment);
}  // namespace detail

/// GPUMemBlockBase::Allocate, then the block takes the request's kind (ubo_object_block_alloc_b)
GUEST_CALL(ubo_object_block_alloc_b) void AllocGPUMemBlockOfKind(GPUMemBlockBase& block, const GPUMemBlockDesc& desc,
                                                                 s32 copies);

/// A place in GPU memory: the pool with the offset in it, and the block it was taken as. Copied member by member, as
/// the game copies it (dta_alloc_b, texture_sampler_show_default): the four bytes after poolSerial are left as they were
struct GPUMemAddress {
    u64 offset = 0;                              // +0x00: in the pool
    u32 poolSerial = 0;                          // +0x08
    detail::MemoryPool* pPool = nullptr;         // +0x10
    const GPUMemBlockBase* pBlock = nullptr;     // +0x18: the range's owner

    GPUMemAddress() = default;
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

/// gpu_mem_block_new's result as it writes it (the memory x8 names): a GPUMemAddress's members, the word after the
/// serial left as it was
struct NewGPUMemBlockResult {
    u64 offset;
    u32 poolSerial;
    u32 unk0c;
    detail::MemoryPool* pPool;
    const GPUMemBlockBase* pBlock;
};
static_assert(sizeof(NewGPUMemBlockResult) == sizeof(GPUMemAddress));
/// A new block (gpu_mem_block_new): a block object (0x40 bytes, agl's block class, on the request's heap or the
/// thread's, or heap_aligned_alloc before sead's heap manager is made) given memory for one copy (Allocate) and the
/// request's kind; its pool, offset and serial, and the block
GUEST_CALL(gpu_mem_block_new) NewGPUMemBlockResult NewGPUMemBlockOfGame(const GPUMemBlockDesc& desc);
/// The new block's place (gpu_mem_block_new's, copied member by member as a GPUMemAddress is)
inline GPUMemAddress NewGPUMemBlock(const GPUMemBlockDesc& desc) {
    const NewGPUMemBlockResult result = NewGPUMemBlockOfGame(desc);
    return GPUMemAddress(result.offset, result.poolSerial, result.pPool, result.pBlock);
}

inline u64 GPUMemBlockBase::GetMemoryPoolOffset() const {
    const detail::MemoryPoolHeap* pHeap = m_pMemoryPool != nullptr ? m_pMemoryPool->GetHeap() : nullptr;
    if (pHeap == nullptr) return 0;
    return static_cast<u64>(static_cast<const u8*>(m_pMemory) - static_cast<const u8*>(pHeap->GetStorage()));
}

}  // namespace agl

namespace agl::detail {

struct GPUMemLayoutAssert {
    static_assert(sizeof(MemoryPool) == 0x118);
    static_assert(NN_OFFSETOF(MemoryPool, m_pCpuAddress) == 0x100);
    static_assert(NN_OFFSETOF(MemoryPool, m_Flags) == 0x108);
    static_assert(NN_OFFSETOF(MemoryPool, m_pHeap) == 0x110);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_pStorage) == 0x18);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_BlockNodeOffset) == 0x34);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_Size) == 0x38);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_MemoryPool) == 0x40);
    static_assert(NN_OFFSETOF(MemoryPoolHeap, m_Name) == 0x178);
    static_assert(sizeof(MemoryPoolHeap) == 0x180);
    static_assert(NN_OFFSETOF(GPUMemBlockBase, m_pMemory) == 0x08);
    static_assert(NN_OFFSETOF(GPUMemBlockBase, m_pMemoryPool) == 0x10);
    static_assert(NN_OFFSETOF(GPUMemBlockBase, m_pListNext) == 0x20);
    static_assert(NN_OFFSETOF(GPUMemBlockBase, m_Size) == 0x30);
    static_assert(NN_OFFSETOF(GPUMemBlockBase, m_Flags) == 0x3a);
    static_assert(NN_OFFSETOF(MemoryPoolHeapGroup, m_pHeap) == 0x08);
    static_assert(NN_OFFSETOF(MemoryPoolHeapGroup, m_Mutex) == 0x58);
    static_assert(sizeof(MemoryPoolHeapGroup) == 0x90);
};

}  // namespace agl::detail
