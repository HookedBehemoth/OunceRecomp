#include "guest/guest_Memory.h"

#include <algorithm>
#include <cstring>
#include <new>

#include "guest/guest_Thread.h"
#include "guest_FixedAddresses.h"
#include "guest_Image.h"
#include "host/host_Log.h"
#include "ounce/ounce_SettingKeys.h"

namespace guest {

namespace {

using host::GetSettings;
namespace setting = ounce::setting;

constexpr uint64_t kPageSize = 0x1000;
constexpr uint64_t kSystemSize = uint64_t{96} << 20;
constexpr uint64_t kVirtualHeapSize = uint64_t{32} << 30;
constexpr uint64_t kLeastHeapCapacity = uint64_t{16} << 30;
constexpr uint64_t kLargePageSize = 0x200000;
/// What the console's system uses of an application's memory: the main thread's stack, TLS, the SDK's own
constexpr uint64_t kSystemUsed = uint64_t{16} << 20;

/// (never destroyed: the game's threads run until the process has ended)
[[clang::no_destroy]] constinit Memory s_Memory;

constexpr unsigned long long ToMegabytes(uint64_t size) { return size >> 20; }

/// [address, address + size) in the range; the range's end counts as in it, with nothing after it
constexpr bool Holds(uint64_t base, uint64_t rangeSize, uint64_t address, uint64_t size) {
    return base != 0 && rangeSize != 0 && address >= base && address - base <= rangeSize && size <= rangeSize - (address - base);
}
uint64_t GetBase(const host::Mapping& mapping) { return reinterpret_cast<uint64_t>(mapping.GetData()); }
bool Holds(const host::Mapping& mapping, uint64_t address, uint64_t size) { return Holds(GetBase(mapping), mapping.GetSize(), address, size); }
bool Holds(const MemoryRange& range, uint64_t address, uint64_t size) { return Holds(range.base, range.size, address, size); }

uint64_t GetImageBase() { return reinterpret_cast<uint64_t>(hos_image_mem); }

}  // namespace

Memory& GetMemory() { return s_Memory; }

host::Mapping Memory::Reserve(uint64_t fixedAddress, size_t size, size_t alignment, const char* pWhat) {
    const bool isFixed = m_pFixed && fixedAddress != 0;
    host::Result<host::Mapping> result = isFixed ? host::Mapping::ReserveAt(fixedAddress, size) : host::Mapping::Reserve(size, alignment);
    if (!result && isFixed) {
        host::Fatal("mem: the fixed address %#llx (%#zx bytes) is taken (mem.fixed=0 lets the system choose)",
                    static_cast<unsigned long long>(fixedAddress), size);
    }
    if (!result) host::Fatal("mem: cannot reserve %s (%#zx bytes, alignment %#zx)", pWhat, size, alignment);
    return std::move(*result);
}

void Memory::Initialize(uint64_t imageEnd) {
    m_ProgramSize = imageEnd - hos_image_base;
    // (an application's budget on a Switch 2 of 12 GB, unless the setting names one)
    const uint64_t megabytes = static_cast<uint64_t>(GetSettings().Get(setting::MEMORY_MB));
    m_TotalSize = (megabytes != 0 ? megabytes : 9809) << 20;
    if (GetSettings().Get(setting::FIXED_ADDRESSES)) m_pFixed = new FixedAddresses;

    m_System = Reserve(FixedAddresses::kSystem, kSystemSize, kPageSize, "the system region");
    m_SystemRange = {GetBase(m_System), m_System.GetSize(), MemoryKind::System};
    Commit(m_SystemRange.base, m_SystemRange.size);
    m_Heap = Reserve(FixedAddresses::kHeap, std::max(m_TotalSize, kLeastHeapCapacity), kLargePageSize, "the heap");
    m_HeapRange.base = GetBase(m_Heap);
    m_VirtualHeap.mapping = Reserve(FixedAddresses::kVirtualHeap, kVirtualHeapSize, kLargePageSize, "the virtual heap");
    m_VirtualHeapRange = {GetBase(m_VirtualHeap.mapping), m_VirtualHeap.mapping.GetSize(), MemoryKind::VirtualHeap};
}

Memory::Region* Memory::FindRegion(uint64_t address, size_t size) {
    for (Region& region : m_Regions) {
        if (Holds(region.mapping, address, size)) return &region;
    }
    return nullptr;
}

void Memory::Commit(uint64_t address, uint64_t size) {
    if (size == 0) return;
    const auto commit = [&](host::Mapping& mapping) {
        if (mapping.Commit(address - GetBase(mapping), size) == host::Error::None) return;
        host::Fatal("mem: %#llx bytes at %#llx cannot be committed (the system's commit limit: RAM and page file)",
                    static_cast<unsigned long long>(size), static_cast<unsigned long long>(address));
    };
    for (host::Mapping* pMapping : {&m_Heap, &m_VirtualHeap.mapping, &m_System}) {
        if (Holds(*pMapping, address, size)) return commit(*pMapping);
    }
    const host::ScopedLock lock(m_Mutex);
    if (Region* pRegion = FindRegion(address, size)) commit(pRegion->mapping);
}

void Memory::Discard(uint64_t address, uint64_t size) {
    static const bool s_IsKept = GetSettings().Get(setting::KEEP_FREED_PAGES);
    if (size != 0 && !s_IsKept) host::DiscardPages(reinterpret_cast<void*>(address), size);
}

bool Memory::Contains(uint64_t address, size_t size) {
    if (address == 0) return false;
    if (Holds(GetImageBase(), m_ProgramSize, address, size)) return true;
    if (Holds(m_Heap, address, size) || Holds(m_VirtualHeapRange, address, size) || Holds(m_SystemRange, address, size)) return true;
    const host::ScopedLock lock(m_Mutex);
    return FindRegion(address, size) != nullptr;
}

std::optional<MemoryRange> Memory::Find(uint64_t address) {
    const MemoryRange image{GetImageBase(), m_ProgramSize, MemoryKind::Image};
    for (const MemoryRange& range : {image, m_HeapRange, m_SystemRange, m_VirtualHeapRange}) {
        if (range.Contains(address)) return range;
    }
    const host::ScopedLock lock(m_Mutex);
    for (const Region& region : m_Regions) {
        const MemoryRange range{GetBase(region.mapping), region.mapping.GetSize(), MemoryKind::Region};
        if (range.Contains(address)) return range;
    }
    return std::nullopt;
}

int Memory::CopyRanges(MemoryRange* pOut, int capacity) {
    int count = 0;
    const auto add = [&](const MemoryRange& range) {
        if (count < capacity) pOut[count] = range;
        ++count;
    };
    add({GetImageBase(), m_ProgramSize, MemoryKind::Image});
    add(m_HeapRange);
    add(m_SystemRange);
    add(m_VirtualHeapRange);
    const host::ScopedLock lock(m_Mutex);
    for (const Region& region : m_Regions) add({GetBase(region.mapping), region.mapping.GetSize(), MemoryKind::Region});
    return count;
}

uint64_t Memory::GetResidentHeapSize() const {
    return host::GetResidentSize(m_Heap.GetData(), std::min<uint64_t>(m_HeapRange.size, m_Heap.GetSize()));
}

uint64_t Memory::GetResidentSize() {
    uint64_t size = GetResidentHeapSize() + m_System.GetResidentSize() + m_VirtualHeap.mapping.GetResidentSize();
    const host::ScopedLock lock(m_Mutex);
    for (const Region& region : m_Regions) size += region.mapping.GetResidentSize();
    return size;
}

MemoryFigures Memory::GetFigures() {
    MemoryFigures figures{};
    figures.residentProgram = host::GetResidentSize(hos_image_mem, m_ProgramSize & ~(kPageSize - 1));
    figures.residentSystem = m_System.GetResidentSize();
    figures.residentVirtualHeap = m_VirtualHeap.mapping.GetResidentSize();
    figures.residentHeap = GetResidentHeapSize();
    std::vector<MemoryRange> regions;
    {
        const host::ScopedLock lock(m_Mutex);
        figures.pages = m_MappedPages;
        figures.usedSystem = m_SystemUsed;
        regions.reserve(m_Regions.size());
        for (const Region& region : m_Regions) regions.push_back({GetBase(region.mapping), region.mapping.GetSize(), MemoryKind::Region});
    }
    // (looked at outside the lock: the regions are 13 GB of addresses in play. One freed meanwhile only answers 0)
    figures.handedOut = m_ProgramSize + m_SystemRange.size + m_HeapRange.size;
    for (const MemoryRange& region : regions) {
        figures.handedOut += region.size;
        figures.residentRegions += host::GetResidentSize(reinterpret_cast<void*>(region.base), region.size);
    }
    return figures;
}

void Memory::NotePages(uint64_t address, uint64_t size, bool isMapped) {
    constexpr uint64_t kMask = kPageSize - 1;
    const uint64_t begin = isMapped ? address & ~kMask : (address + kMask) & ~kMask;
    const uint64_t end = isMapped ? (address + size + kMask) & ~kMask : (address + size) & ~kMask;
    if (size == 0 || end <= begin) return;
    const host::ScopedLock lock(m_Mutex);
    // (the heap counts whole, by its size: pages mapped in it are in none of these)
    Region* pRegion = Holds(m_VirtualHeap.mapping, begin, end - begin) ? &m_VirtualHeap : FindRegion(begin, end - begin);
    if (!pRegion) return;
    if (!pRegion->pages) {
        if (!isMapped) return;
        const size_t pages = pRegion->mapping.GetSize() / kPageSize;
        pRegion->pages.reset(new (std::nothrow) uint8_t[(pages + 7) / 8]());
        if (!pRegion->pages) host::Fatal("mem: no memory for the page map of a %llu MB region", ToMegabytes(pRegion->mapping.GetSize()));
    }
    const uint64_t base = GetBase(pRegion->mapping);
    for (uint64_t page = (begin - base) / kPageSize; page < (end - base) / kPageSize; ++page) {
        uint8_t& byte = pRegion->pages[page / 8];
        const uint8_t bit = static_cast<uint8_t>(1u << (page % 8));
        if (((byte & bit) != 0) == isMapped) continue;
        byte ^= bit;
        m_MappedPages += isMapped ? kPageSize : -kPageSize;
    }
}

uint64_t Memory::GetUsedSize(bool isKernel) {
    static const bool s_IsReal = GetSettings().Get(setting::MEM_REAL_USED);
    if (!s_IsReal) return m_ProgramSize + (isKernel ? m_HeapRange.size : kSystemUsed);
    const host::ScopedLock lock(m_Mutex);
    return m_ProgramSize + kSystemUsed + m_HeapRange.size + m_MappedPages;
}

uint64_t Memory::AllocateSystem(uint64_t size, uint64_t alignment) {
    uint64_t offset;
    {
        const host::ScopedLock lock(m_Mutex);
        offset = (m_SystemUsed + alignment - 1) & ~(alignment - 1);
        if (offset + size > m_SystemRange.size) host::Fatal("system region exhausted (%#llx bytes asked)", static_cast<unsigned long long>(size));
        m_SystemUsed = offset + size;
    }
    std::memset(reinterpret_cast<void*>(m_SystemRange.base + offset), 0, size);
    return m_SystemRange.base + offset;
}

uint64_t Memory::GetSystemLeft() {
    const host::ScopedLock lock(m_Mutex);
    return m_SystemRange.size - m_SystemUsed;
}

uint64_t Memory::AllocateRegion(uint64_t size, uint64_t alignment) {
    alignment = std::max(alignment, kPageSize);
    size = (size + kPageSize - 1) & ~(kPageSize - 1);
    uint64_t fixedAddress = 0;   // (0: the system chooses)
    if (m_pFixed) {
        const Thread* pSelf = Thread::Current();
        const host::ScopedLock lock(m_Mutex);
        fixedAddress = m_pFixed->Take(pSelf ? pSelf->GetId() : 0, pSelf ? pSelf->GetName() : "(host)", size, alignment);
    }
    host::Mapping mapping = Reserve(fixedAddress, size, alignment, "an address region");
    if (mapping.Commit(0, mapping.GetSize()) != host::Error::None) {
        host::Fatal("address region allocation failed (%#llx bytes, alignment %#llx)", static_cast<unsigned long long>(size),
                    static_cast<unsigned long long>(alignment));
    }
    const uint64_t base = GetBase(mapping);
    const host::ScopedLock lock(m_Mutex);
    m_Regions.push_back({std::move(mapping), nullptr});
    return base;
}

void Memory::ForgetThread(uint64_t id) {
    if (!m_pFixed) return;
    const host::ScopedLock lock(m_Mutex);
    m_pFixed->Forget(id);
}

void Memory::FreeRegion(uint64_t base) {
    Region freed;   // (unmapped outside the lock)
    const host::ScopedLock lock(m_Mutex);
    const auto at = std::ranges::find_if(m_Regions, [&](const Region& region) { return GetBase(region.mapping) == base; });
    if (at == m_Regions.end()) return;
    freed = std::move(*at);
    if (&*at != &m_Regions.back()) *at = std::move(m_Regions.back());
    m_Regions.pop_back();
    if (!freed.pages) return;
    for (size_t i = 0; i < (freed.mapping.GetSize() / kPageSize + 7) / 8; ++i) {
        m_MappedPages -= static_cast<uint64_t>(std::popcount(freed.pages[i])) * kPageSize;
    }
}

bool Memory::ResizeHeap(uint64_t size) {
    if (size > m_Heap.GetSize()) return false;
    const uint64_t old = m_HeapRange.size;
    if (size < old) {
        std::memset(reinterpret_cast<void*>(m_HeapRange.base + size), 0, old - size);
        Discard(m_HeapRange.base + size, old - size);
    } else if (size > old && m_Heap.Commit(old, size - old) != host::Error::None) {
        return false;
    }
    m_HeapRange.size = size;
    return true;
}

uint64_t Memory::AllocateHeapBlock(uint64_t size) {
    const host::ScopedLock lock(m_Mutex);
    if (m_HeapUsed + size > m_HeapRange.size) return 0;
    return m_HeapRange.base + std::exchange(m_HeapUsed, m_HeapUsed + size);
}

}  // namespace guest
