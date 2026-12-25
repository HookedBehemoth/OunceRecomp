#include "agl/agl_MemoryPoolAllocatorMgr.h"

#include "nn/gfx/gfx_Enum.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"

namespace agl {

namespace {

using CallbackParam = nn::mem::NumberLineAllocator::CallbackParam;

/// The units' ranges from the work heap (f_8379a800, f_8379a820)
void* AllocateRange(u64 size, CallbackParam* pHeap) {
    constexpr s32 kAlignment = 8;
    return reinterpret_cast<sead::Heap*>(pHeap)->TryAlloc(size, kAlignment);
}
void FreeRange(u8* pMemory, CallbackParam* pHeap) { reinterpret_cast<sead::Heap*>(pHeap)->Free(pMemory); }

}  // namespace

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
        m_Pool.Init(pDevice, info, {nn::gfx::PoolRole::Dynamic, "memory_pool_allocator_heap_init"});
    }
    m_pMemory = pMemory;
    m_Size = size;

    auto* const pParam = reinterpret_cast<CallbackParam*>(m_pWorkHeap);
    m_Units.Initialize(&AllocateRange, pParam, &FreeRange, pParam, true);
    if (size >= UnitSize) m_Units.AddRange(0, static_cast<s32>(size / UnitSize));
    m_FreeUnits = m_Units.GetTotalFreeSize();
    m_Units.SetAllocationMode(nn::mem::NumberLineAllocator::AllocationMode::CoalesceAdjacentArea);
}

}  // namespace agl
