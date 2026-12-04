#include "agl/agl_RecordTexture.h"

#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"

namespace agl::record {

namespace {

DynamicTextureAllocator& GetAllocator() { return **static_cast<DynamicTextureAllocator**>(engine::GetAddresses().pDynamicTextures); }

}  // namespace

ShownTexture& GetShown(RenderTarget& target) { return reinterpret_cast<TargetData&>(target).texture; }

void SetShown(ShownTexture& shown, const ShownTexture& texture) { shown.Show(texture); }

void SetSamplerTexture(void* pSampler, const ShownTexture& texture) { static_cast<TextureSamplerData*>(pSampler)->Show(texture); }

void SetTargetTexture(RenderTarget& target, const ShownTexture& texture) {
    auto& data = reinterpret_cast<TargetData&>(target);
    data.Show(texture, data.level, data.layer);
}

DynamicTexture& AllocateTexture(DrawHolder& holder, const DynamicTextureDesc& desc, engine::TexturePlace place, bool isTransient) {
    return *static_cast<DynamicTexture*>(
        engine::DtaAllocAt(static_cast<u32>(place), &GetAllocator(), &holder, &desc, isTransient ? 1u : 0u));
}

bool IsPlanningTextures(const DrawHolder& holder) {
    return (GetAllocator().lanes[holder.worker].flags & DynamicTextureLane::Flag_Plan) != 0;
}

void FreeTexture(void*& pTexture) {
    if (pTexture != nullptr) GetAllocator().Free(*static_cast<DynamicTexture*>(pTexture));
    pTexture = nullptr;
}

}  // namespace agl::record
