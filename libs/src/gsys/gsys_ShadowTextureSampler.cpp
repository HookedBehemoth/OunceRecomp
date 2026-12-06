// The shadow targets' samplers: the texture they show and its registered view.
#include <cstring>

#include "gsys/gsys_SunShadow.h"

namespace gsys {

TextureViewSlot& TextureViewManager::GetSlot(s32 id) const {
    const u32 index = static_cast<u32>(id - static_cast<s32>(idBase));
    return pSlots[index < slotCount ? static_cast<s32>(index) : 0];
}

s32 TextureViewManager::ReferenceView(s32 id, const ShadowViewDescriptor& descriptor, const void* pExtra) {
    TextureViewSlot& slot = GetSlot(id);
    const s32 count = slot.refCount;
    slot.refCount = count + 1;
    if (count != 0) return id;
    slot.refCount = 0;
    return RegisterView(descriptor, pExtra, nullptr, "countup", 0);
}

void TextureViewManager::ReleaseView(s32 id) {
    TextureViewSlot& slot = GetSlot(id);
    const s32 count = slot.refCount;
    slot.refCount = count - 1;
    if (count != 1) return;
    liveCount -= 1;
    nn::os::LockMutex(&mutex);
    TextureViewFreeList& list = freeLists[freeListIndex < 2 ? freeListIndex : 0];
    if (list.count < list.capacity) {
        list.ppItems[list.count] = &slot;
        list.count += 1;
    }
    nn::os::UnlockMutex(&mutex);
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
        s_pTextureViewManager->ReleaseView(textureId);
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
        textureId = s_pTextureViewManager->ReferenceView(textureId, descriptor, &registeredShape);
    }
    format = source.format;
    maxLevels = source.maxLevels;
    state = source.state;
}

void SunShadowTarget::SyncSampledView() {
    static_cast<ShadowTextureSampler*>(pSampledView)->ApplyTextureData(GetSampledViewSource());
}

}  // namespace gsys
