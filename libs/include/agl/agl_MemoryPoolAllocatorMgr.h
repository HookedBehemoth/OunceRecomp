#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/mem/mem_NumberLineAllocator.h"
#include "nn/types.h"

namespace sead {
class Heap;
}  // namespace sead

namespace agl {

/// The game's callbacks for the units' ranges, from the heap they are given (pool_allocator_range_malloc,
/// pool_allocator_range_free): the game's own functions call them, so they stay its code
engine::GuestCode GetRangeMallocFunction();
engine::GuestCode GetRangeFreeFunction();

/// A memory pool the CPU fills while the game runs, given out in units of 0x100 bytes ("MemoryPoolAllocatorMgrHeap", the
/// text drawing's: memory_pool_allocator_heap_init). Its allocations are the game's
class MemoryPoolAllocatorMgr {
public:
    /// The pool of the size over memory of the heap (none for size 0), its units free, and a heap of the work size for
    /// what counts them
    GUEST_REPLACE(memory_pool_allocator_heap_init) void Initialize(const nn::gfx::Device* pDevice, sead::Heap* pParent, u64 size,
                                                                   u64 workSize);

private:
    static constexpr u32 UnitSize = 0x100;

    u64 reserved000;
    sead::Heap* m_pWorkHeap;               // +0x008
    nn::mem::NumberLineAllocator m_Units;  // +0x010
    nn::gfx::MemoryPool m_Pool;            // +0x050
    void* m_pMemory;                       // +0x170
    u64 m_Size;                            // +0x178
    s32 m_FreeUnits;                       // +0x180: when it was made

    friend struct MemoryPoolAllocatorMgrLayout;
};

struct MemoryPoolAllocatorMgrLayout {
    static_assert(NN_OFFSETOF(MemoryPoolAllocatorMgr, m_pWorkHeap) == 0x8);
    static_assert(NN_OFFSETOF(MemoryPoolAllocatorMgr, m_Units) == 0x10);
    static_assert(NN_OFFSETOF(MemoryPoolAllocatorMgr, m_Pool) == 0x50);
    static_assert(NN_OFFSETOF(MemoryPoolAllocatorMgr, m_pMemory) == 0x170);
    static_assert(NN_OFFSETOF(MemoryPoolAllocatorMgr, m_FreeUnits) == 0x180);
    static_assert(sizeof(MemoryPoolAllocatorMgr) == 0x188);
};

}  // namespace agl
