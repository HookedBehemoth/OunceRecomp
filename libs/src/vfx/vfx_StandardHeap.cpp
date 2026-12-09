#include "nn/vfx/vfx_StandardHeap.h"

namespace nn::vfx {

StandardHeap::~StandardHeap() {
    if (m_Allocator.IsInitialized()) m_Allocator.Finalize();
}

void StandardHeap::Free(void* pPtr) { m_Allocator.Free(pPtr); }

void StandardHeap::Initialize(void* pMemory, u64 size) {
    m_pMemory = static_cast<u8*>(pMemory);
    m_Size = size;
    m_Allocator.Initialize(pMemory, size);
}

void StandardHeap::Finalize() {
    m_Allocator.Finalize();
    m_pMemory = nullptr;
    m_Size = 0;
}

void* StandardHeap::Allocate(u64 size, u64 alignment) {
    void* pMemory = m_Allocator.Allocate(size, alignment);
    ++m_AllocationCounter;
    return pMemory;
}

u64 StandardHeap::GetUsedSize() const { return m_Allocator.Hash().allocSize; }

s32 StandardHeap::GetAllocationCount() const { return m_Allocator.Hash().allocCount; }

u64 StandardHeap::GetAllocatableSize() const { return m_Allocator.GetAllocatableSize(); }

u64 StandardHeap::GetTotalFreeSize() const { return m_Allocator.GetTotalFreeSize(); }

void StandardHeap::Dump() const { m_Allocator.Dump(); }

}  // namespace nn::vfx
