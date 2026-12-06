// A texture bound to a program's slot.
#include "agl/agl_Draw.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"

namespace agl {

void BindTexture(JobHolder& holder, s32 location, const s32* pTextureId, const s16* pSamplerId) {
    if (*pTextureId == -1 || *pSamplerId == -1) return;
    BindTextureLocation(&holder.commandBuffer, static_cast<u32>(location),
                        nn::gfx::DescriptorSlot(static_cast<u64>(static_cast<s64>(*pTextureId))),
                        nn::gfx::DescriptorSlot(static_cast<u64>(static_cast<s64>(*pSamplerId))));
}

void ShaderProgram::BindTextureSampler(JobHolder& holder, s32 slot, const TextureSampler& sampler) const {
    state.Update(*this);
    const s32 location = GetTextureLocation(static_cast<u32>(slot));
    if (location == -1) return;
    auto& registered = const_cast<TextureSampler&>(sampler);
    registered.Refresh();
    BindTexture(holder, location, &registered.textureId, &registered.samplerId);
}

}  // namespace agl
