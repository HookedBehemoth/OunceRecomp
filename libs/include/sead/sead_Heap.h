#pragma once

#include "engine/engine_Boundary.h"
#include <cstddef>

#include "nn/types.h"

namespace sead {

class Heap;

/// sead::HeapMgr, as its instance's pointer holds it
struct HeapMgr {
    u8 unk00[8];
    Heap* pUnk08;   // +0x08: the current heap of a thread that is not one of sead's
};
static_assert(offsetof(HeapMgr, pUnk08) == 0x08);

/// The heap manager (null until it is made)
__attribute__((weak)) extern HeapMgr* const s_pHeapMgr;

/// The heap's free size (its virtual +0x80; not ported)
s64 GetFreeSize(const Heap& heap);
/// The thread's current heap: a sead thread's own, else the heap manager's (HeapMgr::getCurrentHeap, inlined where the
/// engine asks)
Heap* GetCurrentHeap();

/// The thread's current heap set for a scope (sead's ScopedCurrentHeapSetter, inlined where the engine sets it): a null
/// heap sets none
class ScopedCurrentHeapSetter {
public:
    explicit ScopedCurrentHeapSetter(Heap* pHeap);
    ~ScopedCurrentHeapSetter();
    ScopedCurrentHeapSetter(const ScopedCurrentHeapSetter&) = delete;
    ScopedCurrentHeapSetter& operator=(const ScopedCurrentHeapSetter&) = delete;

private:
    Heap* m_pPrevious = nullptr;
    bool m_IsSet = false;
};

// ---- engine calls (sead's heaps are not ported) ----

/// sead::Heap, the heaps' root as the game made it (its table shorter than the heap classes'): its run-time cast
class GUEST_CLASS(vt_sead_heap, vt_sead_heap_a, vt_sead_heap_b) HeapRoot {
public:
    /// The heap as the class of the type object (a guarded static of the game's: the cast compares its address), that
    /// class or one derived from it, else null (+0x10)
    GUEST_VIRTUAL(0x10) void* Cast(const void* pType) const;
};

/// sead's heap as the game made it: two heap classes (not derived from each other: they share 2 of 20 slots), each
/// slot the game's own
class GUEST_CLASS(vt_sead_heap_a, vt_sead_heap_b) Heap : public HeapRoot {
public:
    /// destroy: its memory given back to its parent
    GUEST_VIRTUAL(0x20) void Destroy();
    /// adjust: shrunk to what it holds; its size after
    GUEST_VIRTUAL(0x28) u64 Adjust();
    /// tryAlloc: null when it is full
    GUEST_VIRTUAL(0x30) void* TryAlloc(usize size, s32 alignment);
    /// free: the block back to it
    GUEST_VIRTUAL(0x38) void Free(void* pMemory);
    /// Its size (+0x30)
    GUEST_VIRTUAL(0x78) u64 GetSize() const;
    /// getMaxAllocatableSize: the largest block one allocation at the alignment could get
    GUEST_VIRTUAL(0x90) u64 GetMaxAllocatableSize(s32 alignment);
    /// isInside: whether the address is in its memory
    GUEST_VIRTUAL(0xa0) bool IsInside(const void* pAddress);
    /// Destroyed (its destructor) and its memory given back to its parent heap when that can take it (the parent's
    /// virtual +0x40 with the start and the alignment); the parent's answer, 0 when it cannot
    GUEST_VIRTUAL(0xf0) u64 DestroyToParent(s32 alignment);
};
/// The game's aligned_alloc (what sead allocates with before the heap manager is made)
GUEST_CALL(heap_aligned_alloc) void* AlignedAlloc(s64 alignment, usize size);
/// The game's operator delete[]: the block back to the heap that holds it
GUEST_CALL(heap_operator_delete_array) void DeleteArray(void* pMemory);

}  // namespace sead
