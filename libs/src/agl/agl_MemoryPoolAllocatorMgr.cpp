#include "agl/agl_MemoryPoolAllocatorMgr.h"

#include "nn/gfx/gfx_Enum.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"

namespace agl {

void MemoryPoolAllocatorMgr::Initialize(const nn::gfx::Device* pDevice, sead::Heap* pParent, u64 size, u64 workSize) {
    m_pWorkHeap = sead::CreateStandardAllocatorHeap(workSize, sead::SafeString("MemoryPoolAllocatorMgrHeap"), pParent, false);

    nn::gfx::MemoryPoolInfoData info;
    info.flags = nn::gfx::MemoryPoolProperty_CpuUncached | nn::gfx::MemoryPoolProperty_GpuCached |
                 nn::gfx::MemoryPoolProperty_Compressible;
    void* pMemory = nullptr;
    if (size != 0) {
        pMemory = pParent->TryAlloc(size, static_cast<s32>(nn::gfx::MemoryPool::GetPoolMemoryAlignment(pDevice, info.flags)));
        const u64 poolSize = size & ~(nn::gfx::MemoryPool::GetPoolMemorySizeGranularity(pDevice, info.flags) - 1);
        info.size = static_cast<u32>(poolSize);
        info.pMemory = pMemory;
        info.largeSize = poolSize;
        // (the CPU writes it at any time: it stays mapped)
        m_Pool.Init(pDevice, info, {nn::gfx::PoolRole::Dynamic, "agl::MemoryPoolAllocatorMgr::Initialize"});
    }
    m_pMemory = pMemory;
    m_Size = size;

    auto* const pParam = reinterpret_cast<nn::mem::NumberLineAllocator::CallbackParam*>(m_pWorkHeap);
    m_Units.Initialize(GetRangeMallocFunction(), pParam, GetRangeFreeFunction(), pParam, true);
    if (size >= UnitSize) m_Units.AddRange(0, static_cast<s32>(size / UnitSize));
    m_FreeUnits = m_Units.GetTotalFreeSize();
    m_Units.SetAllocationMode(nn::mem::NumberLineAllocator::AllocationMode::CoalesceAdjacentArea);
}

}  // namespace agl
