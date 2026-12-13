#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_RenderTarget.h"
#include "engine/engine_Calls.h"

namespace agl::record {

/// A texture as a sampler or a target holds it, with a reference to its id. A dynamic texture begins with the same fields
using ShownTexture = TextureData;

/// The texture a texture sampler or texture data shows
inline ShownTexture& GetShown(void* pSampler) { return *static_cast<ShownTexture*>(pSampler); }
inline const ShownTexture& GetShown(const void* pSampler) { return *static_cast<const ShownTexture*>(pSampler); }
inline const ShownTexture& GetShown(const DynamicTexture& texture) { return texture; }
/// The texture a target shows (it comes after the target's table of virtual functions)
ShownTexture& GetShown(RenderTarget& target);

/// The reference to the old texture is given back, one to the new is taken
void SetShown(ShownTexture& shown, const ShownTexture& texture);
/// The sampler shows the texture; it is registered again at its next use
void SetSamplerTexture(void* pSampler, const ShownTexture& texture);
/// The target shows the texture, its layer and level stay
void SetTargetTexture(RenderTarget& target, const ShownTexture& texture);

/// A dynamic texture at a place where the game's code allocates too: both take the same memory. isTransient: it is given back
/// in the frame
DynamicTexture& AllocateTexture(DrawHolder& holder, const DynamicTextureDesc& desc, engine::TexturePlace place, bool isTransient = true);
/// A dynamic texture that stays until it is given back, allocated with no holder (null: no room)
DynamicTexture* AllocateKeptTexture(const DynamicTextureDesc& desc, engine::TexturePlace place);
/// It is given back, and the pointer is null
void FreeTexture(void*& pTexture);
inline void FreeTexture(DynamicTexture*& pTexture) {
    void* p = pTexture;
    FreeTexture(p);
    pTexture = static_cast<DynamicTexture*>(p);
}
/// Whether the holder's worker only plans its textures, so that nothing is drawn (f_809ebf30)
bool IsPlanningTextures(const DrawHolder& holder);

}  // namespace agl::record
