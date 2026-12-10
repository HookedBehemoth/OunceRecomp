#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_GPUMemBlock.h"

namespace agl {

/// agl::utl::DynamicUniformBlockAllocator: the frames' ring of uniform memory, and the blocks over its pieces
struct UniformRing {
    struct Block {
        UniformBlock block;   // (its table of virtual functions is the game's)
        u32 begin = 0;        // +0x88: its piece
        u32 end = 0;          // +0x8c
    };
    static_assert(sizeof(Block) == 0x90);

    /// The bytes in a piece of their own, 0x100 aligned. pData null: nothing is written
    UniformBlock& Allocate(const void* pData, u64 size);
    /// The same of the game's ring, the block left in pBlock (ubo_ring_16mb)
    GUEST_REPLACE(ubo_ring_16mb) static void Allocate(UniformBlock*& pBlock, const void* pData, u64 size);

    void* pVirtuals = nullptr;
    GPUMemBlockBase memory;        // +0x08
    u32 blockCount = 0;            // +0x48
    u32 unk4c = 0;
    Block* pBlocks = nullptr;      // +0x50
    u8 unk58[0x10] = {};
    u32 blockCursor = 0;           // +0x68
    u32 offset = 0;                // +0x6c: where the next piece begins
    s32 allocationCount = 0;       // +0x70
    s32 allocatedSize = 0;         // +0x74: with what is left at the ring's end

private:
    struct Piece {
        u32 begin;
        u32 end;
        u32 skipped;   // of the ring's end
    };
    Piece TakePiece(u64 size);
    Block& TakeBlock();
};
static_assert(NN_OFFSETOF(UniformRing, memory) == 0x08);
static_assert(NN_OFFSETOF(UniformRing, blockCount) == 0x48);
static_assert(NN_OFFSETOF(UniformRing, offset) == 0x6c);

/// The game's
UniformRing& GetUniformRing();

}  // namespace agl
