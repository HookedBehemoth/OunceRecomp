#pragma once

#include "agl/agl_GPUMemBlock.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "sead/sead_Heap.h"

namespace agl {

struct TextureData;
struct TextureSamplerData;

/// The engine's scratch heap for texture work (texel copies' buffers, decoded pictures, made textures' texels): a heap
/// and the most it has had given out
struct ScratchHeap {
    const void* pVirtuals;   // +0x00: the image's
    sead::Heap* pHeap;   // +0x08: "agl::WorkHeap"
    void* pSourceCompile;   // +0x10: when set, the shader archives set up their source archive too (agl's source compile)
    sead::Heap* pFrameHeaps[2];   // +0x18: "agl::FrameHeap" (null: none asked for)
    u64 reserved28[7];   // (cleared with the heaps; no reader in the game)
    u32 reserved60;      // (cleared when made; no reader in the game)
    u8 reserved64[4];
    u64 reserved68;      // (cleared when made; no reader in the game)
    void* pArchiveDevice;   // +0x70: a file device over the archive (agl_resource_init)
    void* pArchive;      // +0x78: agl's resource archive
    void* pDebugHeap;    // +0x80: an allocation context's debug heap when it has none (gsys::SetupAllocContext's +0x18)
    void* pNdsrNetworks;   // +0x88: the upscaler's networks out of the archive (agl_resource_init; ndsr_stage_init reads it)
    u64 peakAllocated;   // +0x90
    u64 peakFrameAllocated;   // +0x98: the most a frame heap has had given out
    u8 frameHeapIndex;   // +0xa0: this frame's heap, freed whole when the frames turn (f_8066ff60, f_805572e0)
    u8 lastFrameHeapIndex;   // +0xa1
    u8 reserveda2[6];
    TextureSamplerData* pMouseCursorRoom;   // +0xa8: the mouse cursor's, not made before agl_resource_init finds its picture
    TextureSamplerData* pMouseCursor;    // +0xb0: the same once it is made
    GPUMemBlockBase mouseCursorMemory;   // +0xb8: the mouse cursor's texels, 32x32
    const void* pCallback;   // +0xf8: a function of the game's that does nothing

    /// Made in its memory: no heaps yet
    void Construct();
    /// Its heaps from the heap (frame heaps for a size that is not 0), and the mouse cursor's texture memory when
    /// withCursor (agl_private_resource_init)
    void Initialize(sead::Heap* pParent, sead::Heap* pNewDebugHeap, u64 workHeapSize, u64 frameHeapSize, bool withCursor);

    void* Alloc(u64 size, s32 alignment);
    /// The most given out so far, with what is given out now
    void NotePeak() {
        const u64 allocated = pHeap->GetAllocatedSize();
        if (peakAllocated < allocated) peakAllocated = allocated;
    }
    void Free(void* pMemory) { pHeap->Free(pMemory); }
};
static_assert(NN_OFFSETOF(ScratchHeap, pDebugHeap) == 0x80);
static_assert(NN_OFFSETOF(ScratchHeap, peakAllocated) == 0x90);
static_assert(NN_OFFSETOF(ScratchHeap, pArchiveDevice) == 0x70);
static_assert(NN_OFFSETOF(ScratchHeap, frameHeapIndex) == 0xa0);
static_assert(NN_OFFSETOF(ScratchHeap, pMouseCursorRoom) == 0xa8);
static_assert(NN_OFFSETOF(ScratchHeap, mouseCursorMemory) == 0xb8);
static_assert(sizeof(ScratchHeap) == 0x100);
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

/// How the texels go: TexelPath_Direct writes them into the texture at once, any other path through a buffer of its own
/// that the GPU copies from (in a list submitted and waited for at once). A read takes the buffer on every path: only the
/// texture's image has its texels, where the engine's direct path read its memory. TexelPath_CopyCoherent also keeps the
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
/// A region of one level of a texture: NVN's copy region (texels: offsets and size), then the level
struct TexelLevelRegion {
    s32 x = 0;
    s32 y = 0;
    s32 z = 0;
    s32 width = 0;
    s32 height = 0;
    s32 depth = 0;    // of a 2D array, the layers
    s32 level = 0;    // +0x18
};
static_assert(sizeof(TexelLevelRegion) == 0x1c);
/// A region of a block compressed texture into a region of the same size of another of its format, through the CPU: read
/// into the buffer (as ReadTexels does) and written from it, as many rows of whole blocks at once as it holds, then the region
/// flushed. False, with nothing copied, without a source, a buffer or its size, when the sizes or formats differ, a
/// region is outside its level, the buffer holds no row of blocks or a texture cannot be read or written by the CPU
/// (texdata_cpu_copy_region)
GUEST_REPLACE(texdata_cpu_copy_region) bool CopyRegionByCpu(const TextureData& texture, const TexelLevelRegion& region,
                                                             const TextureData* pSource, const TexelLevelRegion& sourceRegion,
                                                             void* pBuffer, u64 bufferSize);
/// The texels of a whole level (its layers, or its slices of a 3D texture) into the texture through NVN's texel write,
/// then flushed (texdata_write_texels: a member function whose object, the first argument, it does not read)
GUEST_REPLACE(texdata_write_texels) void WriteLevelTexels(const void* pUnused, const TextureData& texture,
                                                          const void* pTexels, u32 level);

}  // namespace agl
