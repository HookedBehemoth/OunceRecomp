// A buffer: a range of a memory pool.
#pragma once

#include "nn/types.h"
#include "vk/vk_MemoryPool.h"

namespace vk {

/// A buffer in the room the game's classes give NVN's (0x30 bytes). All zero, as the game clears it, it has no pool.
///
/// Its addresses are the pool's, with its offset. A use of one whose pool has ended is fatal, its end is not
class Buffer {
public:
    /// Whatever the object held is forgotten. The range lies in the pool, which lives (fatal when not). Without a pool
    /// (null) it keeps its size alone: the game goes on so when a model's memory could not be had
    void Initialize(const MemoryPool* pPool, s64 offset, u64 size);
    void Finalize() { *this = {}; }

    u64 GetSize() const { return m_Size; }
    /// 0 without a pool
    u64 GetGpuAddress() const { return HasPool() ? m_PoolAddress + static_cast<u64>(m_Offset) : 0; }
    /// Where the CPU reads and writes it. Null: the CPU has no way to its pool's memory. Without a pool memory that nothing
    /// reads, as large as the buffer: the game writes there
    u8* GetCpuAddress() const;

    /// As MemoryPool's, the offset the buffer's own
    void Flush(s64 offset, u64 size) const;
    void Invalidate(s64 offset, u64 size) const;

private:
    friend struct BufferLayoutAssert;
    /// Whether it has a pool, which lives
    bool HasPool() const {
        if (m_pPool == nullptr) return false;
        if (!m_pPool->IsInitialized() || m_pPool->GetGpuAddress() != m_PoolAddress) FailEndedPool();
        return true;
    }
    [[noreturn]] void FailEndedPool() const;

    const MemoryPool* m_pPool;
    s64 m_Offset;
    u64 m_Size;
    u64 m_PoolAddress;   // the pool's in the GPU, when the buffer was made
    u8 m_Reserved[0x10];
};
static_assert(sizeof(Buffer) == 0x30 && alignof(Buffer) == 8);
/// (nothing outside the class goes by them: snap_load.py, which serves old snapshots, finds a buffer by the procs' symbols)
struct BufferLayoutAssert {
    static_assert(NN_OFFSETOF(Buffer, m_pPool) == 0x00);
    static_assert(NN_OFFSETOF(Buffer, m_Offset) == 0x08);
    static_assert(NN_OFFSETOF(Buffer, m_Size) == 0x10);
    static_assert(NN_OFFSETOF(Buffer, m_PoolAddress) == 0x18);
};

}  // namespace vk
