#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_ResTextureFile.h"

namespace agl {

/// The engine's resource of a texture file with one texture, used where it was loaded (a sead::DirectResource)
struct TextureFileResource {
    u8 reserved00[0x28] = {};
    nn::gfx::ResTextureFile* pFile = nullptr;   // +0x28
    nn::gfx::ResTexture* pTexture = nullptr;    // +0x30: its first
    u16 width = 0;                              // +0x38
    u16 height = 0;                             // +0x3a
    u8 reserved3c[4] = {};
    nn::gfx::DescriptorSlot slot;               // +0x40

    /// The file's pool, and its texture registered unless it is
    GUEST_REPLACE(texdata_load_in_place_b) bool Create(void* pData);
    GUEST_REPLACE(texdata_unload_in_place_b) void Destroy();
};
static_assert(NN_OFFSETOF(TextureFileResource, pFile) == 0x28);
static_assert(NN_OFFSETOF(TextureFileResource, pTexture) == 0x30);
static_assert(NN_OFFSETOF(TextureFileResource, width) == 0x38);
static_assert(NN_OFFSETOF(TextureFileResource, slot) == 0x40);

}  // namespace agl
