#include "nn/os/os_Memory.h"

#include <cstring>

#include "guest/guest_Memory.h"
#include "guest/guest_Trace.h"
#include "host/host_Log.h"
#include "nn/util/util_BitUtil.h"
#include "ounce/ounce_SettingKeys.h"

namespace nn::os {

namespace {

constexpr u32 kResultOutOfMemory = 0x1A01, kResultKernelOutOfMemory = 0xCA01;
constexpr u64 kBlockSize = 0x200000, kRegionAlignment = 0x10000, kPageSize = 0x1000;

using Hex = unsigned long long;

}  // namespace

u32 SetMemoryHeapSize(u64 size) {
    guest::TraceCall("SetMemoryHeapSize", size);
    guest::Memory& memory = guest::GetMemory();
    if (!memory.ResizeHeap(size)) {
        host::Log("SetMemoryHeapSize(%#llx): exceeds heap capacity %#llx", Hex{size}, Hex{memory.GetHeapCapacity()});
        return kResultKernelOutOfMemory;
    }
    host::Log("heap: %llu MB at %#llx", Hex{size >> 20}, Hex{memory.GetHeap().base});
    return 0;
}

u32 AllocateMemoryBlock(u64* pOutAddress, u64 size) {
    guest::TraceCall("AllocateMemoryBlock", pOutAddress, size);
    const u64 rounded = nn::util::AlignUp(size, kBlockSize);
    const u64 address = guest::GetMemory().AllocateHeapBlock(rounded);
    if (address == 0) {
        host::Log("AllocateMemoryBlock(%#llx): heap exhausted", Hex{rounded});
        return kResultOutOfMemory;
    }
    *pOutAddress = address;
    return 0;
}

u32 AllocateAddressRegion(u64* pOutAddress, u64 size) {
    guest::TraceCall("AllocateAddressRegion", pOutAddress, size);
    *pOutAddress = guest::GetMemory().AllocateRegion(size, kRegionAlignment);
    return 0;
}
u32 FreeAddressRegion(u64 address) {
    guest::TraceCall("FreeAddressRegion", address);
    guest::GetMemory().FreeRegion(address);
    return 0;
}

u32 AllocateMemoryPages(u64 address, u64 size) {
    guest::TraceCall("AllocateMemoryPages", address, size);
    static const bool s_IsAllZeroed = host::GetSettings().Get(ounce::setting::ZERO_ALL_PAGES);
    guest::GetMemory().Commit(address, size);
    guest::GetMemory().NotePages(address, size, true);
    if (s_IsAllZeroed && size != 0) std::memset(reinterpret_cast<void*>(address), 0, size);
    return 0;
}
u32 FreeMemoryPages(u64 address, u64 size) {
    guest::TraceCall("FreeMemoryPages", address, size);
    const u64 begin = nn::util::AlignUp(address, kPageSize), end = nn::util::AlignDown(address + size, kPageSize);
    if (end > begin) host::DiscardPages(reinterpret_cast<void*>(begin), end - begin);
    guest::GetMemory().NotePages(address, size, false);
    return 0;
}

void QueryMemoryInfo(MemoryInfo* pOut) {
    guest::TraceCall("QueryMemoryInfo", pOut);
    guest::Memory& memory = guest::GetMemory();
    pOut->totalAvailableMemorySize = memory.GetTotalSize();
    pOut->totalUsedMemorySize = memory.GetUsedSize(false);
    pOut->totalMemoryHeapSize = memory.GetHeap().size;
    pOut->allocatedMemoryHeapSize = memory.GetHeapUsed();
    pOut->programSize = memory.GetProgramSize();
    pOut->totalThreadStackSize = 0;
    pOut->threadCount = 1;
}

}  // namespace nn::os
