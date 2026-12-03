// The registrations of a texture sampler: agl's
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_SunShadow.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

s32 RegisterSampler(TextureViewManager&, const ShadowTextureSampler& sampler) {
    return agl::RegisterSampler(agl::GetRenderManager(), reinterpret_cast<const agl::TextureSamplerData&>(sampler).desc, nullptr);
}

void ReleaseSampler(s16& samplerId) { agl::ReleaseSampler(samplerId); }

void RegisterSamplerTexture(ShadowTextureSampler& sampler, const u8* pSwizzle) {
    auto& texture = reinterpret_cast<agl::TextureSamplerData&>(sampler);
    if (pSwizzle == nullptr) {
        texture.Reregister(nullptr, false);
        return;
    }
    u32 view[4] = {};
    nvn::GetProcs().TextureViewSetDefaults(view);
    nvn::GetProcs().TextureViewSetSwizzle(view, pSwizzle[0], pSwizzle[1], pSwizzle[2], pSwizzle[3]);
    texture.Reregister(view, false);
}

}  // namespace gsys
