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

/// sead's heap as the game made it: two heap classes (not derived from each other: they share 2 of 20 slots), each
/// slot the game's own
class GUEST_CLASS(vt_sead_heap_a, vt_sead_heap_b) Heap {
public:
    /// tryAlloc: null when it is full
    GUEST_VIRTUAL(0x30) void* TryAlloc(usize size, s32 alignment);
};
/// The game's aligned_alloc (what sead allocates with before the heap manager is made)
GUEST_CALL(heap_aligned_alloc) void* AlignedAlloc(s64 alignment, usize size);
/// The game's operator delete[]: the block back to the heap that holds it
GUEST_CALL(heap_operator_delete_array) void DeleteArray(void* pMemory);

}  // namespace sead
