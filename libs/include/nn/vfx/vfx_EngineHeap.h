#pragma once

#include "nn/vfx/vfx_Heap.h"

namespace nn::vfx {

/// A heap the game built (gsys' VfxSystem: its StandardHeaps A / B, engine objects) as libs sees it: each slot is the
/// game heap's own, called through its HeapBase vtable (vfx_StandardHeap.h has the slots). Game code keeps using the
/// original; the system wraps it once (System::InitializeOverEngineHeaps) and owns the wrapper
class EngineHeap final : public Heap {
public:
    explicit EngineHeap(void* pGameHeap) : m_pGameHeap(pGameHeap) {}
    void* GetGameHeap() const { return m_pGameHeap; }

    using Heap::Allocate;
    void Free(void* pPtr) override;                         // +0x10 (f_814e6880)
    void* Allocate(u64 size, u64 alignment) override;       // +0x30 (f_814e6800)
    u64 GetUsedSize() const override;                       // +0x38
    s32 GetAllocationCount() const override;                // +0x40
    u64 GetAllocatableSize() const override;                // +0x48
    u64 GetSize() const override;                           // +0x50
    u64 GetTotalFreeSize() const override;                  // +0x58
    u64 GetFreeSize() const override { return GetAllocatableSize(); }   // Allocator +0x20 (f_814e68a0)
    bool IsFreeNeeded() override { return true; }           // Allocator +0x60 (f_814e5ba0)

private:
    void* m_pGameHeap = nullptr;
};

}  // namespace nn::vfx
