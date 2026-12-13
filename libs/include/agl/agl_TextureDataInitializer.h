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

}  // namespace agl::utl
