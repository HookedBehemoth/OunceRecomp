#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_RenderTarget.h"
#include "engine/engine_Calls.h"

namespace agl::record {

/// A texture as a sampler or a target holds it, with a reference to its id. A dynamic texture begins with the same fields
using ShownTexture = RegisteredTextureData;

/// The texture a texture sampler or texture data shows
inline ShownTexture& GetShown(void* pSampler) { return *static_cast<ShownTexture*>(pSampler); }
inline const ShownTexture& GetShown(const DynamicTexture& texture) { return texture; }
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
/// The same at a place where the game's code allocates too: both take the same memory
DynamicTexture& AllocateTexture(DrawHolder& holder, const DynamicTextureDesc& desc, engine::TexturePlace place);
void FreeTexture(void*& pTexture);

}  // namespace agl::record
