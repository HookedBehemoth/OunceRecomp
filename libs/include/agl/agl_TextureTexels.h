#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "sead/sead_Heap.h"

namespace agl {

struct TextureData;

/// The engine's scratch heap for texture work (texel copies' buffers, decoded pictures, made textures' texels): a heap
/// and the most it has had given out
struct ScratchHeap {
    u8 unk00[8];
    sead::Heap* pHeap;   // +0x08
    u8 unk10[0x80 - 0x10];
    void* pUnk80;        // +0x80: an allocation context's +0x18 (gsys::SetupAllocContext)
    u8 unk88[8];
    u64 peakAllocated;   // +0x90

    void* Alloc(u64 size, s32 alignment);
    void Free(void* pMemory) { pHeap->Free(pMemory); }
};
static_assert(NN_OFFSETOF(ScratchHeap, peakAllocated) == 0x90);
__attribute__((weak)) extern ScratchHeap* s_pScratchHeap;

/// A box of one level of a texture, for a copy between the texture and the CPU
struct TexelRegion {
    s32 width = 0;    // +0x00
    s32 height = 0;   // +0x04
    s32 depth = 0;    // +0x08: of a 2D array, the layers
    s32 x = 0;        // +0x0c
    s32 y = 0;        // +0x10
    s32 z = 0;        // +0x14
    s32 level = 0;    // +0x18
};
static_assert(sizeof(TexelRegion) == 0x1c);

/// How the texels go: TexelPath_Direct through NVN's texel reads and writes, any other through a buffer of its own that
/// the GPU copies from or into (in a list submitted and waited for at once). TexelPath_CopyCoherent also keeps the
/// texture's memory and the CPU's cache of it in step: flushed before a read, made stale after a write. (Every caller in
/// the game passes TexelPath_Direct.)
constexpr s32 TexelPath_Direct = 0;
constexpr s32 TexelPath_CopyCoherent = 1;

/// The bytes of a region's texels of a format (blocks of a block compressed one)
s64 CalcTexelBytes(s32 width, s32 height, s32 depth, u32 format);
/// The region's texels into pOut
GUEST_REPLACE(terrain_read_texels) void ReadTexels(void* pOut, const TextureData& texture, const TexelRegion& region,
                                                   s32 path);
/// The texels into the texture's region
GUEST_REPLACE(terrain_write_texels) void WriteTexels(const TextureData& texture, const TexelRegion& region,
                                                     const void* pTexels, s32 path);
/// The texels of a whole level (its layers, or its slices of a 3D texture) into the texture through NVN's texel write,
/// then flushed (texdata_write_texels: a member function whose object, the first argument, it does not read)
GUEST_REPLACE(texdata_write_texels) void WriteLevelTexels(const void* pUnused, const TextureData& texture,
                                                          const void* pTexels, u32 level);

}  // namespace agl
