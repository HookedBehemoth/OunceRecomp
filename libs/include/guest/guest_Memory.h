#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "host/host_Memory.h"
#include "host/host_Mutex.h"

/// The guest's memory. An address the game sees is the PC's own: there is no window and no translation.
namespace guest {

enum class MemoryKind : uint32_t {
    Image,         ///< the program, relocated
    Heap,          ///< nn::os::SetMemoryHeapSize's
    System,        ///< the main thread's stack, the threads' local memory, objects the host makes for the game
    VirtualHeap,   ///< the range that the game's virtual-address heap maps pages in (svcGetInfo 29, 30)
    Region,        ///< nn::os::AllocateAddressRegion's, and the stacks of the host's calls
};
struct MemoryRange {
    uint64_t base;
    uint64_t size;
    MemoryKind kind;

    constexpr bool Contains(uint64_t address) const { return address >= base && address - base < size; }
};

/// What the memory report says of it (the PC's resident bytes, by mincore)
struct MemoryFigures {
    uint64_t handedOut;   ///< the program, the system's part, the heap and the regions, whole
    uint64_t pages;       ///< mapped by the game outside the heap
    uint64_t usedSystem;  ///< of the system's part (AllocateSystem)
    uint64_t residentProgram, residentSystem, residentVirtualHeap, residentHeap, residentRegions;
};

class FixedAddresses;

class Memory {
public:
    constexpr Memory() = default;
    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;

    /// Before the game runs: the image ends at `imageEnd` (the console's address)
    void Initialize(uint64_t imageEnd);

    // What the game is told
    uint64_t GetTotalSize() const { return m_TotalSize; }
    void AddTotalSize(uint64_t size) { m_TotalSize += size; }
    uint64_t GetProgramSize() const { return m_ProgramSize; }
    const MemoryRange& GetHeap() const { return m_HeapRange; }
    uint64_t GetHeapCapacity() const { return m_Heap.GetSize(); }
    const MemoryRange& GetSystem() const { return m_SystemRange; }
    const MemoryRange& GetVirtualHeap() const { return m_VirtualHeapRange; }
    /// The memory in use as the console's kernel counts it: the program, the system's part, the heap whole and the pages
    /// mapped outside it. With mem.real_used off, what the host answered before it counted pages: `isKernel` tells its two
    /// answers apart (svcGetInfo's, nn::os::QueryMemoryInfo's)
    uint64_t GetUsedSize(bool isKernel);

    /// Zeroed and never freed; ends the process when the system's part is full
    uint64_t AllocateSystem(uint64_t size, uint64_t alignment);
    uint64_t GetSystemLeft();
    /// A mapping of its own, zeroed; ends the process when there is none
    uint64_t AllocateRegion(uint64_t size, uint64_t alignment);
    void FreeRegion(uint64_t base);
    /// The thread of that id asks for no more regions. Those it has stay
    void ForgetThread(uint64_t id);
    /// False: more than the heap can hold. What it loses reads as zero if it grows again
    bool ResizeHeap(uint64_t size);
    /// The next `size` bytes of the heap; 0 when it has none left
    uint64_t AllocateHeapBlock(uint64_t size);
    uint64_t GetHeapUsed() const { return m_HeapUsed; }

    /// Pages of the guest's memory made usable before they are touched (Windows); ends the process when the PC has none
    void Commit(uint64_t address, uint64_t size);
    /// The whole pages in the range read as zero again, unless mem.keep_freed_pages
    void Discard(uint64_t address, uint64_t size);
    /// The game mapped or unmapped pages in a region or the virtual heap. A page counts once however often it is mapped; a
    /// map takes every page it touches, an unmap those it covers whole, as Discard does
    void NotePages(uint64_t address, uint64_t size, bool isMapped);

    /// The range that holds the address
    std::optional<MemoryRange> Find(uint64_t address);
    /// The whole of [address, address + size) is the guest's
    bool Contains(uint64_t address, size_t size);
    /// Every range, the regions last: how many there are, at most `capacity` of them written
    int CopyRanges(MemoryRange* pOut, int capacity);
    uint64_t GetResidentSize();
    MemoryFigures GetFigures();

private:
    struct Region {
        host::Mapping mapping;
        std::unique_ptr<uint8_t[]> pages;   ///< a bit a page the game mapped; made at its first
    };

    host::Mapping Reserve(uint64_t fixedAddress, size_t size, size_t alignment, const char* pWhat);
    Region* FindRegion(uint64_t address, size_t size);
    uint64_t GetResidentHeapSize() const;

    host::Mutex m_Mutex;   ///< the regions, the pages and what is used of the system's part and of the heap
    host::Mapping m_System, m_Heap;
    Region m_VirtualHeap;
    MemoryRange m_SystemRange{0, 0, MemoryKind::System};
    MemoryRange m_HeapRange{0, 0, MemoryKind::Heap};   ///< its size: what the game set
    MemoryRange m_VirtualHeapRange{0, 0, MemoryKind::VirtualHeap};
    uint64_t m_TotalSize = 0;
    uint64_t m_ProgramSize = 0;
    uint64_t m_SystemUsed = 0;
    uint64_t m_HeapUsed = 0;
    uint64_t m_MappedPages = 0;   ///< in bytes
    std::vector<Region> m_Regions;
    FixedAddresses* m_pFixed = nullptr;   ///< mem.fixed: the addresses are the same each run
};

/// The process's
Memory& GetMemory();

}  // namespace guest
