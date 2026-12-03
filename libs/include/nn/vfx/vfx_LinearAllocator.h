#pragma once

#include "nn/types.h"

namespace nn::vfx {

/// The end of the last part, rounded up, and its alignment
struct AlignedSize {
    u64 size = 0;
    u64 alignment = 0;
};

/// Adds up what a block of memory must hold
class MemorySizeCounter {
public:
    void Add(u64 size, u64 alignment);   // f_814e6540
    AlignedSize Get() const { return m_Total; }

private:
    AlignedSize m_Total{};
    u64 m_PaddingSize = 0;               // of the parts' alignment
    u64 m_Count = 0;
};

/// Hands out a block of memory part after part. The engine's modules get one too, so it has the engine's table.
class LinearAllocator {
public:
    LinearAllocator();

    void Init(u8* pMemory, u64 size);                // f_814e65a0
    void* Allocate(u64 size, u64 alignment);   // f_814e65e0; null: no room

    u8* GetMemory() const { return m_pMemory; }
    u64 GetSize() const { return m_Size; }
    u64 GetUsedSize() const { return m_UsedSize; }

private:
    const void* m_pVirtuals;
    u8* m_pMemory = nullptr;
    u64 m_Size = 0;
    u64 m_UsedSize = 0;
    s32 m_AllocationCount = 0;
    u8 m_IsReady = 0;
};
static_assert(sizeof(LinearAllocator) == 0x28);

}  // namespace nn::vfx
