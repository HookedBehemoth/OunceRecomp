#pragma once

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/types.h"
#include "nn/util/util_ResDic.h"

namespace agl {

struct TexContainer;

/// nn::gfx::ResTexture's data
struct TexData {
    u8 reserved00[0x10] = {};
    u8 info[0x6] = {};                        // +0x10: the nn::gfx::TextureInfo (to +0x50)
    u16 mipCount = 0;                         // +0x16
    u8 reserved18[0xc] = {};
    u32 width = 0;                            // +0x24
    u8 reserved28[0x28] = {};
    u32 imageSize = 0;                        // +0x50: the texels' bytes
    u32 alignment = 0;                        // +0x54
    u8 reserved58[0x8] = {};
    const u8* pName = nullptr;                // +0x60: a ResString (its length's u16, then its text)
    struct TexContainer* pContainer = nullptr;   // +0x68: the resource container
    const u8* const* ppMips = nullptr;        // +0x70: the mip levels' texels
    const void* pUserData = nullptr;          // +0x78: the user data entries (0x40 bytes each)
    nn::gfx::Texture* pTexture = nullptr;     // +0x80
    const nn::gfx::TextureView* pView = nullptr;   // +0x88
    nn::gfx::DescriptorSlot slot{};           // +0x90

    const nn::gfx::TextureInfoData& GetInfo() const {
        return *reinterpret_cast<const nn::gfx::TextureInfoData*>(info);
    }
};
static_assert(NN_OFFSETOF(TexData, mipCount) == 0x16);
static_assert(NN_OFFSETOF(TexData, width) == 0x24);
static_assert(NN_OFFSETOF(TexData, pContainer) == 0x68);
static_assert(NN_OFFSETOF(TexData, pTexture) == 0x80);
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
