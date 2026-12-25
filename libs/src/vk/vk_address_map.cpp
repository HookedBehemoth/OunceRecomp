#include "vk_address_map.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <vector>

#include "host.h"
#include "host/host_Mutex.h"
#include "rx_nvn.h"

namespace vk {
namespace {

constexpr uint64_t kBase = 0x40000000;
constexpr uint64_t kAlignment = 0x10000;
/// No CPU memory lies below
constexpr uint64_t kLowestCpu = 0x10000;

constexpr uint64_t AlignUp(uint64_t value) { return (value + kAlignment - 1) & ~(kAlignment - 1); }

host::ReaderWriterLock s_Lock;
// (never destroyed: threads look addresses up until the process ends)
std::vector<AddressRange>& s_ByGpu = *new std::vector<AddressRange>;
std::vector<AddressRange>& s_ByCpu = *new std::vector<AddressRange>;
/// For each of s_ByCpu, where the ranges up to it end at most: pools lie in other pools' memory
std::vector<uint64_t>& s_Reach = *new std::vector<uint64_t>;
uint64_t s_Next = kBase;
/// Another number after each change: the threads' caches are of one
std::atomic<uint32_t> s_Generation{1};
std::atomic<uint64_t> s_NextVirtual{kVirtualBase};

/// The last ranges a thread found
struct Cache {
    uint32_t generation = 0;
    uint32_t next = 0;
    AddressRange ranges[4];
};
thread_local Cache t_Cache;

using Iterator = std::vector<AddressRange>::iterator;

bool Holds(uint64_t begin, uint64_t size, uint64_t address) { return address >= begin && address - begin < size; }

Iterator FirstByGpu(uint64_t gpu) {
    return std::lower_bound(s_ByGpu.begin(), s_ByGpu.end(), gpu, [](const AddressRange& r, uint64_t at) { return r.gpu < at; });
}
Iterator FirstByCpu(uint64_t cpu) {
    return std::lower_bound(s_ByCpu.begin(), s_ByCpu.end(), cpu, [](const AddressRange& r, uint64_t at) { return r.cpu < at; });
}
/// The range's entry in the CPU addresses' order (ranges may begin at the same one)
Iterator EntryByCpu(const AddressRange& range) {
    return std::find_if(FirstByCpu(range.cpu), s_ByCpu.end(), [&](const AddressRange& r) { return r.gpu == range.gpu; });
}

void UpdateReach(Iterator from) {
    s_Reach.resize(s_ByCpu.size());
    for (size_t i = static_cast<size_t>(from - s_ByCpu.begin()); i < s_ByCpu.size(); ++i) {
        const uint64_t end = s_ByCpu[i].cpu + s_ByCpu[i].size;
        s_Reach[i] = i != 0 ? std::max(s_Reach[i - 1], end) : end;
    }
}
void InsertByCpu(const AddressRange& range) { UpdateReach(s_ByCpu.insert(FirstByCpu(range.cpu), range)); }
void EraseByCpu(const AddressRange& range) { UpdateReach(s_ByCpu.erase(EntryByCpu(range))); }

/// The first gap of the span between the ranges, once the addresses were all given (0: none)
uint64_t FindGap(uint64_t span) {
    uint64_t at = kBase;
    for (const AddressRange& range : s_ByGpu) {
        if (range.gpu > at && range.gpu - at >= span) return at;
        at = std::max(at, AlignUp(range.gpu + range.size));
    }
    return at < kAddressLimit && kAddressLimit - at >= span ? at : 0;
}

/// The range that holds a GPU address, if the thread found it since the last change
bool FindInCache(uint64_t gpu, AddressRange& out) {
    const Cache& cache = t_Cache;
    if (cache.generation != s_Generation.load(std::memory_order_acquire)) return false;
    for (const AddressRange& range : cache.ranges) {
        if (!Holds(range.gpu, range.size, gpu)) continue;
        out = range;
        return true;
    }
    return false;
}

/// The range that holds a GPU address (s_Lock held)
bool FindByGpuLocked(uint64_t gpu, AddressRange& out) {
    if (gpu < kBase || gpu >= kVirtualBase) return false;
    if (FindInCache(gpu, out)) return true;
    Cache& cache = t_Cache;
    const uint32_t generation = s_Generation.load(std::memory_order_acquire);
    const Iterator after = FirstByGpu(gpu + 1);
    if (after == s_ByGpu.begin() || after[-1].cpu == 0 || !Holds(after[-1].gpu, after[-1].size, gpu)) return false;
    out = after[-1];
    if (cache.generation != generation) {
        cache = Cache{};
        cache.generation = generation;
    }
    cache.ranges[cache.next++ % std::size(cache.ranges)] = out;
    return true;
}

bool FindByGpu(uint64_t gpu, AddressRange& out) {
    if (FindInCache(gpu, out)) return true;
    host::ScopedReadLock lock(s_Lock);
    return FindByGpuLocked(gpu, out);
}

/// One call of copy for each part of the bytes that lies in one pool. A pool that ends meanwhile waits for it, before its
/// memory is another's (ForgetCpuMemory)
template <typename Copy>
bool ForParts(uint64_t gpu, uint64_t size, Copy copy) {
    host::ScopedReadLock lock(s_Lock);
    for (uint64_t done = 0; done != size;) {
        AddressRange range;
        if (!FindByGpuLocked(gpu + done, range)) return false;
        const uint64_t offset = gpu + done - range.gpu;
        const uint64_t part = std::min(size - done, range.size - offset);
        copy(reinterpret_cast<uint8_t*>(range.cpu + offset), done, part);
        done += part;
    }
    return true;
}

}  // namespace

uint64_t ReserveAddresses(uint64_t cpu, uint64_t size) {
    const uint64_t span = std::max(AlignUp(size), kAlignment);
    uint64_t gpu = 0;
    {
        host::ScopedWriteLock lock(s_Lock);
        if (s_Next <= kAddressLimit && span <= kAddressLimit - s_Next) {
            gpu = s_Next;
            s_Next += span;
        } else {
            gpu = FindGap(span);
        }
        if (gpu != 0) {
            const AddressRange range{gpu, cpu, size, false};
            s_ByGpu.insert(FirstByGpu(gpu), range);
            InsertByCpu(range);
            s_Generation.fetch_add(1, std::memory_order_release);
        }
    }
    if (gpu == 0) hos_fatal(nullptr, "out of 39-bit GPU addresses for %#llx bytes", static_cast<unsigned long long>(size));
    return gpu;
}

void ForgetCpuMemory(uint64_t gpu) {
    host::ScopedWriteLock lock(s_Lock);
    const Iterator range = FirstByGpu(gpu);
    if (range == s_ByGpu.end() || range->gpu != gpu || range->cpu == 0) return;
    EraseByCpu(*range);
    range->cpu = 0;
    range->isMapped = false;
    s_Generation.fetch_add(1, std::memory_order_release);
}

void ReleaseAddresses(uint64_t gpu) {
    host::ScopedWriteLock lock(s_Lock);
    const Iterator range = FirstByGpu(gpu);
    if (range == s_ByGpu.end() || range->gpu != gpu) return;
    if (range->cpu != 0) EraseByCpu(*range);
    s_ByGpu.erase(range);
    s_Generation.fetch_add(1, std::memory_order_release);
}

void RetargetAddresses(uint64_t gpu, uint64_t cpu) {
    {
        host::ScopedWriteLock lock(s_Lock);
        const Iterator range = FirstByGpu(gpu);
        if (range != s_ByGpu.end() && range->gpu == gpu) {
            EraseByCpu(*range);
            range->cpu = cpu;
            range->isMapped = true;
            InsertByCpu(*range);
            s_Generation.fetch_add(1, std::memory_order_release);
            return;
        }
    }
    hos_fatal(nullptr, "retarget of GPU address %#llx, which no reservation starts at", static_cast<unsigned long long>(gpu));
}

uint64_t ReserveVirtualAddresses(uint64_t size) { return s_NextVirtual.fetch_add(size + kVirtualTail, std::memory_order_relaxed); }

bool FindAddressRange(uint64_t cpu, AddressRange* pOut) {
    if (cpu < kLowestCpu) return false;
    host::ScopedReadLock lock(s_Lock);
    // (pools may lie in another one's memory: the ones that begin last are asked first)
    for (size_t i = static_cast<size_t>(FirstByCpu(cpu + 1) - s_ByCpu.begin()); i-- != 0 && s_Reach[i] > cpu;) {
        if (!Holds(s_ByCpu[i].cpu, s_ByCpu[i].size, cpu)) continue;
        *pOut = s_ByCpu[i];
        return true;
    }
    return false;
}

uint64_t GetGpuAddress(uint64_t cpu) {
    AddressRange range;
    return FindAddressRange(cpu, &range) ? range.gpu + (cpu - range.cpu) : 0;
}

uint8_t* GetCpuPointer(uint64_t gpu) {
    AddressRange range;
    return FindByGpu(gpu, range) ? reinterpret_cast<uint8_t*>(range.cpu + (gpu - range.gpu)) : nullptr;
}

uint64_t GetContiguousSize(uint64_t gpu, uint64_t size) {
    AddressRange range;
    return FindByGpu(gpu, range) ? std::min(size, range.size - (gpu - range.gpu)) : 0;
}

bool ReadBytes(uint64_t gpu, uint8_t* pOut, uint64_t size) {
    return ForParts(gpu, size, [&](const uint8_t* pMemory, uint64_t done, uint64_t part) {
        std::memcpy(pOut + done, pMemory, part);
    });
}

bool WriteBytes(uint64_t gpu, const uint8_t* pData, uint64_t size) {
    return ForParts(gpu, size, [&](uint8_t* pMemory, uint64_t done, uint64_t part) {
        std::memcpy(pMemory, pData + done, part);
    });
}

size_t ListAddressRanges(std::span<AddressRange> out) {
    host::ScopedReadLock lock(s_Lock);
    size_t count = 0;
    for (const AddressRange& range : s_ByGpu) {
        if (range.cpu == 0) continue;
        if (count < out.size()) out[count] = range;
        ++count;
    }
    return count;
}

size_t ListMappedRanges(std::span<AddressRange> out) {
    host::ScopedReadLock lock(s_Lock);
    size_t count = 0;
    for (const AddressRange& range : s_ByCpu) {
        if (!range.isMapped) continue;
        if (count < out.size()) out[count] = range;
        ++count;
    }
    return count;
}

}  // namespace vk

