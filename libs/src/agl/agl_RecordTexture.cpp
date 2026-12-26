#include "agl/agl_RecordTexture.h"

#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"

namespace agl::record {

ShownTexture& GetShown(RenderTarget& target) { return target.texture; }

void SetShown(ShownTexture& shown, const ShownTexture& texture) { shown.Show(texture); }

void SetSamplerTexture(void* pSampler, const ShownTexture& texture) { static_cast<TextureSamplerData*>(pSampler)->Show(texture); }

void SetTargetTexture(RenderTarget& target, const ShownTexture& texture) {
    target.Show(texture, target.level, target.layer);
}

DynamicTexture& AllocateTexture(DrawHolder& holder, const DynamicTextureDesc& desc, engine::TexturePlace place, bool isTransient) {
    return *s_pDynamicTextureAllocator->Allocate(&holder, desc, isTransient ? 1u : 0u, static_cast<guest::ReturnAddress>(place));
}

DynamicTexture* AllocateKeptTexture(const DynamicTextureDesc& desc, engine::TexturePlace place) {
    return s_pDynamicTextureAllocator->Allocate(nullptr, desc, 0, static_cast<guest::ReturnAddress>(place));
}

bool IsPlanningTextures(const DrawHolder& holder) {
    return NN_UTIL_HAS_ANY(s_pDynamicTextureAllocator->lanes[holder.worker].flags, DynamicTextureLaneFlag::Plan);
}

void FreeTexture(void*& pTexture) {
    if (pTexture != nullptr) s_pDynamicTextureAllocator->Free(*static_cast<DynamicTexture*>(pTexture));
    pTexture = nullptr;
}

}  // namespace agl::record
