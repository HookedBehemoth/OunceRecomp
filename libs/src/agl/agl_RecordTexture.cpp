#include "agl/agl_RecordTexture.h"

#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"

namespace agl::record {

namespace {

void* GetAllocator() { return *static_cast<void**>(engine::GetAddresses().pDynamicTextures); }

}  // namespace

ShownTexture& GetShown(RenderTarget& target) { return reinterpret_cast<TargetData&>(target).texture; }

void SetShown(ShownTexture& shown, const ShownTexture& texture) { shown.Show(texture); }

void SetSamplerTexture(void* pSampler, const ShownTexture& texture) { static_cast<TextureSamplerData*>(pSampler)->Show(texture); }

void SetTargetTexture(RenderTarget& target, const ShownTexture& texture) {
    auto& data = reinterpret_cast<TargetData&>(target);
    data.Show(texture, data.level, data.layer);
}

DynamicTexture& AllocateTexture(DrawHolder& holder, const DynamicTextureDesc& desc) {
    const u64 caller = reinterpret_cast<u64>(desc.pName);
    return *static_cast<DynamicTexture*>(
        engine::GetCalls().dta_alloc(caller, GetAllocator(), &holder, const_cast<DynamicTextureDesc*>(&desc), 1));
}

DynamicTexture& AllocateTexture(DrawHolder& holder, const DynamicTextureDesc& desc, engine::TexturePlace place) {
    return *static_cast<DynamicTexture*>(engine::GetCalls().dta_alloc_at(static_cast<u32>(place), GetAllocator(), &holder, &desc, 1));
}

void FreeTexture(void*& pTexture) {
    if (pTexture != nullptr) engine::GetCalls().dta_free(GetAllocator(), pTexture);
    pTexture = nullptr;
}

}  // namespace agl::record
