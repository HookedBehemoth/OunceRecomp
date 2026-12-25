#include "nn/util/util_MinMax.h"
#include "nn/vfx/vfx_GpuHeap.h"

#include <algorithm>

#include "nn/util/util_BitUtil.h"

namespace nn::vfx {

DefaultMemoryPoolHeap::DefaultMemoryPoolHeap() { nn::os::InitializeMutex(&m_Mutex, false, 0); }

DefaultMemoryPoolHeap::~DefaultMemoryPoolHeap() {
    if (m_MemoryPool.GetHandle() != nullptr) m_MemoryPool.Finalize();
    if (m_pPoolMemory != nullptr && m_pCpuAllocator != nullptr) {
        // HeapBase::Free is on HeapBase; DefaultMemoryPoolHeap's caller owns CPU memory if not freed here.
    }
    nn::os::FinalizeMutex(&m_Mutex);
}

bool DefaultMemoryPoolHeap::Init(const nn::gfx::Device* pDevice, Allocator& allocator, u32 memoryPoolFlags, u64 size,
                                 u64 alignment, u8 deferredFrameCount) {
    const u64 poolAlignment = nn::util::Max<u64>(alignment, 0x1000u);
    const u64 alignedSize = nn::util::AlignUp(size, poolAlignment);
    void* pMemory = allocator.Allocate(alignedSize, nn::util::Max<u64>(poolAlignment, 0x10000u));
    if (pMemory == nullptr) return false;

    nn::gfx::MemoryPoolInfoData poolInfo;
    poolInfo.flags = memoryPoolFlags;
    poolInfo.size = static_cast<u32>(alignedSize);
    poolInfo.pMemory = pMemory;
    poolInfo.largeSize = alignedSize;
    // (the particles' records, which the CPU's setters and the compute programs write)
    m_MemoryPool.Init(pDevice, poolInfo, {nn::gfx::PoolRole::Shared, "nn::vfx::DefaultMemoryPoolHeap"});

    m_pPoolMemory = pMemory;
    m_pCpuAllocator = &allocator;
    m_PoolSize = alignedSize;
    m_UsedSize = 0;
    m_MemoryPoolType = memoryPoolFlags;

    m_FreeRanges.clear();
    m_FreeRanges.push_back({0, alignedSize});
    m_Allocations.clear();

    m_DeferredFrameCount = nn::util::Max<u8>(deferredFrameCount, 1);
    m_PendingFrees.assign(m_DeferredFrameCount, {});
    m_WriteIndex = 0;
    m_FreeIndex = static_cast<u8>(m_DeferredFrameCount - 1);
    return true;
}

s64 DefaultMemoryPoolHeap::Allocate(u64 size, u64 alignment) {
    if (size == 0) return -1;
    const u64 align = nn::util::Max<u64>(alignment, 1);
    nn::os::LockMutex(&m_Mutex);

    for (usize i = 0; i < m_FreeRanges.size(); ++i) {
        const Range range = m_FreeRanges[i];
        const u64 alignedBegin = nn::util::AlignUp(range.begin, align);
        if (alignedBegin < range.begin) continue;
        const u64 padding = alignedBegin - range.begin;
        if (range.size < padding || range.size - padding < size) continue;

        const u64 allocEnd = alignedBegin + size;
        const u64 rangeEnd = range.begin + range.size;
        m_FreeRanges.erase(m_FreeRanges.begin() + static_cast<std::ptrdiff_t>(i));
        if (padding > 0) m_FreeRanges.push_back({range.begin, padding});
        if (allocEnd < rangeEnd) m_FreeRanges.push_back({allocEnd, rangeEnd - allocEnd});
        std::sort(m_FreeRanges.begin(), m_FreeRanges.end(),
                  [](const Range& a, const Range& b) { return a.begin < b.begin; });

        m_Allocations.push_back({alignedBegin, size});
        m_UsedSize += size;
        nn::os::UnlockMutex(&m_Mutex);
        return static_cast<s64>(alignedBegin);
    }

    nn::os::UnlockMutex(&m_Mutex);
    return -1;
}

void DefaultMemoryPoolHeap::Free(s64 offset) {
    nn::os::LockMutex(&m_Mutex);
    if (offset >= 0 && !m_PendingFrees.empty()) m_PendingFrees[m_WriteIndex].push_back(offset);
    nn::os::UnlockMutex(&m_Mutex);
}

void DefaultMemoryPoolHeap::FreeImmediate(s64 offset) {
    if (offset < 0) return;
    const u64 target = static_cast<u64>(offset);
    const auto it = std::find_if(m_Allocations.begin(), m_Allocations.end(),
                                 [target](const Allocation& a) { return a.begin == target; });
    if (it == m_Allocations.end()) return;

    const u64 size = it->size;
    m_Allocations.erase(it);
    m_UsedSize -= size;

    m_FreeRanges.push_back({target, size});
    std::sort(m_FreeRanges.begin(), m_FreeRanges.end(),
              [](const Range& a, const Range& b) { return a.begin < b.begin; });
    for (usize i = 0; i + 1 < m_FreeRanges.size();) {
        if (m_FreeRanges[i].begin + m_FreeRanges[i].size == m_FreeRanges[i + 1].begin) {
            m_FreeRanges[i].size += m_FreeRanges[i + 1].size;
            m_FreeRanges.erase(m_FreeRanges.begin() + static_cast<std::ptrdiff_t>(i + 1));
        } else {
            ++i;
        }
    }
}

void DefaultMemoryPoolHeap::Swap() {
    nn::os::LockMutex(&m_Mutex);
    if (!m_PendingFrees.empty()) {
        for (const s64 offset : m_PendingFrees[m_FreeIndex]) FreeImmediate(offset);
        m_PendingFrees[m_FreeIndex].clear();
        m_WriteIndex = static_cast<u8>((m_WriteIndex + 1) % m_DeferredFrameCount);
        m_FreeIndex = static_cast<u8>((m_FreeIndex + 1) % m_DeferredFrameCount);
    }
    nn::os::UnlockMutex(&m_Mutex);
}

}  // namespace nn::vfx
