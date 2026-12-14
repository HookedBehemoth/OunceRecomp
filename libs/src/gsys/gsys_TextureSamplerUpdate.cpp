// A texture sampler's registrations, brought up to date.
#include "agl/agl_DirtyWord.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

namespace {
constexpr u32 kSamplerBits = 0x3e;   // all but Dirty_Texture
}

bool ShadowTextureSampler::Update() {
    return agl::UpdateDirty(dirty, [this](u32 bits) {
        if ((bits & kSamplerBits) != 0) {
            const s32 id = RegisterSampler(*agl::s_pRenderManager, *this);
            ReleaseSampler(samplerId);
            samplerId = static_cast<s16>(id);
        }
        if ((bits & Dirty_Texture) != 0) {
            if ((flags & Flag_Swizzle) != 0) {
                RegisterSamplerTexture(*this, viewSwizzle);
                flags |= Flag_SwizzleRegistered;
            } else if ((flags & Flag_SwizzleRegistered) != 0) {
                RegisterSamplerTexture(*this, nullptr);
                flags &= static_cast<u8>(~Flag_SwizzleRegistered);
            }
        }
    });
}

}  // namespace gsys
