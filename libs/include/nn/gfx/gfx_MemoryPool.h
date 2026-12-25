#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace nn::gfx {

class Device;

/// nn::gfx::MemoryPoolInfo's data
struct MemoryPoolInfoData {
    u32 flags = 0;
    u32 size = 0;
    void* pMemory = nullptr;
    u64 largeSize = 0;   // 0: size counts
};
static_assert(sizeof(MemoryPoolInfoData) == 0x18);

/// A pool builder given the info (gfx_memory_pool_builder_set_info): the defaults, the flags but bit 16 (nn::gfx's, not
/// NVN's), the memory and its size (the large size when it has one)
GUEST_REPLACE(gfx_memory_pool_builder_set_info) void SetUpMemoryPoolBuilder(NvnMemoryPoolBuilderObject* pBuilder, const MemoryPoolInfoData& info);

/// MemoryPool::m_Flags
enum class MemoryPoolFlag : u8 {
    None = 0,
    Attached = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(MemoryPoolFlag)

class MemoryPool {
public:
    /// The NVN pool over the info's memory (gfx_memory_pool_init): its builder (zeroed) given the device, then the info
    /// (SetUpMemoryPoolBuilder), the pool made in the object, initialized and no longer attached
    void Init(const Device* pDevice, const MemoryPoolInfoData& info, const PoolMaker& maker);
    /// The game's own calls: in-place files' GPU sections, which the CPU loads and then only reads
    GUEST_REPLACE(gfx_memory_pool_init) void Init(const Device* pDevice, const MemoryPoolInfoData& info) {
        Init(pDevice, info, {PoolRole::GpuInput, "gfx_memory_pool_init"});
    }
    /// The pool's CPU mapping (gfx_memory_pool_map: nvnMemoryPoolMap of the handle)
    GUEST_REPLACE(gfx_memory_pool_map) void* Map() const;
    /// f_8079cb90
    GUEST_REPLACE(gfx_memory_pool_finalize) void Finalize();
    /// The NVN pool's debug label (gfx_memory_pool_set_debug_label; the device is not read)
    GUEST_REPLACE(gfx_memory_pool_set_debug_label) void SetDebugLabel(const Device* pDevice, const char* pLabel);
    /// The pool as a view of an NVN pool made elsewhere (gfx_memory_pool_attach: agl's pools, a model unit's): the NVN pool
    /// as its handle, the memory, initialized and MemoryPoolFlag::Attached
    GUEST_REPLACE(gfx_memory_pool_attach) void Attach(NvnMemoryPoolObject* pNvnPool, void* pMemory);
    bool IsInitialized() const { return m_IsInitialized != 0; }
    /// No longer initialized (only the flag: as agl clears a pool before it attaches it again)
    void ClearInitialized() { m_IsInitialized = 0; }
    NvnMemoryPoolObject* GetHandle() const { return m_pHandle; }
    nvn::MemoryPoolFlags GetFlags() const { return GetResourceBackend().MemoryPoolGetFlags(m_pHandle); }
    void FlushMappedRange(s64 offset, u64 size) const {
        GetResourceBackend().MemoryPoolFlushMappedRange(m_pHandle, offset, size);
    }
    void InvalidateMappedRange(s64 offset, u64 size) const {
        GetResourceBackend().MemoryPoolInvalidateMappedRange(m_pHandle, offset, size);
    }

    static void Finalize(NvnMemoryPoolObject* pPool) { GetResourceBackend().MemoryPoolFinalize(pPool); }
    /// f_80f6a910 / f_80f6a920: what a pool's size is a multiple of, and its memory's alignment (on NVN both a page)
    static u64 GetPoolMemorySizeGranularity(const Device*, u32 /*flags*/) { return NVN_MEMORY_POOL_PAGE_SIZE; }
    static u64 GetPoolMemoryAlignment(const Device*, u32 /*flags*/) { return NVN_MEMORY_POOL_PAGE_SIZE; }
    static nvn::MemoryPoolFlags GetFlags(NvnMemoryPoolObject* pPool) { return GetResourceBackend().MemoryPoolGetFlags(pPool); }
    static void FlushMappedRange(NvnMemoryPoolObject* pPool, s64 offset, u64 size) {
        GetResourceBackend().MemoryPoolFlushMappedRange(pPool, offset, size);
    }
    static void InvalidateMappedRange(NvnMemoryPoolObject* pPool, s64 offset, u64 size) {
        GetResourceBackend().MemoryPoolInvalidateMappedRange(pPool, offset, size);
    }

private:
    /// Its NVN pool is another's (Attach); Init clears it

    NvnMemoryPoolObject* m_pHandle = nullptr;
    void* m_pMemory = nullptr;
    NvnMemoryPoolObject m_Pool = {};
    u8 m_IsInitialized = 0;
    MemoryPoolFlag m_Flags = MemoryPoolFlag::None;
    u8 m_Reserved112[6] = {};
    void* m_pUserPtr = nullptr;   // +0x118

    friend struct MemoryPoolLayoutAssert;
};
struct MemoryPoolLayoutAssert {
    static_assert(NN_OFFSETOF(MemoryPool, m_Pool) == 0x10);
    static_assert(NN_OFFSETOF(MemoryPool, m_IsInitialized) == 0x110);
    static_assert(NN_OFFSETOF(MemoryPool, m_pUserPtr) == 0x118);
    static_assert(sizeof(MemoryPool) == 0x120);
};

}  // namespace nn::gfx
