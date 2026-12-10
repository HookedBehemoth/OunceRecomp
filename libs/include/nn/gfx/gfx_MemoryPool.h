#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/types.h"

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

class MemoryPool {
public:
    /// gfx_memory_pool_init
    void Init(const Device* pDevice, const MemoryPoolInfoData& info);
    /// f_8079cb90
    GUEST_REPLACE(gfx_memory_pool_finalize) void Finalize();
    void* GetHandle() const { return m_pHandle; }
    u32 GetFlags() const { return GetResourceBackend().MemoryPoolGetFlags(m_pHandle); }
    void FlushMappedRange(s64 offset, u64 size) const {
        GetResourceBackend().MemoryPoolFlushMappedRange(m_pHandle, offset, size);
    }
    void InvalidateMappedRange(s64 offset, u64 size) const {
        GetResourceBackend().MemoryPoolInvalidateMappedRange(m_pHandle, offset, size);
    }

    static void Finalize(void* pPool) { GetResourceBackend().MemoryPoolFinalize(pPool); }
    /// f_80f6a910 / f_80f6a920: what a pool's size is a multiple of, and its memory's alignment (on NVN both a page)
    static u64 GetPoolMemorySizeGranularity(const Device*, u32 /*flags*/) { return 0x1000; }
    static u64 GetPoolMemoryAlignment(const Device*, u32 /*flags*/) { return 0x1000; }
    static u32 GetFlags(void* pPool) { return GetResourceBackend().MemoryPoolGetFlags(pPool); }
    static void FlushMappedRange(void* pPool, s64 offset, u64 size) {
        GetResourceBackend().MemoryPoolFlushMappedRange(pPool, offset, size);
    }
    static void InvalidateMappedRange(void* pPool, s64 offset, u64 size) {
        GetResourceBackend().MemoryPoolInvalidateMappedRange(pPool, offset, size);
    }

private:
    static constexpr u8 Flag_1 = 1u << 0;

    void* m_pHandle = nullptr;
    void* m_pMemory = nullptr;
    u8 m_Pool[0x100] = {};   // NVN's
    u8 m_IsInitialized = 0;
    u8 m_Flags = 0;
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
