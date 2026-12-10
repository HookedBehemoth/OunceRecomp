#pragma once

#include "engine/engine_Boundary.h"
#include "nn/vfx/vfx_Heap.h"

namespace nn::vfx {

/// The game's StandardHeap as the game built it (its HeapBase vtable): the slots EngineHeap calls
struct GUEST_CLASS(vt_vfx_standard_heap) GameStandardHeap {
    GUEST_VIRTUAL(0x10) void Free(void* pPtr);
    GUEST_VIRTUAL(0x30) void* Allocate(u64 size, u64 alignment);
    GUEST_VIRTUAL(0x38) u64 GetUsedSize() const;
    GUEST_VIRTUAL(0x40) s32 GetAllocationCount() const;
    GUEST_VIRTUAL(0x48) u64 GetAllocatableSize() const;
    GUEST_VIRTUAL(0x50) u64 GetSize() const;
    GUEST_VIRTUAL(0x58) u64 GetTotalFreeSize() const;
};

/// A heap the game built (gsys' VfxSystem: its StandardHeaps A / B, engine objects) as libs sees it: each slot is the
/// game heap's own, called through its HeapBase vtable (vfx_StandardHeap.h has the slots). Game code keeps using the
/// original; the system wraps it once (System::InitializeOverEngineHeaps) and owns the wrapper
class EngineHeap final : public Heap {
public:
    explicit EngineHeap(void* pGameHeap) : m_pGameHeap(static_cast<GameStandardHeap*>(pGameHeap)) {}
    void* GetGameHeap() const { return m_pGameHeap; }

    using Heap::Allocate;
    void Free(void* pPtr) override { m_pGameHeap->Free(pPtr); }   // (f_814e6880)
    void* Allocate(u64 size, u64 alignment) override { return m_pGameHeap->Allocate(size, alignment); }   // (f_814e6800)
    u64 GetUsedSize() const override { return m_pGameHeap->GetUsedSize(); }
    s32 GetAllocationCount() const override { return m_pGameHeap->GetAllocationCount(); }
    u64 GetAllocatableSize() const override { return m_pGameHeap->GetAllocatableSize(); }
    u64 GetSize() const override { return m_pGameHeap->GetSize(); }
    u64 GetTotalFreeSize() const override { return m_pGameHeap->GetTotalFreeSize(); }
    u64 GetFreeSize() const override { return GetAllocatableSize(); }   // Allocator +0x20 (f_814e68a0)
    bool IsFreeNeeded() override { return true; }           // Allocator +0x60 (f_814e5ba0)

private:
    GameStandardHeap* m_pGameHeap = nullptr;
};

}  // namespace nn::vfx
