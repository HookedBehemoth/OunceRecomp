#pragma once

#include <cstddef>

#include "engine/engine_Boundary.h"
#include "nn/os/os_Atomic.h"
#include "nn/types.h"

namespace nn::mem {

/// The SDK's own allocator object, which the SDK's lifted code runs (the developer tools' allocator: the framework's
/// +0x198); StandardAllocator below is libs'
struct SdkStandardAllocator {
    u8 storage[0x48];
};
/// Its constructor over the memory (the import's stub)
GUEST_CALL(sys_mem_standard_allocator_construct) void ConstructSdkStandardAllocator(SdkStandardAllocator* pAllocator,
                                                                                     u8* pMemory, u64 size);

/// A general heap over one block of memory: the SDK's allocator, implemented on the host. Its internals are not the
/// SDK's; its interface and its size are.
class StandardAllocator {
public:
    /// What Hash returns: the number of blocks given out, their bytes, and a value that changes with them
    struct HashInfo {
        s32 allocCount = 0;
        u64 allocSize = 0;
        u64 hash = 0;
    };

    StandardAllocator() = default;
    ~StandardAllocator() { if (m_IsInitialized) Finalize(); }
    StandardAllocator(const StandardAllocator&) = delete;
    StandardAllocator& operator=(const StandardAllocator&) = delete;

    void Initialize(void* pMemory, size_t size);
    void Finalize();
    bool IsInitialized() const { return m_IsInitialized != 0; }

    void* Allocate(size_t size);   // 16-byte aligned
    void* Allocate(size_t size, size_t alignment);
    void Free(void* pPtr);

    size_t GetTotalFreeSize() const;
    size_t GetAllocatableSize() const;   // the largest block that one Allocate can give
    HashInfo Hash() const;
    void Dump() const;

private:
    struct FreeBlock;

    void Lock() const;
    void Unlock() const;
    void InsertFree(u8* pStart, u64 size);

    u8 m_IsInitialized = 0;                   // +0x00 (the byte the vfx heap's dtor tests)
    u8 m_Reserved01[3] = {};
    mutable nn::os::Atomic<u32> m_Lock{0};       // +0x04
    u8* m_pMemory = nullptr;                  // +0x08
    u64 m_Size = 0;                           // +0x10
    FreeBlock* m_pFreeList = nullptr;         // +0x18, by address
    s32 m_AllocCount = 0;                     // +0x20
    u32 m_Reserved24 = 0;
    u64 m_AllocSize = 0;                      // +0x28
    u64 m_Hash = 0;                           // +0x30
    u8 m_Reserved38[0x10] = {};
};
static_assert(sizeof(StandardAllocator) == 0x48);

}  // namespace nn::mem
