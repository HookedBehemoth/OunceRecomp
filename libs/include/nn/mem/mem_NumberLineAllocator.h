#pragma once

#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"

namespace nn::mem {

/// The SDK's allocator of ranges of numbers (agl's pool allocators count a pool's units with it:
/// memory_pool_allocator_heap_init). Only what libs reads is laid out: its state, its mutex and whether it takes it.
class NumberLineAllocator {
public:
    /// The numbers its free ranges hold, summed over its free lists in their chain's order, under its mutex when it is
    /// thread-safe (the SDK's function, labelled mem_number_line_allocator_get_total_free_size)
    GUEST_REPLACE(mem_number_line_allocator_get_total_free_size) s32 GetTotalFreeSize() const;

private:
    /// A free range [begin, end) in a list; a list's head is a range of its own, where the walk ends
    struct Range {
        s32 begin;        // +0x00
        s32 end;          // +0x04
        u8 reserved08[0x10];
        Range* pNext;     // +0x18
    };
    struct FreeList {
        Range head;       // +0x00
        u8 reserved20[0x10];
    };
    static_assert(sizeof(FreeList) == 0x30);

    static constexpr u32 ListCount = 0x100;
    /// The chain's last list
    static constexpr u8 LastList = 0xff;

    struct State {
        u8 reserved000[0x820];
        u8 nextList[ListCount];       // +0x820: the list after each in the chain
        FreeList lists[ListCount];    // +0x920
    };

    State* m_pState;                    // +0x00
    u8 reserved08[0x10];
    mutable nn::os::MutexType m_Mutex;  // +0x18
    u8 m_IsThreadSafe;                  // +0x38: 1 when the mutex is taken (the game compares it with 1)

    friend struct NumberLineAllocatorLayout;
};

struct NumberLineAllocatorLayout {
    static_assert(NN_OFFSETOF(NumberLineAllocator::State, nextList) == 0x820);
    static_assert(NN_OFFSETOF(NumberLineAllocator::State, lists) == 0x920);
    static_assert(NN_OFFSETOF(NumberLineAllocator, m_Mutex) == 0x18);
    static_assert(NN_OFFSETOF(NumberLineAllocator, m_IsThreadSafe) == 0x38);
};

}  // namespace nn::mem
