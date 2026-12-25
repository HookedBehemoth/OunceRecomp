#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_GPUMemBlock.h"
#include "nn/gfx/gfx_Buffer.h"
#include "vk/vk_Buffer.h"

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

    const void* pVirtuals = nullptr;   // +0x00: the image's
    GPUMemBlockBase memory;        // +0x08
    u32 blockCount = 0;            // +0x48
    u32 reserved4c = 0;
    Block* pBlocks = nullptr;      // +0x50
    /// Where a frame's pieces ended (the original keeps them and reads them nowhere)
    struct FrameEnd {
        u32 block = 0;
        u32 byte = 0;
    };
    FrameEnd frameEnds[2];         // +0x58: by frameBank
    u32 blockCursor = 0;           // +0x68
    u32 offset = 0;                // +0x6c: where the next piece begins
    s32 allocationCount = 0;       // +0x70
    s32 allocatedSize = 0;         // +0x74: with what is left at the ring's end
    s32 peakAllocationCount = 0;   // +0x78: the most of a frame
    s32 peakAllocatedSize = 0;     // +0x7c
    u8 frameBank = 0;              // +0x80: turned each frame (f_8066ff60)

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
static_assert(NN_OFFSETOF(UniformRing, frameEnds) == 0x58);
static_assert(NN_OFFSETOF(UniformRing, peakAllocationCount) == 0x78);
static_assert(NN_OFFSETOF(UniformRing, frameBank) == 0x80);
static_assert(sizeof(UniformRing) == 0x88);

/// The game's
UniformRing& GetUniformRing();
/// The engine's uniform ring
__attribute__((weak)) extern UniformRing* s_pUniformRing;

/// agl::detail::DynamicUniformBlock: 64 KB of GPU memory for the passes' uniforms, and the NVN buffer over it
struct DynamicUniformBlock {
    static constexpr u64 Size = 0x10000;
    static constexpr u32 Alignment = 0x100;
    static constexpr u32 MemoryKind = 2;

    const void* pVirtuals = nullptr;    // +0x00: the image's
    GPUMemBlockBase memory;             // +0x08
    vk::Buffer buffer{};     // +0x48
    u64 address = 0;                    // +0x78: the buffer's GPU address

    /// Its memory from the heap (null: the thread's), and the buffer over it (counted as the render manager's)
    GUEST_REPLACE(agl_dynamic_ubo_buffer_init) void Init(sead::Heap* pHeap);
};
static_assert(NN_OFFSETOF(DynamicUniformBlock, memory) == 0x08);
static_assert(NN_OFFSETOF(DynamicUniformBlock, buffer) == 0x48);
static_assert(NN_OFFSETOF(DynamicUniformBlock, address) == 0x78);

}  // namespace agl
