#pragma once

#include "engine/engine_Boundary.h"
#include "engine/engine_Calls.h"

#include <cstddef>
#include <new>

#include "nn/types.h"

namespace sead {

class Heap;
class SafeString;
/// sead::IDisposer, the first 0x20 bytes of what a heap destroys with itself
struct IDisposer;

/// sead::HeapMgr, as its instance's pointer holds it
struct HeapMgr {
    u8 reserved00[8];
    Heap* pUnk08;   // +0x08: the current heap of a thread that is not one of sead's
};
static_assert(NN_OFFSETOF(HeapMgr, pUnk08) == 0x08);

/// The heap manager (null until it is made)
extern HeapMgr* const s_pHeapMgr;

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
    /// getFreeSize: what it has left (a query: the engine calls it and drops the answer where a log was)
    GUEST_VIRTUAL(0x80) u64 GetFreeSize() const;
    /// What it has given out (I: the engine's scratch heap keeps the most of it, ScratchHeap::Alloc)
    GUEST_VIRTUAL(0x88) u64 GetAllocatedSize() const;
    /// getMaxAllocatableSize: the largest block one allocation at the alignment could get
    GUEST_VIRTUAL(0x90) u64 GetMaxAllocatableSize(s32 alignment);
    /// isInside: whether the address is in its memory
    GUEST_VIRTUAL(0xa0) bool IsInside(const void* pAddress);
    /// isEmpty: whether it holds nothing
    GUEST_VIRTUAL(0xa8) bool IsEmpty() const;
    /// Whether a block's memory can be given back alone (agl::detail::MemoryPoolHeapGroup::CreateBlock makes a ranged
    /// heap pool where it can, a bumped one where it cannot; the name a guess by that use)
    GUEST_VIRTUAL(0xb0) bool IsFreeable() const;
    /// Whether a heap made in it can be shrunk to what it holds (the names by sead's order of the slots, a guess; both
    /// heap classes' answer true, the resources' allocators' false)
    GUEST_VIRTUAL(0xb8) bool IsResizable() const;
    /// Whether it can be adjusted (both heap classes': true)
    GUEST_VIRTUAL(0xc0) bool IsAdjustable() const;
    /// Destroyed (its destructor) and its memory given back to its parent heap when that can take it (the parent's
    /// virtual +0x40 with the start and the alignment); the parent's answer, 0 when it cannot
    GUEST_VIRTUAL(0xf0) u64 DestroyToParent(s32 alignment);

    /// The heap it was made in (+0x38)
    Heap* GetParent() const { return *reinterpret_cast<Heap* const*>(reinterpret_cast<const u8*>(this) + kParentOffset); }

private:
    static constexpr usize kParentOffset = 0x38;
};
/// The heap a disposer made without one goes with (sead::IDisposer's constructor)
enum class DisposerNullHeap : s32 {
    HoldingHeap = 0,   // the one that holds the disposer (1 as well)
    CurrentHeap = 3,   // the thread's
};
/// sead::IDisposer's constructor (the disposer's first 0x20 bytes: its table, its heap, its links in the heap's
/// disposers): the heap given, or for null the one the option names
GUEST_CALL() void ConstructDisposer(IDisposer* pDisposer, Heap* pHeap, DisposerNullHeap option);
/// The game's aligned_alloc (what sead allocates with before the heap manager is made)
GUEST_CALL() void* AlignedAlloc(s64 alignment, usize size);
/// The game's operator delete[]: the block back to the heap that holds it
GUEST_CALL() void DeleteArray(void* pMemory);
/// The heap's free of the memory; a null heap: the heap that holds it, searched as operator delete searches
GUEST_CALL() void FreeOnHeap(void* pMemory, Heap* pHeap);
/// sead::ExpHeap::create(size, name, parent, alignment, direction, lock): a size of 0 takes what the parent can give
GUEST_CALL() Heap* CreateExpHeap(u64 size, const SafeString& name, Heap* pParent, s32 alignment, s32 direction, bool lock);
/// A heap over the SDK's nn::mem::StandardAllocator (null: the parent the thread's current heap; null when it is full): a
/// size of 0 takes what the parent can give
GUEST_CALL() Heap* CreateStandardAllocatorHeap(u64 size, const SafeString& name, Heap* pParent,
                                                                                  bool hasThreadCache);

}  // namespace sead

/// In a class whose objects lie in the game's heaps, whoever made them: `delete` gives an object back to the heap that
/// holds it, and `new` needs a heap (a plain one, which would take the host's memory, does not compile)
#define SEAD_HEAP_OBJECT()                                                                                              \
    static void* operator new(std::size_t size) = delete;                                                               \
    static void* operator new(std::size_t, void* pPlace) noexcept { return pPlace; }                                    \
    static void* operator new(std::size_t size, sead::Heap* pHeap, s32 alignment) {                                     \
        return engine::heap_new(size, pHeap, alignment);                                                                \
    }                                                                                                                   \
    static void operator delete(void* pObject, std::size_t size) { engine::heap_delete(pObject, size); }
