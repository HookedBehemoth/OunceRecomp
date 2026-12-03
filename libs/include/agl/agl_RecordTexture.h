#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_RenderTarget.h"

namespace agl::record {

/// A texture as a sampler or a target holds it, with a reference to its id. A dynamic texture begins with the same fields
struct ShownTexture {
    GPUMemAddress memory{};              // +0x00
    GPUMemAddress secondMemory{};        // +0x20
    DynamicTextureShape shape{};         // +0x40
    s32 textureId = -1;                  // +0x68
    u32 unk6c = 0;
    GPUMemAddress registeredMemory{};    // +0x70
    DynamicTextureShape registeredShape{};   // +0x90
    u8 format = 0;                       // +0xb8
    u8 maxLevels = 0;
    u8 state = 0;
    u8 unkbb[5] = {};

    u32 GetWidth() const;
    u32 GetHeight() const;
};
static_assert(NN_OFFSETOF(ShownTexture, shape) == 0x40);
static_assert(NN_OFFSETOF(ShownTexture, textureId) == 0x68);
static_assert(NN_OFFSETOF(ShownTexture, registeredShape) == 0x90);
static_assert(NN_OFFSETOF(ShownTexture, format) == 0xb8);
static_assert(sizeof(ShownTexture) == 0xc0);

/// The texture a texture sampler or texture data shows
inline ShownTexture& GetShown(void* pSampler) { return *static_cast<ShownTexture*>(pSampler); }
inline const ShownTexture& GetShown(const DynamicTexture& texture) { return reinterpret_cast<const ShownTexture&>(texture); }
/// The texture a target shows (it comes after the target's table of virtual functions)
ShownTexture& GetShown(RenderTarget& target);

/// The reference to the old texture is given back, one to the new is taken
void SetShown(ShownTexture& shown, const ShownTexture& texture);
/// The sampler shows the texture; it is registered again at its next use
void SetSamplerTexture(void* pSampler, const ShownTexture& texture);
/// The target shows the texture, its layer and level stay
void SetTargetTexture(RenderTarget& target, const ShownTexture& texture);

/// A dynamic texture (the address of its name tells the memory of one place from that of others), and one given back
DynamicTexture& AllocateTexture(DrawHolder& holder, const DynamicTextureDesc& desc);
void FreeTexture(void*& pTexture);

}  // namespace agl::record
