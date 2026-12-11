#pragma once

#include "engine/engine_Boundary.h"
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

namespace agl::detail {

class MemoryPoolHeap;
struct GPUMemLayoutAssert;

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
    /// The heap that made it
    void* GetOwner() const { return m_pOwner; }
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

private:
    u32 m_Kind = 0;                   // +0x08: 6, or 7 for a pool made without a block size
    void* m_pOwner = nullptr;         // +0x10: the heap that made it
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

/// A block of GPU memory: its CPU address and the pool it lies in.
class GPUMemBlockBase {
public:
    GPUMemBlockBase() = default;
    explicit GPUMemBlockBase(void* pHeap) : m_pHeap(pHeap) {}
    virtual ~GPUMemBlockBase() = default;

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

    /// The fields f_834bbc80 sets on a block: its memory, its pool (flag bit 3) and its size. (The heap's block list
    /// link is not made: a block set up here belongs to no heap.)
    void SetUp(void* pMemory, detail::MemoryPool* pMemoryPool, u64 size) {
        m_pMemory = pMemory;
        m_pMemoryPool = pMemoryPool;
        m_Size = size;
        if (pMemoryPool != nullptr) m_Flags |= 8u;
    }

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

/// A request for a block's memory
struct GPUMemBlockDesc {
    u64 size = 0;                // +0x00
    void* pHeap = nullptr;       // +0x08
    u32 alignment = 0;           // +0x10
    u32 kind = 0;                // +0x14
    u64 unk18 = 0;               // +0x18
    const char* pName = nullptr; // +0x20
    u64 unk28 = 0;               // +0x28
};
static_assert(NN_OFFSETOF(GPUMemBlockDesc, pName) == 0x20);

enum class BufferOwner : u32 { UniformBlock, QueryBlock };

// ---- driver and heap calls (not ported) ----

namespace detail {
/// Makes the NVN buffer over the pool's range, counting it under its owner; and undoes it
void InitializeBuffer(void* pBuffer, BufferOwner owner, const MemoryPool& pool, u64 offset, u32 size);
void FinalizeBuffer(void* pBuffer, BufferOwner owner);
u64 GetBufferAddress(const void* pBuffer);
/// Memory of the heap; null: of the calling thread's heap
void* AllocHeapMemory(void* pHeap, u64 size, s32 alignment);
void* GetThreadHeap();
}  // namespace detail

/// Gives the block memory for `copies` copies of the request's size (the memory it had given back first)
GUEST_CALL(ubo_object_block_alloc) bool AllocGPUMemBlock(GPUMemBlockBase& block, const GPUMemBlockDesc& desc, s32 copies);
/// Gives the block's memory back (gfx_memory_pool_finalize_b), and ends a block of the game's (agl_memory_pool_destruct)
GUEST_CALL(gfx_memory_pool_finalize_b) void FreeGPUMemBlock(GPUMemBlockBase& block);
/// AllocGPUMemBlock, then the block takes the request's kind (ubo_object_block_alloc_b)
GUEST_CALL(ubo_object_block_alloc_b) void AllocGPUMemBlockOfKind(GPUMemBlockBase& block, const GPUMemBlockDesc& desc,
                                                                 s32 copies);
GUEST_CALL(agl_memory_pool_destruct) void DestroyGPUMemBlock(GPUMemBlockBase& block);

/// A new block of the heap (null: the calling thread's) with memory of its own (agl_UniformBlockAlloc.cpp)
GPUMemBlockBase* CreateGPUMemBlock(const GPUMemBlockDesc& desc, s32 copies);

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

/// A new block's place: CreateGPUMemBlock with one copy (agl_UniformBlockAlloc.cpp)
GPUMemAddress NewGPUMemBlock(const GPUMemBlockDesc& desc);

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
};

}  // namespace agl::detail
