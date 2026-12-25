// How a texture's texels lie in its storage: the console's block-linear layout (after deko3d), or rows.
#pragma once

#include "nn/types.h"
#include "nvn/nvn_Enum.h"

namespace vk {

/// A format's block of texels (1x1 but for the compressed ones)
struct FormatBlock {
    s32 bytes;   // (0: a format that is not known)
    s32 width;
    s32 height;
};
FormatBlock GetFormatBlock(nvn::Format format);

/// What a texture is, as vk::Texture keeps it. All zero it is a 1D texture of no size: made from nn::gfx::TextureDesc
/// (vk_Texture.h's MakeShape)
struct TextureShape {
    nvn::TextureTarget target;
    nvn::Format format;
    nvn::TextureFlags flags;
    s32 samples;   // (0 or 1: one)
    u32 width;
    u32 height;
    u32 depth;     // (or an array's layers; a 1D array's are its height)
    u32 levels;
    u32 stride;    // (of rows; 0: the width's, aligned)
    s32 packagedLayout : 8;   // (a layout that is given: log2 of the block's height in GOBs, and its depth << 4, + 1. 0: by the size)
    u32 swizzleR : 3;
    u32 swizzleG : 3;
    u32 swizzleB : 3;
    u32 swizzleA : 3;
    u32 unused : 12;
};
static_assert(sizeof(TextureShape) == 0x28);
static_assert(NN_OFFSETOF(TextureShape, target) == 0x00);
static_assert(NN_OFFSETOF(TextureShape, format) == 0x04);
static_assert(NN_OFFSETOF(TextureShape, flags) == 0x08);
static_assert(NN_OFFSETOF(TextureShape, samples) == 0x0c);
static_assert(NN_OFFSETOF(TextureShape, width) == 0x10);
static_assert(NN_OFFSETOF(TextureShape, height) == 0x14);
static_assert(NN_OFFSETOF(TextureShape, depth) == 0x18);
static_assert(NN_OFFSETOF(TextureShape, levels) == 0x1c);
static_assert(NN_OFFSETOF(TextureShape, stride) == 0x20);

struct TextureLayout {
    u64 size;         // (the storage's, in bytes. 0: the format is not known)
    u64 layerSize;
    u32 alignment;
    u32 layers;
    u32 blockBytes;   // (GetFormatBlock's; 0: not known)
    u32 blockHeight;  // (log2, in GOBs of 64 bytes x 8 rows)
    u32 blockDepth;   // (log2, in slices)
};
static_assert(sizeof(TextureLayout) == 0x28);

TextureLayout GetTextureLayout(const TextureShape& shape);
/// Whether it lies in rows: a linear texture, or a linear render target
bool IsLinear(const TextureShape& shape);
/// Bytes from a row to the next, of one that is linear
u32 GetLinearStride(const TextureShape& shape);
/// The block of a level: a small level's is smaller than the texture's
struct LevelBlock {
    u32 height;   // (log2, as TextureLayout's)
    u32 depth;
};
LevelBlock GetLevelBlock(const TextureShape& shape, u32 level);
/// Level 0 of a block-linear texture, every layer and slice, as packed rows into pTo (as large as they are). pFrom holds the
/// storage from its start, size bytes. The bytes written; 0 for one in rows, a multisampled one or a format that is not
/// known, or when size is short
u64 CopyLevelToRows(const TextureShape& shape, const u8* pFrom, u64 size, u8* pTo);

}  // namespace vk
