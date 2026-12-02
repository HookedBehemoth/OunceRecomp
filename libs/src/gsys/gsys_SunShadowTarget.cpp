// The sun shadow's target: its texture views' sync with the graphics system's (per view update).
#include <cmath>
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

ShadowViewport CalcCascadeScissor(f32 viewWidth, f32 viewHeight, f32 margin, const nn::util::Float2& offset,
                                  const nn::util::Float2& scale) {
    const f32 left = std::floor(viewWidth * offset.x - margin);
    const f32 bottom = std::floor(viewHeight * offset.y - margin);
    const f32 minX = left < 0.0f ? 0.0f : left;
    const f32 minY = bottom < 0.0f ? 0.0f : bottom;
    const f32 width = std::ceil(viewWidth * scale.x + (margin + margin));
    const f32 height = std::ceil(viewHeight * scale.y + (margin + margin));
    const f32 maxX = (viewWidth < width ? viewWidth : width) + minX;
    const f32 maxY = (viewHeight < height ? viewHeight : height) + minY;
    ShadowViewport scissor;
    scissor.minX = minX < maxX ? minX : maxX;
    scissor.maxX = minX < maxX ? maxX : minX;
    scissor.minY = minY < maxY ? minY : maxY;
    scissor.maxY = minY < maxY ? maxY : minY;
    return scissor;
}

void SunShadowTarget::BeginCascade(ShadowPassHolder* pHolder, s32 cascade, const nn::util::Float2& scissorOffset,
                                   const nn::util::Float2& scissorScale, u32 clear) {
    // The depth array reallocated when flagged
    if ((flags750 & ShadowTargetFlag::Reallocate) != 0) {
        const s32 needed = GetNeededLayerCount();
        const s32 layers = needed > minLayers ? needed : minLayers;
        const u32 arg = allocArg;
        Release();
        if (pDepthBlock != nullptr) FreeShadowBlock(pDepthBlock);
        pDepthBlock = nullptr;
        if (pBlock4E0 != nullptr) FreeShadowBlock(pBlock4E0);
        pBlock4E0 = nullptr;
        AllocateSunShadowTarget(this, pHolder, layers, arg);
        flags750 &= ~ShadowTargetFlag::Reallocate;
    }

    // The layer and slice of the cascade
    s32 newLayer = cascade, newSlice = 0;
    if ((flags750 & ShadowTargetFlag::SliceByLayers) != 0 && layersPerSlice != 0) {
        newSlice = cascade / static_cast<s32>(layersPerSlice);
        newLayer = cascade - newSlice * static_cast<s32>(layersPerSlice);
    }
    if (static_cast<u32>(newLayer) != layer) {
        dirty |= ShadowTargetDirty::Layer;
        layer = static_cast<u16>(newLayer);
    }
    if (static_cast<u32>(newSlice) != slice) {
        dirty |= ShadowTargetDirty::Slice;
        slice = static_cast<u8>(newSlice);
    }

    // The view: the map divided among the slices
    const f32 scaleBySlice = 1.0f / static_cast<f32>(slice + 1u);
    const f32 width = scaleBySlice * static_cast<f32>(mapWidth);
    const f32 height = scaleBySlice * static_cast<f32>(mapHeight);
    for (u64& word : cleared708) word = 0;
    bindAddress = reinterpret_cast<u64>(&reserved5E0);
    viewWidth = width;
    viewHeight = height;
    viewMinX = width > 0.0f ? 0.0f : width;
    viewMinY = height > 0.0f ? 0.0f : height;
    viewMaxX = width > 0.0f ? width : 0.0f;
    viewMaxY = height > 0.0f ? height : 0.0f;

    // The viewport (x and y swapped for the device rotations 1 and 2; empty past 5)
    ShadowViewport viewport;
    viewport.rotation = GetDeviceRotation();
    const u32 rotation = static_cast<u32>(viewport.rotation);
    if (rotation == 1 || rotation == 2) {
        viewport.minX = viewMinY, viewport.minY = viewMinX, viewport.maxX = viewMaxY, viewport.maxY = viewMaxX;
    } else if (rotation <= 5) {
        viewport.minX = viewMinX, viewport.minY = viewMinY, viewport.maxX = viewMaxX, viewport.maxY = viewMaxY;
    }
    SetShadowViewport(viewport, pHolder, passTarget);
    if (scissorEnabled == 1) {
        ShadowViewport scissor = CalcCascadeScissor(width, height, scissorMargin, scissorOffset, scissorScale);
        scissor.rotation = GetDeviceRotation();
        SetShadowScissor(scissor, pHolder, passTarget);
    }

    // The render target, cleared to 1
    f32 clearValues[33];
    for (f32& value : clearValues) value = 1.0f;
    const u32 clearFlags = (clear & 1) != 0 ? 0x100u : 0u;
    SetupShadowRenderTarget(passTarget, pHolder, viewport, clearFlags, clearFlags, clearValues);
}

}  // namespace gsys
