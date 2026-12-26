// The memory pools: the game's memory that the GPU may use, or addresses with no memory behind them (docs/graphics/memory.md).
#pragma once

#include "nn/gfx/gfx_NvnObject.h"
#include "nn/gfx/gfx_PoolRole.h"
#include "nn/types.h"
#include "vk/vk_PoolClass.h"

struct VkBuffer_T;

namespace vk {

/// What is behind a pool, which the renderer keeps (vk_memory.cpp). No Vulkan memory: a host-only pool, whose buffer is null
struct PoolMemory {
    u64 address;            // its buffer's device address; a number for a host-only pool (TakeStorageNumbers)
    u8* pCpu;               // where the CPU reads and writes it: its storage, the Vulkan mapping, or null
    VkBuffer_T* pBuffer;
    u64 blockOffset;        // its place in the block of Vulkan memory
    u64 blockSize;
    u64 lastCopy;           // the timeline value of the latest copy from an uploaded pool's storage
    const char* pMaker;     // (for errors)
    nn::gfx::PoolRole role;
    PoolClass poolClass;
    u32 block;
    u32 copying;            // copies from the storage being recorded
    bool isFirstCopyDue;    // at the next submission
};

/// A memory pool in the room the game's classes give NVN's (0x100 bytes, which the game copies nowhere and reads nothing of).
/// All zero, as the game clears it, it is no pool. Its class, so what is behind it, is fixed when it is made
/// (vk_PoolClass.h).
///
/// Any thread may make or end one. It ends when the GPU has done with it: its memory and its address may be another's at once.
class MemoryPool {
public:
    /// The pool over whole pages of storage, for its maker (named in the log and in errors). Whatever the object held is
    /// forgotten. Fatal where no rule covers the flags in the maker's role.
    ///
    /// Of a one-copy pool the CPU's bytes go into the Vulkan mapping, and the storage is out of reach until the end; of an
    /// uploaded one the storage stays the CPU's and is read-only (vk_UploadGuard.h)
    void Initialize(u8* pStorage, u64 size, nn::gfx::NvnMemoryPoolFlags flags, const nn::gfx::PoolMaker& maker);
    /// A virtual pool: addresses of textures that the renderer has images for, which nothing reads or writes through
    void InitializeVirtual(u64 size, nn::gfx::NvnMemoryPoolFlags flags, const nn::gfx::PoolMaker& maker);
    /// A pool of video memory for buffers that only the GPU reads and writes: no CPU memory is behind it
    void InitializeGpuOnly(u64 size, const nn::gfx::PoolMaker& maker);
    /// The end of the pool, if the object holds one: a one-copy pool's bytes are in its storage again. The object is no pool
    /// then: a program archive that is set up again asks for the address, and makes one where it is 0
    void Finalize();

    bool IsInitialized() const { return m_Magic == kMagic; }
    bool IsVirtual() const { return IsInitialized() && NN_UTIL_HAS_ANY(GetFlags(), nn::gfx::NvnMemoryPoolFlags::Virtual); }
    nn::gfx::NvnMemoryPoolFlags GetFlags() const { return static_cast<nn::gfx::NvnMemoryPoolFlags>(m_Flags); }
    u64 GetSize() const { return m_Size; }
    u8* GetStorage() const { return m_pStorage; }
    u64 GetGpuAddress() const { return m_Memory.address; }
    /// Where the CPU reads and writes it; null: it does not
    u8* GetCpuAddress() const { return m_Memory.pCpu; }
    PoolClass GetClass() const { return m_Memory.poolClass; }
    /// (the renderer's)
    PoolMemory& GetMemory() { return m_Memory; }
    const PoolMemory& GetMemory() const { return m_Memory; }

private:
    friend struct MemoryPoolLayoutAssert;
    static constexpr u32 kMagic = 0x4c4f4f50;   // "POOL"

    u32 m_Magic;
    u32 m_Flags;
    u8* m_pStorage;
    u64 m_Size;
    PoolMemory m_Memory;
    u8 m_Reserved[0x100 - 0x18 - sizeof(PoolMemory)];
};
static_assert(sizeof(MemoryPool) == 0x100 && alignof(MemoryPool) == 8);
struct MemoryPoolLayoutAssert {
    static_assert(NN_OFFSETOF(MemoryPool, m_Magic) == 0x00);
    static_assert(NN_OFFSETOF(MemoryPool, m_Flags) == 0x04);
    static_assert(NN_OFFSETOF(MemoryPool, m_Size) == 0x10);
    static_assert(NN_OFFSETOF(MemoryPool, m_Memory) == 0x18);
};

/// A file is read into [address, address + size): before it, and after it. The uploaded pools it touches take the write, and
/// their part goes to the GPU
void BeginFileRead(u64 address, u64 size);
void EndFileRead(u64 address, u64 size);

/// Asked before a pool is made or ended (null: nobody): false, it is not. For ounce's twin, whose processes share the GPU
extern bool (*g_pBeforePoolWork)();

}  // namespace vk
