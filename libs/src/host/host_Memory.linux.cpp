#include "host/host_Memory.h"

#include <cerrno>
#include <cstdio>
#include <memory>
#include <sys/mman.h>
#include <sys/sysinfo.h>
#include <unistd.h>

#include "host_PageWatch.h"
#include "host_SystemError.h"

namespace host {

namespace {

int ToSystem(Protection protection) {
    return (Allows(protection, Protection::Read) ? PROT_READ : 0) |
           (Allows(protection, Protection::Write) ? PROT_WRITE | PROT_READ : 0) |
           (Allows(protection, Protection::Execute) ? PROT_EXEC : 0);
}

constexpr uintptr_t RoundUp(uintptr_t value, uintptr_t alignment) { return (value + alignment - 1) & ~(alignment - 1); }

void KeepOutOfHugePagesAndDumps(void* pAllocation, size_t size) {
    madvise(pAllocation, size, MADV_NOHUGEPAGE);
    madvise(pAllocation, size, MADV_DONTDUMP);
}

}  // namespace

size_t GetPageSize() {
    static const size_t s_Size = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    return s_Size;
}

Error ProtectMemory(void* pAddress, size_t size, Protection protection) {
    const uintptr_t page = GetPageSize(), address = reinterpret_cast<uintptr_t>(pAddress);
    const uintptr_t begin = address & ~(page - 1), end = RoundUp(address + size, page);
    return mprotect(reinterpret_cast<void*>(begin), end - begin, ToSystem(protection)) != 0 ? GetLastSystemError() : Error::None;
}

Error GetResidentPages(const void* pAddress, size_t size, uint8_t* pOut) {
    return mincore(const_cast<void*>(pAddress), size, pOut) != 0 ? GetLastSystemError() : Error::None;
}

MemoryUse GetMemoryUse() {   // (/proc/self/status: its counters cost nothing to read)
    MemoryUse use{};
    FILE* pFile = std::fopen("/proc/self/status", "r");
    if (!pFile) return use;
    const struct {
        const char* pFormat;
        uint64_t* pBytes;
    } fields[] = {{"VmRSS: %llu", &use.resident},
                  {"RssAnon: %llu", &use.privateBytes},
                  {"RssFile: %llu", &use.fileBytes},
                  {"RssShmem: %llu", &use.sharedBytes}};
    char line[256];
    while (std::fgets(line, sizeof(line), pFile)) {
        for (const auto& field : fields) {
            unsigned long long kilobytes;
            if (std::sscanf(line, field.pFormat, &kilobytes) == 1) *field.pBytes = kilobytes << 10;
        }
    }
    std::fclose(pFile);
    return use;
}

Result<MachineMemory> GetMachineMemory() {
    struct sysinfo info;
    if (sysinfo(&info) != 0) return GetLastSystemError();
    return MachineMemory{static_cast<uint64_t>(info.totalram) * info.mem_unit, static_cast<uint64_t>(info.totalswap) * info.mem_unit};
}

Result<Mapping> Mapping::Reserve(size_t size, size_t alignment) {
    if (size == 0 || alignment == 0 || (alignment & (alignment - 1)) != 0) return Error::Invalid;
    if (alignment < kMemoryPageSize) alignment = kMemoryPageSize;
    if (size > SIZE_MAX - (kMemoryPageSize - 1)) return Error::Invalid;
    const size_t rounded = RoundUp(size, kMemoryPageSize);
    if (rounded > SIZE_MAX - alignment) return Error::Invalid;
    const size_t allocationSize = rounded + alignment - kMemoryPageSize;
    void* pAllocation = mmap(nullptr, allocationSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (pAllocation == MAP_FAILED) return errno == ENOMEM ? Error::NoMemory : Error::Failed;
    KeepOutOfHugePagesAndDumps(pAllocation, allocationSize);
    void* pData = reinterpret_cast<void*>(RoundUp(reinterpret_cast<uintptr_t>(pAllocation), alignment));
    return Mapping({pData, rounded, pAllocation, allocationSize});
}

Result<Mapping> Mapping::ReserveAt(uint64_t address, size_t size) {
    if (size == 0 || (address & (kMemoryPageSize - 1)) != 0 || size > SIZE_MAX - (kMemoryPageSize - 1)) return Error::Invalid;
    const size_t rounded = RoundUp(size, kMemoryPageSize);
    void* pWanted = reinterpret_cast<void*>(address);
    void* pAllocation = mmap(pWanted, rounded, PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (pAllocation == MAP_FAILED) return errno == ENOMEM ? Error::NoMemory : Error::Failed;
    if (pAllocation != pWanted) {   // (a kernel before 4.17 takes the flag as a hint)
        munmap(pAllocation, rounded);
        return Error::Failed;
    }
    KeepOutOfHugePagesAndDumps(pAllocation, rounded);
    return Mapping({pAllocation, rounded, pAllocation, rounded});
}

Mapping::~Mapping() {
    if (m_Parts.pAllocation) munmap(m_Parts.pAllocation, m_Parts.allocationSize);
}

Error Mapping::Commit(size_t offset, size_t size) {   // (a page is made at its first touch)
    return offset > m_Parts.size || size > m_Parts.size - offset ? Error::Invalid : Error::None;
}

uint64_t GetResidentSize(const void* pAddress, size_t size) {
    if (!pAddress || size == 0) return 0;
    const size_t pages = (size + kMemoryPageSize - 1) / kMemoryPageSize;
    const std::unique_ptr<uint8_t[]> resident(new (std::nothrow) uint8_t[pages]);
    if (!resident || mincore(const_cast<void*>(pAddress), size, resident.get()) != 0) return 0;
    uint64_t bytes = 0;
    for (size_t i = 0; i < pages; ++i) {
        if ((resident[i] & 1) != 0) bytes += kMemoryPageSize;
    }
    return bytes;
}

void DiscardPages(void* pAddress, size_t size) {
    if (!pAddress || size == 0) return;
    const uintptr_t address = reinterpret_cast<uintptr_t>(pAddress);
    const uintptr_t begin = RoundUp(address, kMemoryPageSize), end = (address + size) & ~(kMemoryPageSize - 1);
    if (end <= begin) return;
    void* pBegin = reinterpret_cast<void*>(begin);
    madvise(pBegin, end - begin, MADV_DONTNEED);
    // (the mprotect watch sees no write in the zeroing. Told after it, so that a look between the two cannot report the
    // old contents as the last)
    NotePagesChanged(pBegin, end - begin);
}

Error ProtectPages(void* pAddress, size_t size, Protection protection) {
    return mprotect(pAddress, size, ToSystem(protection)) == 0 ? Error::None : Error::Failed;
}

}  // namespace host
