#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::os {

struct MemoryInfo {
    u64 totalAvailableMemorySize;
    u64 totalUsedMemorySize;   ///< the program, the system's part, the heap and the pages mapped
    u64 totalMemoryHeapSize;
    u64 allocatedMemoryHeapSize;
    u64 programSize;
    u64 totalThreadStackSize;
    int threadCount;
};

/// The heap: the SDK's blocks come out of it
GUEST_REPLACE_SDK() u32 SetMemoryHeapSize(u64 size);
/// A block of the heap, its size rounded up to 2 MB
GUEST_REPLACE_SDK() u32 AllocateMemoryBlock(u64* pOutAddress, u64 size);
GUEST_REPLACE_SDK() u32 AllocateAddressRegion(u64* pOutAddress, u64 size);
GUEST_REPLACE_SDK() u32 FreeAddressRegion(u64 address);
/// Pages mapped in a region: fresh ones read as zero, those mapped already keep what they hold
GUEST_REPLACE_SDK() u32 AllocateMemoryPages(u64 address, u64 size);
GUEST_REPLACE_SDK() u32 FreeMemoryPages(u64 address, u64 size);
GUEST_REPLACE_SDK() void QueryMemoryInfo(MemoryInfo* pOut);
GUEST_ANSWER_SDK(0, "nobody reads the console's crash report") u32 SetDyingMessageRegion(u64 address, u64 size);

}  // namespace nn::os
