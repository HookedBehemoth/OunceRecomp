// The graphics system's lists of samplers and texture views: the game's.
#include "engine/engine_Calls.h"
#include "gsys/gsys_SunShadow.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

constexpr usize kSamplerState = 0xc0;   // in a texture sampler
constexpr usize kViewWords = 16;        // (more than NVN's texture view has)

}  // namespace

s32 RegisterSampler(TextureViewManager& manager, const ShadowTextureSampler& sampler) {
    const u8* pState = reinterpret_cast<const u8*>(&sampler) + kSamplerState;
    return static_cast<s32>(engine::GetCalls().sampler_desc_register(&manager, pState, nullptr));
}

void ReleaseSampler(s16& samplerId) { engine::GetCalls().sampler_desc_release(&samplerId); }

void RegisterSamplerTexture(ShadowTextureSampler& sampler, const u8* pSwizzle) {
    if (pSwizzle == nullptr) {
        engine::GetCalls().desc_reregister(&sampler, nullptr, 0);
        return;
    }
    u64 view[kViewWords] = {};
    nvn::GetProcs().TextureViewSetDefaults(view);
    nvn::GetProcs().TextureViewSetSwizzle(view, pSwizzle[0], pSwizzle[1], pSwizzle[2], pSwizzle[3]);
    engine::GetCalls().desc_reregister(&sampler, view, 0);
}

}  // namespace gsys
