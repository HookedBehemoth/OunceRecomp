#pragma once

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/types.h"
#include "nn/util/util_ResDic.h"

namespace agl {

/// nn::gfx::ResTexture's data
struct TexData {
    u8 unk00[0x24] = {};
    u32 width = 0;                            // +0x24
    u8 unk28[0x28] = {};
    u32 imageSize = 0;                        // +0x50: the texels' bytes
    u8 unk54[0xc] = {};
    const u8* pName = nullptr;                // +0x60: a ResString (its length's u16, then its text)
    u8 unk68[8] = {};
    const u8* const* ppMips = nullptr;        // +0x70: the mip levels' texels
    const void* pUserData = nullptr;          // +0x78: the user data entries (0x40 bytes each)
    u8 unk80[8] = {};
    const nn::gfx::TextureView* pView = nullptr;   // +0x88
    nn::gfx::DescriptorSlot slot{};           // +0x90
};
static_assert(NN_OFFSETOF(TexData, width) == 0x24);
static_assert(NN_OFFSETOF(TexData, imageSize) == 0x50);
static_assert(NN_OFFSETOF(TexData, pUserData) == 0x78);
static_assert(NN_OFFSETOF(TexData, ppMips) == 0x70);
static_assert(NN_OFFSETOF(TexData, pName) == 0x60);
static_assert(NN_OFFSETOF(TexData, pView) == 0x88);
static_assert(NN_OFFSETOF(TexData, slot) == 0x90);
static_assert(sizeof(TexData) == 0x98);

/// A texture's description as its file has it: the data, then the user data's dictionary
struct TexFileData : TexData {
    const nn::util::ResDic* pUserDataDic = nullptr;   // +0x98: its count is the user data entries'
};
static_assert(NN_OFFSETOF(TexFileData, pUserDataDic) == 0x98);

}  // namespace agl
