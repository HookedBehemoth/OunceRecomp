#pragma once

#include <vector>

#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/vfx/vfx_EmitterInit.h"

namespace nn::gfx {
class Device;
}

namespace nn::vfx {

/// A GpuHeap backed by an nn::gfx::MemoryPool and a free-range allocator with deferred frees (vfx3_pool_heap_init).
class DefaultMemoryPoolHeap final : public GpuHeap {
public:
    DefaultMemoryPoolHeap();
    ~DefaultMemoryPoolHeap();

    bool Init(const nn::gfx::Device* pDevice, Allocator& allocator, u32 memoryPoolFlags, u64 size, u64 alignment,
              u8 deferredFrameCount);

    s64 Allocate(u64 size, u64 alignment) override;
    void Free(s64 offset) override;
    void Swap() override;
    nn::gfx::MemoryPool* GetMemoryPool() override { return &m_MemoryPool; }
    u32 GetMemoryPoolType() override { return m_MemoryPoolType; }

    u64 GetTotalSize() const { return m_PoolSize; }
    u64 GetUsedSize() const { return m_UsedSize; }

private:
    struct Range {
        u64 begin = 0;
        u64 size = 0;
    };
    struct Allocation {
        u64 begin = 0;
        u64 size = 0;
    };

    void FreeImmediate(s64 offset);

    nn::gfx::MemoryPool m_MemoryPool{};
    void* m_pPoolMemory = nullptr;
    Allocator* m_pCpuAllocator = nullptr;
    u64 m_PoolSize = 0;
    u64 m_UsedSize = 0;
    u32 m_MemoryPoolType = 0;
    nn::os::MutexType m_Mutex{};
    std::vector<Range> m_FreeRanges;
    std::vector<Allocation> m_Allocations;
    std::vector<std::vector<s64>> m_PendingFrees;
    u8 m_DeferredFrameCount = 0;
    u8 m_WriteIndex = 0;
    u8 m_FreeIndex = 0;
};

}  // namespace nn::vfx
