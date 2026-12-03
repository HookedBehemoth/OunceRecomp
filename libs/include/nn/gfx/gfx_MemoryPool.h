#pragma once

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
    void Finalize();
    void* GetHandle() const { return m_pHandle; }

private:
    static constexpr u8 Flag_1 = 1u << 0;

    void* m_pHandle = nullptr;
    void* m_pMemory = nullptr;
    u8 m_Pool[0x100] = {};   // NVN's
    u8 m_IsInitialized = 0;
    u8 m_Flags = 0;
    u8 m_Reserved112[6] = {};

    friend struct MemoryPoolLayoutAssert;
};
struct MemoryPoolLayoutAssert {
    static_assert(NN_OFFSETOF(MemoryPool, m_Pool) == 0x10);
    static_assert(NN_OFFSETOF(MemoryPool, m_IsInitialized) == 0x110);
};

}  // namespace nn::gfx
