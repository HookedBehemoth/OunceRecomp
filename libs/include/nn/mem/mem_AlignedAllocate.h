#pragma once

#include "nn/types.h"
#include "nn/util/util_BitUtil.h"

namespace nn::mem {

/// Memory of a size rounded up to its alignment, and that size (what a memory pool's storage is given)
struct AlignedAllocation {
    void* pMemory = nullptr;
    u64 size = 0;
};

/// The size rounded up to the alignment in its own type (nn::util::AlignUpSaturated: whole pages, the last one's start
/// where the next would pass the type's top), then allocate(that size, the alignment)
template <typename T, typename Allocate>
AlignedAllocation AlignedAllocateWith(T size, u64 alignment, Allocate allocate) {
    const u64 rounded = nn::util::AlignUpSaturated(size, alignment);
    return {allocate(rounded, alignment), rounded};
}

/// From a heap of Alloc(size, s32 alignment) (agl's scratch heap): its Alloc's failure as it has it
template <typename Heap, typename T>
AlignedAllocation AlignedAllocate(Heap& heap, T size, u64 alignment) {
    return AlignedAllocateWith(size, alignment,
                               [&](u64 rounded, u64 align) { return heap.Alloc(rounded, static_cast<s32>(align)); });
}

}  // namespace nn::mem
