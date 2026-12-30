#include "host/host_Memory.h"

#include "host_SystemError.h"
#include "host_Windows.h"

#include <psapi.h>

#pragma comment(lib, "psapi.lib")

namespace host {

namespace {

constexpr uintptr_t RoundUp(uintptr_t value, uintptr_t alignment) { return (value + alignment - 1) & ~(alignment - 1); }

constexpr size_t kReservationUnit = 0x10000;

DWORD ToSystem(Protection protection) {
    if (Allows(protection, Protection::Execute)) {
        return Allows(protection, Protection::Write) ? PAGE_EXECUTE_READWRITE : Allows(protection, Protection::Read) ? PAGE_EXECUTE_READ : PAGE_EXECUTE;
    }
    return Allows(protection, Protection::Write) ? PAGE_READWRITE : Allows(protection, Protection::Read) ? PAGE_READONLY : PAGE_NOACCESS;
}

Error GetAllocationError() {
    const DWORD error = GetLastError();
    return error == ERROR_NOT_ENOUGH_MEMORY || error == ERROR_COMMITMENT_LIMIT ? Error::NoMemory : Error::Failed;
}

void* ReserveAddresses(void* pAddress, size_t size) { return VirtualAlloc(pAddress, size, MEM_RESERVE, PAGE_READWRITE); }

/// Calls visit(state, begin, end) for each run of pages of one state in [begin, end), until one returns an error
template <typename F>
Error ForEachRun(uintptr_t begin, uintptr_t end, F&& visit) {
    while (begin < end) {
        MEMORY_BASIC_INFORMATION info;
        if (!VirtualQuery(reinterpret_cast<void*>(begin), &info, sizeof(info))) return GetLastSystemError();
        uintptr_t runEnd = reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize;
        if (runEnd > end) runEnd = end;
        if (const Error error = visit(info.State, reinterpret_cast<void*>(begin), runEnd - begin); error != Error::None) return error;
        begin = runEnd;
    }
    return Error::None;
}

}  // namespace

size_t GetPageSize() { return kMemoryPageSize; }

Error ProtectMemory(void* pAddress, size_t size, Protection protection) {
    const uintptr_t address = reinterpret_cast<uintptr_t>(pAddress);
    const DWORD wanted = ToSystem(protection);
    // (run by run: a range may mix committed and reserved pages, and VirtualProtect takes one kind)
    return ForEachRun(address & ~uintptr_t{kMemoryPageSize - 1}, RoundUp(address + size, kMemoryPageSize), [&](DWORD state, void* pRun, size_t length) {
        if (state == MEM_FREE) return Error::Invalid;
        // (committed even with no access: a guard, such as the guest's null region, must keep faulting)
        if (state == MEM_RESERVE) return VirtualAlloc(pRun, length, MEM_COMMIT, wanted) ? Error::None : GetLastSystemError();
        DWORD before;
        return VirtualProtect(pRun, length, wanted, &before) ? Error::None : GetLastSystemError();
    });
}

/// Whether a page outside the working set may hold bytes: Windows trims pages that were written, and does not tell them from
/// those never touched. One without access holds none that can be read
static bool MayHoldBytes(const void* pPage) {
    MEMORY_BASIC_INFORMATION info;
    return VirtualQuery(pPage, &info, sizeof(info)) && info.State == MEM_COMMIT && (info.Protect & PAGE_NOACCESS) == 0;
}

Error GetResidentPages(const void* pAddress, size_t size, uint8_t* pOut) {
    constexpr size_t kBatch = 1024;
    PSAPI_WORKING_SET_EX_INFORMATION info[kBatch];
    const size_t pages = RoundUp(size, kMemoryPageSize) / kMemoryPageSize;
    const char* pBytes = static_cast<const char*>(pAddress);
    for (size_t i = 0; i < pages; i += kBatch) {
        const size_t count = pages - i < kBatch ? pages - i : kBatch;
        for (size_t k = 0; k < count; ++k) info[k].VirtualAddress = const_cast<char*>(pBytes + (i + k) * kMemoryPageSize);
        if (!QueryWorkingSetEx(GetCurrentProcess(), info, static_cast<DWORD>(count * sizeof(info[0])))) return GetLastSystemError();
        for (size_t k = 0; k < count; ++k) pOut[i + k] = info[k].VirtualAttributes.Valid || MayHoldBytes(info[k].VirtualAddress) ? 1 : 0;
    }
    return Error::None;
}

MemoryUse GetMemoryUse() {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters))) return {};
    return {counters.WorkingSetSize, counters.WorkingSetSize, 0, 0};   // (not split by kind without a page walk)
}

