#pragma once

#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"

namespace nn::mem {

/// The SDK's allocator of ranges of whole numbers (nn/mem/mem_NumberLineAllocator.h of the SDK): ranges added to a line of
/// numbers are given out and taken back. agl's and nn::gfx::util's pool allocators count a pool's 0x100-byte units with it.
/// Its allocations and frees are the game's own (sdk): they work on the line as it is laid out here.
class NumberLineAllocator {
public:
    /// What the callbacks are given with the memory: the owner's (agl's: the heap)
    struct CallbackParam;
    /// The callbacks are the game's code: its allocations and frees call them too
    using MallocCallback = engine::GuestCode;
    using FreeCallback = engine::GuestCode;

    /// When a freed range is joined with its free neighbours
    enum class AllocationMode : s32 {
        NoOption = 0,               // only one longer than 256
        CoalesceAdjacentArea = 1,   // always
    };

    /// An empty line in memory of the callback's. Fatal when it has one or when it gets no memory for a range
    GUEST_REPLACE(mem_number_line_allocator_initialize) void Initialize(MallocCallback mallocFunc, CallbackParam* pMallocParam,
                                                                        FreeCallback freeFunc, CallbackParam* pFreeParam);
    /// The same, and whether its functions take the mutex
    GUEST_REPLACE(mem_number_line_allocator_initialize_b) void Initialize(MallocCallback mallocFunc, CallbackParam* pMallocParam,
                                                                          FreeCallback freeFunc, CallbackParam* pFreeParam,
                                                                          bool isThreadSafe);
    /// The numbers from first on, below last, free to give out; false when some were added before or there is no memory
    GUEST_REPLACE(mem_number_line_allocator_add_range) bool AddRange(s32 first, s32 last);
    /// The numbers its free ranges hold, summed over its free lists in their chain's order
    GUEST_REPLACE(mem_number_line_allocator_get_total_free_size) s32 GetTotalFreeSize() const;
    GUEST_REPLACE(mem_number_line_allocator_set_allocation_mode) void SetAllocationMode(AllocationMode allocationMode);

private:
    GUEST_CODE(pool_allocator_range_malloc) static void* CallMalloc(engine::GuestCode mallocFunc, u64 size, CallbackParam* pParam);
    GUEST_CODE(pool_allocator_range_free) static void CallFree(engine::GuestCode freeFunc, u8* pMemory, CallbackParam* pParam);

    enum class RangeState : u32 {
        End = 0,         // the line's ends (and a range that is none)
        Outside = 1,     // not added
        Free = 2,
        Allocated = 3,
    };
    /// The numbers from begin on, below end. The line is cut into ranges without gaps, a ring closed by its ends
    struct Range {
        u32 begin;           // +0x00
        u32 end;             // +0x04
        RangeState state;    // +0x08
        u32 reserved0c;
        Range* pPrevInList;  // +0x10: a free one's neighbours in its list (an allocated one's: the user's data, and the
        Range* pNextInList;  // +0x18:  function called with it at the line's end)
        Range* pBefore;      // +0x20: the ranges beside it on the line; a spare one's next spare one
        Range* pAfter;       // +0x28
    };
    static_assert(sizeof(Range) == 0x30);

    /// The ranges' memory: some kept when they are let go
    struct RangePool {
        static constexpr u64 SpareMax = 0x80;

        Range* New();
        void Delete(Range* pRange);

        u64 spareCount;              // +0x00
        MallocCallback mallocFunc;   // +0x08
        CallbackParam* pMallocParam; // +0x10
        FreeCallback freeFunc;       // +0x18
        CallbackParam* pFreeParam;   // +0x20
        Range* pSpare;               // +0x28
    };

    static constexpr u32 ListCount = 0x100;
    /// The chain's last list: the ranges of 256 numbers and more
    static constexpr u8 LastList = 0xff;
    /// The line's numbers
    static constexpr u32 LineEnd = 0x1000000;

    struct Line {
        /// A range of the numbers taken out of the outside one that holds them
        enum class AddResult { Added, OutOfMemory, InUse };
        AddResult Add(u32 begin, u32 end);
        /// Free neighbours joined, and outside ones
        void Coalesce();
        /// A range put first in the list of its length less one; the first one of a list puts the list in the chain
        void LinkFree(Range& range);
        static void UnlinkFree(Range& range);
        static void InsertAfter(Range& range, Range& before);
        static void Remove(Range& range);

        MallocCallback mallocFunc;     // +0x0000: (as the pool of ranges has them)
        CallbackParam* pMallocParam;   // +0x0008
        FreeCallback freeFunc;         // +0x0010
        CallbackParam* pFreeParam;     // +0x0018
        u8 reserved0020[0x800];        // +0x0020: zeroes
        u8 nextList[ListCount];        // +0x0820: the list after each in the chain
        Range lists[ListCount];        // +0x0920: the free lists' heads, each a list's two ends
        RangePool pool;                // +0x3920
        Range ends;                    // +0x3950: before the first range and after the last
        AllocationMode allocationMode; // +0x3980
        u32 reserved3984;
    };
    static_assert(sizeof(Line) == 0x3988);

    Line* m_pNumberLine;                // +0x00
    FreeCallback m_FreeFunc;            // +0x08
    CallbackParam* m_pFreeParam;        // +0x10
    mutable nn::os::MutexType m_Mutex;  // +0x18
    bool m_IsThreadSafe;                // +0x38

    friend struct NumberLineAllocatorLayout;
};

struct NumberLineAllocatorLayout {
    static_assert(NN_OFFSETOF(NumberLineAllocator::Range, pPrevInList) == 0x10);
    static_assert(NN_OFFSETOF(NumberLineAllocator::Range, pAfter) == 0x28);
    static_assert(NN_OFFSETOF(NumberLineAllocator::Line, nextList) == 0x820);
    static_assert(NN_OFFSETOF(NumberLineAllocator::Line, lists) == 0x920);
    static_assert(NN_OFFSETOF(NumberLineAllocator::Line, pool) == 0x3920);
    static_assert(NN_OFFSETOF(NumberLineAllocator::Line, ends) == 0x3950);
    static_assert(NN_OFFSETOF(NumberLineAllocator::Line, allocationMode) == 0x3980);
    static_assert(NN_OFFSETOF(NumberLineAllocator, m_Mutex) == 0x18);
    static_assert(NN_OFFSETOF(NumberLineAllocator, m_IsThreadSafe) == 0x38);
    static_assert(sizeof(NumberLineAllocator) == 0x40);
};

}  // namespace nn::mem
