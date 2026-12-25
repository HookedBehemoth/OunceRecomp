// C's way to the guest (hos_guest.h), but for the calls of its functions (guest_Call.cpp)
#include "guest/guest_Clock.h"
#include "guest/guest_CodePointers.h"
#include "guest/guest_Crash.h"
#include "guest/guest_FloatingPoint.h"
#include "guest/guest_Memory.h"
#include "guest/guest_Thread.h"
#include "guest/hos_guest.h"
#include "host/host_Clock.h"

using namespace guest;

extern "C" {

// ---- memory ----
uint64_t hos_sys_alloc(uint64_t size, uint64_t align) { return GetMemory().AllocateSystem(size, align != 0 ? align : 1); }
uint64_t hos_region_alloc(uint64_t size, uint64_t align) { return GetMemory().AllocateRegion(size, align); }
void hos_mem_discard(uint64_t addr, uint64_t size) { GetMemory().Discard(addr, size); }
int hos_mapped_range(const void* p, size_t n) { return GetMemory().Contains(reinterpret_cast<uint64_t>(p), n); }
uint64_t hos_mem_resident(void) { return GetMemory().GetResidentSize(); }
int hos_mem_ranges(uint64_t (*out)[3], int cap) {
    std::vector<MemoryRange> ranges(static_cast<size_t>(cap));
    const int count = GetMemory().CopyRanges(ranges.data(), cap);
    for (int i = 0; i < count && i < cap; ++i) {
        const MemoryRange& range = ranges[static_cast<size_t>(i)];
        out[i][0] = range.base, out[i][1] = range.size, out[i][2] = static_cast<uint64_t>(range.kind);
    }
    return count;
}
void hos_memory_regions(uint64_t out[8]) {   // (libs/include/vk/host.h)
    MemoryRange ranges[4];
    GetMemory().CopyRanges(ranges, 4);
    const MemoryRange heap{ranges[1].base, GetMemory().GetHeapCapacity(), MemoryKind::Heap};
    int i = 0;
    for (const MemoryRange& range : {ranges[0], heap, ranges[3], ranges[2]}) {
        out[i++] = range.base;
        out[i++] = range.size;
    }
}
uint64_t hos_program_size(void) { return GetMemory().GetProgramSize(); }
void hos_heap_range(uint64_t* base, uint64_t* size) {
    const MemoryRange& heap = GetMemory().GetHeap();
    *base = heap.base;
    *size = heap.size;
}

// ---- threads ----
HosThread* hos_self(void) { return Thread::Current(); }
GuestContext* hos_ctx(void) { return Thread::CurrentContext(); }
const char* hos_thread_name(const HosThread* t) { return t->GetName(); }
int hos_current_core(uint64_t lr) { return Thread::AskCurrentCore(static_cast<ReturnAddress>(lr)); }
void hos_thread_fp_log(long long present) { LogFpMode(present); }
void hos_backtrace(void) { PrintBacktrace(); }

// ---- time ----
uint64_t hos_ticks(void) { return GetTick(); }
uint64_t hos_tick_read(uint64_t lr) { return GetTick(static_cast<ReturnAddress>(lr)); }
void hos_sleep_logged(int64_t ns, uint64_t lr) { SleepThread(ns, static_cast<ReturnAddress>(lr)); }
int64_t hos_now_ns(void) { return host::NowNs(); }

}  // extern "C"
