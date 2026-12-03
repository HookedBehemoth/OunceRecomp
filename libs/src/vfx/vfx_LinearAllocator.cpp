#include "nn/vfx/vfx_LinearAllocator.h"

#include <algorithm>
#include <cstdint>

#include "engine/engine_Calls.h"

namespace nn::vfx {

void MemorySizeCounter::Add(u64 size, u64 alignment) {
    if (size == 0) return;
    const u64 begin = (m_Total.size + alignment - 1) & (~alignment + 1);
    m_PaddingSize += begin - m_Total.size;
    m_Total.size = begin + size;
    m_Total.alignment = std::max(m_Total.alignment, alignment);
    ++m_Count;
}

LinearAllocator::LinearAllocator() : m_pVirtuals(engine::GetAddresses().pVfxAllocatorVirtuals) {}

void LinearAllocator::Init(u8* pMemory, u64 size) {
    m_pMemory = pMemory;
    m_Size = size;
    m_UsedSize = 0;
    m_AllocationCount = 0;
    m_IsReady = 1;
}

void* LinearAllocator::Allocate(u64 size, u64 alignment) {
    const uintptr_t end = reinterpret_cast<uintptr_t>(m_pMemory) + m_UsedSize;
    const uintptr_t begin = (end + alignment - 1) & (~alignment + 1);
    const u64 usedSize = begin + size - end + m_UsedSize;
    if (usedSize > m_Size) return nullptr;
    m_UsedSize = usedSize;
    ++m_AllocationCount;
    return reinterpret_cast<void*>(begin);
}

}  // namespace nn::vfx
