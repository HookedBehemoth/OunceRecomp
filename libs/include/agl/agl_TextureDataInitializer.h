#pragma once
// agl::utl's texture initializers: a texture made from a file's picture

#include "engine/engine_Boundary.h"
#include "agl/agl_DynamicTextureAllocator.h"

namespace agl::utl {

/// agl::utl::TextureDataInitializerJPG: the JPEG's picture as an RGBA8 texture (sRGB: isSrgb) of one level, its memory a
/// block of its own of the heap; nothing when the picture cannot be read. The picture is decoded on the CPU, into memory
/// of the work heap (null: the scratch heap's) then written into a texture of the GPU's layout (isConverted), or else
/// into linear rows that are the texture (texdata_init_jpg)
GUEST_REPLACE(texdata_init_jpg) void InitializeTextureFromJpg(TextureData& texture, sead::Heap* pHeap, const void* pData, u64 size,
                                                             bool isConverted, sead::Heap* pWorkHeap, bool isSrgb);

/// A 2D texture of the format with memory of its own from the heap, at least so aligned; one of several levels has its
/// second memory after the first. isLinear, or the shape's flag, asks for memory the CPU caches. isCleared: the texels are 0.
/// False when there was no memory (texdata_create_2d)
GUEST_REPLACE(texdata_create_2d) bool CreateTexture2D(TextureData& texture, sead::Heap* pHeap, u32 alignment, TextureFormat format, u16 width,
                                                     u16 height, s32 levels, DynamicTextureShapeFlag flags, bool isCleared, bool isLinear);

}  // namespace agl::utl