// ---- for the runtime's C (rx_nvn.h) ----

static_assert(sizeof(nvn_address_range) == sizeof(vk::AddressRange) &&
              offsetof(nvn_address_range, is_mapped) == offsetof(vk::AddressRange, isMapped));

extern "C" {
uint64_t nvn_address_reserve(uint64_t cpu, uint64_t size) { return vk::ReserveAddresses(cpu, size); }
uint64_t nvn_address_reserve_virtual(uint64_t size) { return vk::ReserveVirtualAddresses(size); }
void nvn_address_release(uint64_t gpu) { vk::ReleaseAddresses(gpu); }
void nvn_address_retarget(uint64_t gpu, uint64_t cpu) { vk::RetargetAddresses(gpu, cpu); }
uint8_t* nvn_gpu_host(uint64_t gpu) { return vk::GetCpuPointer(gpu); }
uint64_t nvn_cpu_to_gpu(uint64_t cpu) { return vk::GetGpuAddress(cpu); }
size_t nvn_gpu_maps_list(nvn_address_range* out, size_t cap) {
    return vk::ListAddressRanges({reinterpret_cast<vk::AddressRange*>(out), cap});
}
size_t nvn_gpu_mapped_list(nvn_address_range* out, size_t cap) {
    return vk::ListMappedRanges({reinterpret_cast<vk::AddressRange*>(out), cap});
}
}
