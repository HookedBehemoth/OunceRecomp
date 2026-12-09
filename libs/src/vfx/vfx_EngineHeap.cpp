#include "nn/vfx/vfx_EngineHeap.h"

#include "engine/engine_Virtual.h"

namespace nn::vfx {
namespace {

// The game heap's HeapBase slots (StandardHeap's primary vtable)
constexpr usize kSlotFree = 0x10 / 8;
constexpr usize kSlotAllocate = 0x30 / 8;
constexpr usize kSlotUsedSize = 0x38 / 8;
constexpr usize kSlotAllocationCount = 0x40 / 8;
constexpr usize kSlotAllocatableSize = 0x48 / 8;
constexpr usize kSlotSize = 0x50 / 8;
constexpr usize kSlotTotalFreeSize = 0x58 / 8;

}  // namespace

void EngineHeap::Free(void* pPtr) {
    engine::CallVirtual<void>("nn::vfx::StandardHeap::Free", kSlotFree, m_pGameHeap, pPtr);
}

void* EngineHeap::Allocate(u64 size, u64 alignment) {
    return engine::CallVirtual<void*>("nn::vfx::StandardHeap::Allocate", kSlotAllocate, m_pGameHeap, size, alignment);
}

u64 EngineHeap::GetUsedSize() const {
    return engine::CallVirtual<u64>("nn::vfx::StandardHeap::GetUsedSize", kSlotUsedSize, m_pGameHeap);
}

s32 EngineHeap::GetAllocationCount() const {
    return engine::CallVirtual<s32>("nn::vfx::StandardHeap::GetAllocationCount", kSlotAllocationCount, m_pGameHeap);
}

u64 EngineHeap::GetAllocatableSize() const {
    return engine::CallVirtual<u64>("nn::vfx::StandardHeap::GetAllocatableSize", kSlotAllocatableSize, m_pGameHeap);
}

u64 EngineHeap::GetSize() const {
    return engine::CallVirtual<u64>("nn::vfx::StandardHeap::GetSize", kSlotSize, m_pGameHeap);
}

u64 EngineHeap::GetTotalFreeSize() const {
    return engine::CallVirtual<u64>("nn::vfx::StandardHeap::GetTotalFreeSize", kSlotTotalFreeSize, m_pGameHeap);
}

}  // namespace nn::vfx
