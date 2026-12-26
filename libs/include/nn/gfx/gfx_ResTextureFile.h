#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/util/util_BinaryFormat.h"
#include "nn/util/util_ResDic.h"
#include "vk/vk_Assets.h"

namespace nn::gfx {

struct ResTexture;

/// The container of textures ('NX  '): of a texture file, or of one texture of agl's texture manager
struct ResTextureContainerData {
    u32 targetPlatform = 0;                                // +0x00
    s32 textureCount = 0;                                  // +0x04
    ResTexture* const* ppTextures = nullptr;               // +0x08
    util::BinaryBlockHeader* pTextureData = nullptr;       // +0x10: a header, then the texels
    util::ResDic* pTextureDic = nullptr;                   // +0x18
    MemoryPool* pTextureMemoryPool = nullptr;              // +0x20: the container's own
    MemoryPool* pCurrentMemoryPool = nullptr;              // +0x28: the one the textures are made in
    s64 memoryPoolOffsetBase = 0;                          // +0x30: the texels' offset in it
};
static_assert(NN_OFFSETOF(ResTextureContainerData, pTextureData) == 0x10);
static_assert(NN_OFFSETOF(ResTextureContainerData, pCurrentMemoryPool) == 0x28);
static_assert(sizeof(ResTextureContainerData) == 0x38);

/// A texture as a file describes it ('BRTI')
struct ResTexture {
    util::BinaryBlockHeader blockHeader;                   // +0x00
    TextureInfoData info = {};                             // +0x10
    u8 reserved3c[0x14] = {};
    u32 imageSize = 0;                                     // +0x50: the texels' bytes
    u32 alignment = 0;                                     // +0x54
    u8 channelMapping[4] = {};                             // +0x58: ChannelMapping of R, G, B, A
    u8 imageDimension = 0;                                 // +0x5c: ImageDimension
    u8 reserved5d[3] = {};
    const util::ResString* pName = nullptr;                // +0x60
    ResTextureContainerData* pContainer = nullptr;         // +0x68
    const u8* const* ppMips = nullptr;                     // +0x70: the mip levels' texels
    const void* pUserData = nullptr;                       // +0x78: the user data entries (0x40 bytes each)
    Texture* pTexture = nullptr;                           // +0x80
    const TextureView* pView = nullptr;                    // +0x88
    DescriptorSlot slot{};                                 // +0x90
    const util::ResDic* pUserDataDic = nullptr;            // +0x98: its count is the user data entries'

    /// Its view, whose user pointer is the description while it is registered (agl's)
    TextureViewObject& GetView() const { return static_cast<TextureViewObject&>(*const_cast<TextureView*>(pView)); }
    /// Where its texels lie in the container's current pool
    s64 GetMemoryPoolOffset() const {
        return pContainer->memoryPoolOffsetBase + (ppMips[0] - reinterpret_cast<const u8*>(pContainer->pTextureData + 1));
    }
    /// The texture and the view of all its levels and layers, over the container's current pool
    void Initialize(const Device* pDevice);
    void Initialize(const Device* pDevice, const vk::TextureContent& content);
    void Finalize(const Device* pDevice);
};
static_assert(NN_OFFSETOF(ResTexture, info) == 0x10);
static_assert(NN_OFFSETOF(ResTexture, imageSize) == 0x50);
static_assert(NN_OFFSETOF(ResTexture, alignment) == 0x54);
static_assert(NN_OFFSETOF(ResTexture, channelMapping) == 0x58);
static_assert(NN_OFFSETOF(ResTexture, imageDimension) == 0x5c);
static_assert(NN_OFFSETOF(ResTexture, pName) == 0x60);
static_assert(NN_OFFSETOF(ResTexture, pContainer) == 0x68);
static_assert(NN_OFFSETOF(ResTexture, ppMips) == 0x70);
static_assert(NN_OFFSETOF(ResTexture, pUserData) == 0x78);
static_assert(NN_OFFSETOF(ResTexture, pTexture) == 0x80);
static_assert(NN_OFFSETOF(ResTexture, pView) == 0x88);
static_assert(NN_OFFSETOF(ResTexture, slot) == 0x90);
static_assert(NN_OFFSETOF(ResTexture, pUserDataDic) == 0x98);
static_assert(sizeof(ResTexture) == 0xa0);

/// A texture file (BNTX) in memory: the binary file header, then its container, the pointers relocated with the rest
struct ResTextureFile {
    util::BinaryFileHeader fileHeader;
    ResTextureContainerData container;                     // +0x20

    /// The file at pFile, relocated the first time (its relocation table applied, the header marked relocated)
    GUEST_REPLACE() static ResTextureFile* ResCast(void* pFile);

    /// A pool over the file's texels, which its textures are made in
    void Initialize(const Device* pDevice);
    void Finalize();
    /// One of its textures made, the host told whose it is
    void InitializeTexture(s32 index, const Device* pDevice);
    bool IsInitialized() const { return container.pCurrentMemoryPool != nullptr; }

    /// A pointer for each key of the dictionary
    s32 GetTextureCount() const { return container.pTextureDic->count; }
    ResTexture* GetResTexture(s32 index) const { return container.ppTextures[index]; }
};
static_assert(NN_OFFSETOF(ResTextureFile, container) == 0x20);
static_assert(sizeof(ResTextureFile) == 0x58);

/// Before a file's texture is made: its content for the host, its record in the prepared store
vk::TextureContent OnFileTextureInitialize(const ResTexture& texture);

}  // namespace nn::gfx
