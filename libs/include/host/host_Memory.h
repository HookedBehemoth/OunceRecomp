#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "host/host_Error.h"

namespace host {

inline constexpr size_t kMemoryPageSize = 4096;

/// What a page may be used for: a set of bits
enum class Protection : int { None = 0, Read = 1, Write = 2, Execute = 4, ReadWrite = 3, ReadExecute = 5, All = 7 };
constexpr bool Allows(Protection protection, Protection bit) {
    return (static_cast<int>(protection) & static_cast<int>(bit)) != 0;
}

size_t GetPageSize();
/// The pages that hold [pAddress, pAddress + size). Windows: also commits reserved ones
Error ProtectMemory(void* pAddress, size_t size, Protection protection);
/// Which pages of the page-aligned range are in memory: bit 0 of a byte a page (Windows: also those that may have been paged
/// out, which is every committed page with access)
Error GetResidentPages(const void* pAddress, size_t size, uint8_t* pOut);
/// How many bytes of the page-aligned range are in memory; 0 when nothing is mapped there
uint64_t GetResidentSize(const void* pAddress, size_t size);

/// The process's memory in use, in bytes; 0 when not known
struct MemoryUse {
    uint64_t resident;
    uint64_t privateBytes, fileBytes, sharedBytes;   ///< of the resident ones
};
MemoryUse GetMemoryUse();

/// What the machine has, installed and not free, in bytes
struct MachineMemory {
    uint64_t ram;
    uint64_t swap;
};
Result<MachineMemory> GetMachineMemory();

/// A range of addresses of its own, zero-filled, at an address the system chooses. A page takes memory when it is first
/// touched (Windows: once committed)
class Mapping {
public:
    /// The mapping as plain values, for a holder that is no Mapping
    struct Parts {
        void* pData;
        size_t size;
        void* pAllocation;
        size_t allocationSize;
    };

    static Result<Mapping> Reserve(size_t size, size_t alignment);
    /// At a fixed page-aligned address. Error::Failed when anything is mapped there
    static Result<Mapping> ReserveAt(uint64_t address, size_t size);
    static Mapping Adopt(const Parts& parts) { return Mapping(parts); }

    Mapping() = default;
    Mapping(Mapping&& other) noexcept : m_Parts(std::exchange(other.m_Parts, Parts{})) {}
    Mapping& operator=(Mapping&& other) noexcept {
        std::swap(m_Parts, other.m_Parts);
        return *this;
    }
    ~Mapping();

    Parts Detach() { return std::exchange(m_Parts, Parts{}); }
    void* GetData() const { return m_Parts.pData; }
    size_t GetSize() const { return m_Parts.size; }
    Error Commit(size_t offset, size_t size);
    uint64_t GetResidentSize() const { return host::GetResidentSize(m_Parts.pData, m_Parts.size); }

private:
    explicit Mapping(const Parts& parts) : m_Parts(parts) {}

    Parts m_Parts{};
};

/// The whole pages in the range are zero again and give their memory back
void DiscardPages(void* pAddress, size_t size);
/// Page-aligned, inside a mapping: Protection::None, Read or ReadWrite
Error ProtectPages(void* pAddress, size_t size, Protection protection);

}  // namespace host
