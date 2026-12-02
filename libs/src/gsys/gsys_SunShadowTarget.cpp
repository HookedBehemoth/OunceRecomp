// The sun shadow's target: its texture views' sync with the graphics system's (per view update).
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

void SunShadowTarget::SyncViews(s32 cascadeCount) {
    if (cascadeCount == 1 && (viewDescriptorSync & 1) == 0) {
        RefreshDepthView(&depthView, GetDefaultShadowView());
        return;
    }
    const ShadowViewSource& source = GetShadowViewSource();
    depthView.word00 = source.depthView.word00;
    depthView.word08 = source.depthView.word08;
    depthView.word10 = source.depthView.word10;
    depthView.word18 = source.depthView.word18;
    depthView.word20 = source.depthView.word20;
    depthView.word28 = source.depthView.word28;
    depthView.word30 = source.depthView.word30;
    depthView.word38 = source.depthView.word38;
    std::memcpy(depthView.block40, source.depthView.block40, sizeof depthView.block40);

    // The old view released and cleared (its word08 kept), then the source's taken
    TextureViewManager& manager = GetTextureViewManager();
    if (viewId != -1) {
        manager.ReleaseView(viewId);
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
        viewId = manager.ReferenceView(viewId, descriptor, viewExtra);
    }
    viewFlags2A0 = source.viewFlags2A0;
    viewFlags2A2 = source.viewFlags2A2;
    syncFlags |= 1;
}

}  // namespace gsys
