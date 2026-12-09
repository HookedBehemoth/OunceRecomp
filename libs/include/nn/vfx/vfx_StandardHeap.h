#pragma once

#include "nn/mem/mem_StandardAllocator.h"
#include "nn/vfx/vfx_Heap.h"

namespace nn::vfx {

/// The heaps the vfx system takes its CPU memory from (the gsys manager's +0x1f50, +0x1fc0, +0x2030): a general heap
/// over one block. Engine vtables: HeapBase side f_814e6700.., Allocator side (this + 8) f_814e6730..
class StandardHeap final : public Heap {
public:
    StandardHeap() = default;
    ~StandardHeap() override;                                         // f_814e6700

    // HeapBase
    void Free(void* pPtr) override;                                   // f_814e6880
    void Initialize(void* pMemory, u64 size) override;                // f_80f6bbe0
    void Finalize() override;                                         // f_814e67b0
    void* Allocate(u64 size) override { return Allocate(size, 0x10); }   // f_814e67e0
    void* Allocate(u64 size, u64 alignment) override;                 // f_814e6800
    u64 GetUsedSize() const override;                                 // f_814e68b0
    s32 GetAllocationCount() const override;                          // f_814e6910
    u64 GetAllocatableSize() const override;                          // f_814e6890
    u64 GetSize() const override { return m_Size; }                   // f_80f6bbb0
    u64 GetTotalFreeSize() const override;                            // f_814e6980
    u64 GetAllocationCounter() const override { return m_AllocationCounter; }   // f_814e69a0
    void LogAllocation() override {}                                  // f_814e69c0
    void Dump() const override;                                       // f_814e69f0

    // Allocator
    u64 GetFreeSize() const override { return GetAllocatableSize(); }   // f_814e68a0

    bool IsFreeNeeded() override { return true; }                     // f_814e5ba0
    // (Allocate(size, alignment) is also the Allocator side's +0x18, f_814e6840)

private:
    nn::mem::StandardAllocator m_Allocator;   // +0x10
    u8* m_pMemory = nullptr;                  // +0x58
    u64 m_Size = 0;                           // +0x60
    u64 m_AllocationCounter = 0;              // +0x68: every Allocate, also the failed ones

    friend struct StandardHeapLayoutAssert;
};

struct StandardHeapLayoutAssert {
    static_assert(NN_OFFSETOF(StandardHeap, m_Allocator) == 0x10);
    static_assert(NN_OFFSETOF(StandardHeap, m_pMemory) == 0x58);
    static_assert(NN_OFFSETOF(StandardHeap, m_Size) == 0x60);
    static_assert(NN_OFFSETOF(StandardHeap, m_AllocationCounter) == 0x68);
    static_assert(sizeof(StandardHeap) == 0x70);
};

}  // namespace nn::vfx
