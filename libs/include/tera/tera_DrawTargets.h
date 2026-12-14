#pragma once

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_RenderTarget.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace tera {

/// A worker's render targets for the draws into textures (0x1268 bytes, one for each core; the draw globals' +0x1c8):
/// each slot shows a texture's layer and level. A texture whose format cannot be drawn is drawn into a stand-in, which
/// is compressed into it at the end.
struct TargetSet {
    static constexpr s32 kColorSlotCount = 8;

    struct ColorSlot {
        agl::RenderTargetColor target;     // +0x000
        u8 unk_0e0[0x108 - 0xe0];
        const agl::TextureData* texture;   // +0x108: none: the slot is not used
        u32 layer;                         // +0x110
        u32 level;                         // +0x114
        agl::DynamicTexture* stand_in;     // +0x118
    };
    struct DepthSlot {
        agl::RenderTargetDepth target;     // +0x000
        const agl::TextureData* texture;   // +0x108
        agl::GPUMemAddress zcull_memory;   // +0x110
        u32 level;                         // +0x130
    };

    agl::RenderBuffer buffer;                  // +0x000
    ColorSlot colors[kColorSlotCount];         // +0x068
    DepthSlot depth;                           // +0x968
    u8 unk_aa0[0x1260 - 0xaa0];
    u32 used;                                  // +0x1260: a bit for each color slot set, and flags
    u8 unk_1264[4];
};
static_assert(sizeof(TargetSet::ColorSlot) == 0x120);
static_assert(NN_OFFSETOF(TargetSet, colors) == 0x68);
static_assert(NN_OFFSETOF(TargetSet, depth) == 0x968);
static_assert(NN_OFFSETOF(TargetSet, depth.texture) == 0xa70);
static_assert(NN_OFFSETOF(TargetSet, depth.zcull_memory) == 0xa78);
static_assert(NN_OFFSETOF(TargetSet, depth.level) == 0xa98);
static_assert(NN_OFFSETOF(TargetSet, used) == 0x1260);
static_assert(sizeof(TargetSet) == 0x1268);

/// The image's (0, 0, 0, 0) and (1, 1, 1, 1): the bake passes their addresses, as the game does
__attribute__((weak)) extern const nn::util::Float4 s_BakeZeros;
__attribute__((weak)) extern const nn::util::Float4 s_BakeOnes;

}  // namespace tera