Result<MachineMemory> GetMachineMemory() {
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status)) return GetLastSystemError();
    const uint64_t pageFile = status.ullTotalPageFile > status.ullTotalPhys ? status.ullTotalPageFile - status.ullTotalPhys : 0;
    return MachineMemory{status.ullTotalPhys, pageFile};
}

Result<Mapping> Mapping::Reserve(size_t size, size_t alignment) {
    if (size == 0 || alignment == 0 || (alignment & (alignment - 1)) != 0) return Error::Invalid;
    if (alignment < kReservationUnit) alignment = kReservationUnit;
    const size_t rounded = RoundUp(size, kMemoryPageSize);
    const size_t allocationSize = rounded + alignment - kReservationUnit;
    void* pAllocation = ReserveAddresses(nullptr, allocationSize);
    if (!pAllocation) return GetAllocationError();
    void* pData = reinterpret_cast<void*>(RoundUp(reinterpret_cast<uintptr_t>(pAllocation), alignment));
    return Mapping({pData, rounded, pAllocation, allocationSize});
}

Result<Mapping> Mapping::ReserveAt(uint64_t address, size_t size) {
    if (size == 0 || (address & (kReservationUnit - 1)) != 0) return Error::Invalid;
    const size_t rounded = RoundUp(size, kMemoryPageSize);
    void* pAllocation = ReserveAddresses(reinterpret_cast<void*>(address), rounded);
    if (!pAllocation) return Error::Failed;
    return Mapping({pAllocation, rounded, pAllocation, rounded});
}

Mapping::~Mapping() {
    if (m_Parts.pAllocation) VirtualFree(m_Parts.pAllocation, 0, MEM_RELEASE);
}

Error Mapping::Commit(size_t offset, size_t size) {
    if (offset > m_Parts.size || size > m_Parts.size - offset) return Error::Invalid;
    const uintptr_t begin = reinterpret_cast<uintptr_t>(m_Parts.pData) + offset;
    return ForEachRun(begin, begin + size, [](DWORD state, void* pRun, size_t length) {
        if (state != MEM_RESERVE || VirtualAlloc(pRun, length, MEM_COMMIT, PAGE_READWRITE)) return Error::None;
        return GetAllocationError();
    });
}

uint64_t GetResidentSize(const void*, size_t) { return 0; }   // (not known without a page walk)

void DiscardPages(void* pAddress, size_t size) {
    if (!pAddress || size == 0) return;
    const uintptr_t address = reinterpret_cast<uintptr_t>(pAddress);
    const uintptr_t begin = RoundUp(address, kMemoryPageSize), end = (address + size) & ~uintptr_t{kMemoryPageSize - 1};
    if (end <= begin) return;
    VirtualFree(reinterpret_cast<void*>(begin), end - begin, MEM_DECOMMIT);
    VirtualAlloc(reinterpret_cast<void*>(begin), end - begin, MEM_COMMIT, PAGE_READWRITE);
}

Error ProtectPages(void* pAddress, size_t size, Protection protection) {
    DWORD before;
    return VirtualProtect(pAddress, size, ToSystem(protection), &before) ? Error::None : Error::Failed;
}

}  // namespace host
