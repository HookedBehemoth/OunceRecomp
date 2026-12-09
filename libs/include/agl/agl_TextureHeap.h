#pragma once

#include <map>
#include <mutex>
#include <set>

#include "nn/types.h"

namespace agl {

/// The texture heap: the textures' blocks in the texture memory pool's range. The engine's heap (a compactible one)
/// moved blocks together on a thread and initialized the moved textures again; this one places blocks by best fit and
/// never moves them: the PC back end reads no texels from the pool, so a move would buy nothing.
class TextureHeap {
public:
    /// The bytes before a block's texels (the engine's block header)
    static constexpr u64 HeaderSize = 0x10;
    static constexpr u8 BlockFlag_Locked = 1 << 0;      // a texture is being written (TextureData::pins)
    static constexpr u8 BlockFlag_Evictable = 1 << 1;   // in the cache

    /// Over [start, start + size), for at most blockCount blocks (the engine's heap kept that many block records)
    void Initialize(u64 start, u64 size, s32 blockCount);

    /// A block of the size (its header included) whose texels, HeaderSize bytes in, have the alignment; 0: no room
    u64 Allocate(u64 size, u64 alignment);
    void Free(u64 address);

    bool Contains(u64 address) const { return address >= m_Start && address < m_Start + m_Size; }
    void SetOwner(u64 address, u32 owner);
    void SetFlag(u64 address, u8 flag, bool on);
    bool IsLocked(u64 address) const;

    u64 GetStart() const { return m_Start; }
    u64 GetSize() const { return m_Size; }
    u64 GetFreeSize() const;
    /// The blocks that can still be made (the engine's unused block records)
    s32 CountFreeBlocks() const;

    /// The engine's heap's bounds as game code outside the manager reads them: its first and last block records,
    /// each with its address at +0x18 (gfx_system_update: the free bytes against the heap's size)
    struct Bound {
        u8 unk00[0x18] = {};
        u64 address = 0;   // +0x18
    };

private:
    struct Block {
        u64 size = 0;
        u32 owner = 0;
        u8 flags = 0;
    };

    void AddFree(u64 address, u64 size);
    void RemoveFree(std::map<u64, u64>::iterator it);

    // (where the engine's heap kept its block records)
    u8 m_EngineRecords[0x1ed8] = {};
    const Bound* m_pFirst = &m_First;   // +0x1ed8
    const Bound* m_pLast = &m_Last;     // +0x1ee0
    u64 m_FreeSize = 0;                 // +0x1ee8
    Bound m_First;
    Bound m_Last;
    mutable std::mutex m_Mutex;
    u64 m_Start = 0;
    u64 m_Size = 0;
    s32 m_BlockCount = 0;
    std::map<u64, Block> m_Used;                  // by address
    std::map<u64, u64> m_Free;                    // by address: the size
    std::set<std::pair<u64, u64>> m_FreeBySize;   // (size, address)

    friend struct TextureHeapLayoutAssert;
};

struct TextureHeapLayoutAssert {
    static_assert(NN_OFFSETOF(TextureHeap, m_pFirst) == 0x1ed8);
    static_assert(NN_OFFSETOF(TextureHeap, m_pLast) == 0x1ee0);
    static_assert(NN_OFFSETOF(TextureHeap, m_FreeSize) == 0x1ee8);
    static_assert(NN_OFFSETOF(TextureHeap::Bound, address) == 0x18);
};

}  // namespace agl
