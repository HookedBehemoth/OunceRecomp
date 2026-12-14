// The shadow targets' samplers: the texture they show and its registered view.
#include <cstring>

#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

s32 ReferenceView(agl::RenderManager& manager, s32 id, const ShadowViewDescriptor& descriptor, const void* pExtra) {
    agl::RegisteredTexture& texture = manager.GetTexture(id);
    const s32 count = texture.references;
    texture.references = count + 1;
    if (count != 0) return id;
    texture.references = 0;
    return RegisterView(manager, descriptor, pExtra, nullptr, "countup", 0);
}

void ReleaseView(agl::RenderManager& manager, s32 id) {
    agl::RegisteredTexture& texture = manager.GetTexture(id);
    const s32 count = texture.references;
    texture.references = count - 1;
    if (count != 1) return;
    manager.registeredCount -= 1;
    nn::os::LockMutex(&manager.textureMutex);
    manager.releasedTextures[manager.releasedList < 2 ? manager.releasedList : 0].Add(&texture);
    nn::os::UnlockMutex(&manager.textureMutex);
}

void ShadowTextureSampler::ApplyTextureData(const ShadowViewSource& source) {
    ApplyView(source);
    dirty |= Dirty_Texture;
}

void ShadowTextureSampler::ApplyView(const ShadowViewSource& source) {
    memory = source.memory;
    secondMemory = source.secondMemory;
    shape = source.shape;

    // The old view released and cleared, then the source's taken
    if (textureId != -1) {
        ReleaseView(*agl::s_pRenderManager, textureId);
        textureId = -1;
        registeredMemory = {};
        registeredShape = {};
    }
    textureId = source.textureId;
    registeredMemory = source.registeredMemory;
    registeredShape = source.registeredShape;
    if (textureId != -1) {
        ShadowViewDescriptor descriptor;
        std::memcpy(&descriptor, &registeredMemory, sizeof descriptor);
        textureId = ReferenceView(*agl::s_pRenderManager, textureId, descriptor, &registeredShape);
    }
    format = source.format;
    maxLevels = source.maxLevels;
    state = source.state;
}

void SunShadowTarget::SyncSampledView() {
    static_cast<ShadowTextureSampler*>(pSampledView)->ApplyTextureData(GetSampledViewSource());
}

}  // namespace gsys
