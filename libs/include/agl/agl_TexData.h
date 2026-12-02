#pragma once

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/types.h"

namespace agl {

/// nn::gfx::ResTexture's data
struct TexData {
    u8 unk00[0x24] = {};
    u32 width = 0;                            // +0x24
    u8 unk28[0x48] = {};
    const u8* const* ppMips = nullptr;        // +0x70: the mip levels' texels
    u8 unk78[0x10] = {};
    const nn::gfx::TextureView* pView = nullptr;   // +0x88
    nn::gfx::DescriptorSlot slot{};           // +0x90
};
static_assert(NN_OFFSETOF(TexData, width) == 0x24);
static_assert(NN_OFFSETOF(TexData, ppMips) == 0x70);
static_assert(NN_OFFSETOF(TexData, pView) == 0x88);
static_assert(NN_OFFSETOF(TexData, slot) == 0x90);
static_assert(sizeof(TexData) == 0x98);

}  // namespace agl
