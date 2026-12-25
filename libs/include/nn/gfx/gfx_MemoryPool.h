#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "vk/vk_MemoryPool.h"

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

/// MemoryPool::m_Flags
enum class MemoryPoolFlag : u8 {
    None = 0,
    Attached = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(MemoryPoolFlag)

class MemoryPool {
public:
    /// The pool over the info's memory (gfx_memory_pool_init), its size the large one where the info has one: initialized and no
    /// longer attached. (Bit 16 of the info's flags is nn::gfx's, not NVN's)
    void Init(const Device* pDevice, const MemoryPoolInfoData& info, const PoolMaker& maker);
    /// The game's own calls: in-place files' GPU sections, which the CPU loads and then only reads
    GUEST_REPLACE(gfx_memory_pool_init) void Init(const Device* pDevice, const MemoryPoolInfoData& info) {
        Init(pDevice, info, {PoolRole::GpuInput, "gfx_memory_pool_init"});
    }
    /// The pool's CPU mapping (gfx_memory_pool_map)
    GUEST_REPLACE(gfx_memory_pool_map) void* Map() const;
    /// f_8079cb90
    GUEST_REPLACE(gfx_memory_pool_finalize) void Finalize();
    /// Nothing: the renderer names a pool by its maker
    GUEST_REPLACE(gfx_memory_pool_set_debug_label) void SetDebugLabel(const Device* pDevice, const char* pLabel);
    /// The pool as a view of an NVN pool made elsewhere (gfx_memory_pool_attach: agl's pools, a model unit's): the NVN pool
    /// as its handle, the memory, initialized and MemoryPoolFlag::Attached
    GUEST_REPLACE(gfx_memory_pool_attach) void Attach(vk::MemoryPool* pNativePool, void* pMemory);
    bool IsInitialized() const { return m_IsInitialized != 0; }
    /// No longer initialized (only the flag: as agl clears a pool before it attaches it again)
    void ClearInitialized() { m_IsInitialized = 0; }
    vk::MemoryPool* GetHandle() const { return m_pHandle; }
    nvn::MemoryPoolFlags GetFlags() const { return GetFlags(m_pHandle); }
    void FlushMappedRange(s64 offset, u64 size) const { FlushMappedRange(m_pHandle, offset, size); }
    void InvalidateMappedRange(s64 offset, u64 size) const { InvalidateMappedRange(m_pHandle, offset, size); }

    // Of a pool made elsewhere. The game asks some of no pool: thread OptimizeChangeBanc passes null while the banc changes
    // (Kakariko's day and night). Nothing is done then, and the answer is 0; the first times are logged
    static void Finalize(vk::MemoryPool* pPool);
    static nvn::MemoryPoolFlags GetFlags(const vk::MemoryPool* pPool);
    static u64 GetGpuAddress(const vk::MemoryPool* pPool);
    static void FlushMappedRange(const vk::MemoryPool* pPool, s64 offset, u64 size);
    static void InvalidateMappedRange(const vk::MemoryPool* pPool, s64 offset, u64 size);

    /// f_80f6a910 / f_80f6a920: what a pool's size is a multiple of, and its memory's alignment (on NVN both a page)
    static u64 GetPoolMemorySizeGranularity(const Device*, u32 /*flags*/) { return NVN_MEMORY_POOL_PAGE_SIZE; }
    static u64 GetPoolMemoryAlignment(const Device*, u32 /*flags*/) { return NVN_MEMORY_POOL_PAGE_SIZE; }

private:
    /// Its NVN pool is another's (Attach); Init clears it

    vk::MemoryPool* m_pHandle = nullptr;
    void* m_pMemory = nullptr;
    vk::MemoryPool m_Pool = {};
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
