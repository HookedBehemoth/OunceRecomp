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
    view.word00 = source.depthView.word00;
    view.word08 = source.depthView.word08;
    view.word10 = source.depthView.word10;
    view.word18 = source.depthView.word18;
    view.word20 = source.depthView.word20;
    view.word28 = source.depthView.word28;
    view.word30 = source.depthView.word30;
    view.word38 = source.depthView.word38;
    view.info = source.depthView.info;

    // The old view released and cleared (its word08 kept), then the source's taken
    if (viewId != -1) {
        GetTextureViewManager().ReleaseView(viewId);
        viewId = -1;
        viewDescriptor.word00 = 0;
        viewDescriptor.word10 = 0;
        viewDescriptor.word18 = 0;
        std::memset(viewExtra, 0, sizeof viewExtra);
    }
    viewId = source.viewId;
    viewDescriptor.word00 = source.viewDescriptor.word00;
    viewDescriptor.word08 = source.viewDescriptor.word08;
    viewDescriptor.word10 = source.viewDescriptor.word10;
    viewDescriptor.word18 = source.viewDescriptor.word18;
    std::memcpy(viewExtra, source.viewExtra, sizeof viewExtra);
    if (viewId != -1) {
        // (the registration takes a copy of the four words)
        ShadowViewDescriptor descriptor;
        descriptor.word00 = viewDescriptor.word00;
        descriptor.word08 = viewDescriptor.word08;
        descriptor.word10 = viewDescriptor.word10;
        descriptor.word18 = viewDescriptor.word18;
        viewId = GetTextureViewManager().ReferenceView(viewId, descriptor, viewExtra);
    }
    viewFlags = source.viewFlags;
    viewFlagsBA = source.viewFlagsBA;
}

void SunShadowTarget::SyncSampledView() {
    static_cast<ShadowTextureSampler*>(pSampledView)->ApplyTextureData(GetSampledViewSource());
}

}  // namespace gsys
