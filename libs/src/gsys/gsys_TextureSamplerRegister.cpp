// The registrations of a texture sampler: agl's
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/gfx/gfx_Texture.h"

namespace gsys {

s32 RegisterSampler(agl::RenderManager&, const ShadowTextureSampler& sampler) {
    return agl::RegisterSampler(agl::GetRenderManager(), sampler.desc, nullptr);
}

void ReleaseSampler(s16& samplerId) { agl::ReleaseSampler(samplerId); }

void RegisterSamplerTexture(ShadowTextureSampler& sampler, const u8* pSwizzle) {
    if (pSwizzle == nullptr) {
        sampler.Reregister(nullptr, false);
        return;
    }
    NvnTextureViewObject view = {};
    nn::gfx::TextureView::SetDefaults(&view);
    nn::gfx::TextureView::SetSwizzle(&view, static_cast<nn::gfx::NvnTextureSwizzle>(pSwizzle[0]), static_cast<nn::gfx::NvnTextureSwizzle>(pSwizzle[1]),
                                     static_cast<nn::gfx::NvnTextureSwizzle>(pSwizzle[2]), static_cast<nn::gfx::NvnTextureSwizzle>(pSwizzle[3]));
    sampler.Reregister(&view, false);
}

}  // namespace gsys
