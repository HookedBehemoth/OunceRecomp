#pragma once

#include <mutex>
#include <vector>

#include "agl/agl_DynamicTextureAllocator.h"

// DEVIATION(transient-texture-places)
// (ours, not the game's) Where the allocator's transient textures are, so that each has the same memory every frame.
//
// The game gives a texture a place in the arena of the worker that records its pass, so the place changes every frame,
// and with it the texture object, its ids and the renderer's image. Here:
// - A texture has a slot: a piece of a range of offsets past the end of the allocator's pool. A slot is of one family
//   (the textures of one caller and name that differ only in size) and goes to the same texture each frame.
//   The arenas still count the textures' memory as the game does.
// - A texture the game frees is parked: kept whole with its slot, and given out again when the same one is asked for.
// The range is one device allocation of the renderer's, which makes its images at the slots (docs/direct/transient-pool.md).

namespace agl {

/// What a texture was asked for with
struct DynamicTextureRequest {
    DynamicTextureAllocator* pAllocator = nullptr;
    u64 caller = 0;   // the game's return address, or that of the same place in the game's code
    u32 allocFlags = 0;
    DynamicTextureDesc desc;

    bool IsSame(const DynamicTextureRequest& other) const;
    bool IsSameFamily(const DynamicTextureRequest& other) const;
    bool IsSameSize(const DynamicTextureRequest& other) const;
    /// Whether it may have a slot
    bool IsPlaceable() const;
    /// Whether the family has few sizes: its slots get no room to grow
    bool HasSizeClasses() const;
};

class DynamicTexturePlaces {
public:
    struct Counts {
        u64 allocations = 0;
        u64 placed = 0;
        u64 slotsMade = 0;
        u64 evicted = 0;
        u64 outside = 0;      // placed in the arena's memory: no slot was free
        u64 parked = 0;
        u64 givenAgain = 0;   // parked ones
        u64 released = 0;     // parked ones
        u64 stolen = 0;       // slots taken from parked ones
        u32 slots = 0;
        u32 usedSlots = 0;
        u32 parkedNow = 0;
        u64 slotSize = 0;
        u64 peakSlotSize = 0;
        u64 rangeSize = 0;
        u64 backedSize = 0;     // what the renderer has allocated
        u64 peakHeldSize = 0;   // slots no other texture may take, at a present, since the last GetCounts
    };
    struct Parked {
        DynamicTextureRequest request;
        DynamicTexture* pTexture = nullptr;
        u64 present = 0;
    };

    /// The parked texture of the request; null: none. pTight: instead of it, one whose arena is too full: to be released
    DynamicTexture* TakeParked(const DynamicTextureRequest& request, DynamicTexture** pTight);
    /// Moves a new block's memory to a slot
    void Place(DynamicTextureBlock& block, const DynamicTextureRequest& request, const DynamicTextureShape& shape);
    /// Tells the renderer that the texture is in use: its image has its slot's memory from now
    void Give(const DynamicTexture& texture);
    /// Keeps a freed texture; false: it has no slot
    bool Park(DynamicTexture& texture);
    /// The block's slot is free: its texture is about to be released
    void Leave(const DynamicTextureBlock& block);
    /// The parked textures nobody asked for in a while, once a present: to be released
    std::vector<Parked> TakeExpired();

    void BeginPresent();
    Counts GetCounts();

private:
    struct Slot {
        u64 offset = 0;   // in the pool
        u64 size = 0;
        const DynamicTextureBlock* pBlock = nullptr;   // null: free
        u64 lastPresent = 0;
        u32 number = 0;   // in its family
        DynamicTextureRequest request;

        u64 GetEnd() const { return offset + size; }
    };
    enum class State { NotMade, Made, Failed };

    bool MakeRange(const detail::MemoryPool& pool);
    u64 GetPlace(const DynamicTextureBlock& block, const DynamicTextureRequest& request, u64 size, u64 alignment);
    Slot* FindFree(const DynamicTextureRequest& request, u64 size, u64 alignment, u32* pFamilyCount, u32* pUsedCount);
    Slot* Make(const DynamicTextureRequest& request, u64 size, u64 alignment, u32 number);
    Slot* Steal(u64 size, u64 alignment);
    u64 MakeRoom(u64 size, u64 alignment);
    u64 FindGap(u64 size, u64 alignment, bool isBackedOnly) const;
    u64 FitLow(u64 begin, u64 end, u64 size, u64 alignment, bool isBackedOnly) const;
    u64 FitHigh(u64 begin, u64 end, u64 size, u64 alignment, bool isBackedOnly) const;
    bool EvictOldest(u64 idlePresents);
    Slot* FindSlot(const DynamicTextureBlock* pBlock);
    u64 GetChunk(u64 offset) const;
    u64 GetChunkBegin(u64 chunk) const;
    bool IsUsable(u64 chunk, bool isBackedOnly) const;

    std::mutex m_Mutex;
    State m_State = State::NotMade;
    const detail::MemoryPool* m_pPool = nullptr;
    u64 m_PoolAddress = 0;
    u64 m_Begin = 0;
    u64 m_End = 0;
    u64 m_BackedChunks = 0;   // a bit each
    u64 m_Present = 0;
    u64 m_LastExpiry = 0;
    std::vector<Slot> m_Slots;   // by offset
    std::vector<Parked> m_Parked;   // the first is parked the longest
    std::vector<Parked> m_Stolen;   // to be released
    Counts m_Counts;
};

DynamicTexturePlaces& GetDynamicTexturePlaces();

}  // namespace agl
