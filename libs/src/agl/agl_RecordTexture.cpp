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
    return *static_cast<DynamicTexture*>(
        engine::DtaAllocAt(static_cast<u32>(place), s_pDynamicTextureAllocator, &holder, &desc, isTransient ? 1u : 0u));
}

DynamicTexture* AllocateKeptTexture(const DynamicTextureDesc& desc, engine::TexturePlace place) {
    return static_cast<DynamicTexture*>(engine::DtaAllocAt(static_cast<u32>(place), s_pDynamicTextureAllocator, nullptr, &desc, 0));
}

bool IsPlanningTextures(const DrawHolder& holder) {
    return NN_UTIL_HAS_ANY(s_pDynamicTextureAllocator->lanes[holder.worker].flags, DynamicTextureLaneFlag::Plan);
}

void FreeTexture(void*& pTexture) {
    if (pTexture != nullptr) s_pDynamicTextureAllocator->Free(*static_cast<DynamicTexture*>(pTexture));
    pTexture = nullptr;
}

}  // namespace agl::record
