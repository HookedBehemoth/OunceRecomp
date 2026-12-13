#include "nn/util/util_MinMax.h"
#include "nn/vfx/vfx_LinearAllocator.h"
#include "nn/util/util_BitUtil.h"

#include <cstdint>

namespace nn::vfx {

void MemorySizeCounter::Add(u64 size, u64 alignment) {
    if (size == 0) return;
    const u64 begin = nn::util::AlignUp(m_Total.size, alignment);
    m_PaddingSize += begin - m_Total.size;
    m_Total.size = begin + size;
    m_Total.alignment = nn::util::Max(m_Total.alignment, alignment);
    ++m_Count;
}

void LinearAllocator::Init(u8* pMemory, u64 size) {
    m_pMemory = pMemory;
    m_Size = size;
    m_UsedSize = 0;
    m_AllocationCount = 0;
    m_IsReady = 1;
}

void* LinearAllocator::Allocate(u64 size, u64 alignment) {
    const uintptr_t end = reinterpret_cast<uintptr_t>(m_pMemory) + m_UsedSize;
    const uintptr_t begin = nn::util::AlignUp(end, alignment);
    const u64 usedSize = begin + size - end + m_UsedSize;
    if (usedSize > m_Size) return nullptr;
    m_UsedSize = usedSize;
    ++m_AllocationCount;
    return reinterpret_cast<void*>(begin);
}

}  // namespace nn::vfx
