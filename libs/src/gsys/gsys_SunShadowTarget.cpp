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


namespace {

/// The VSM program's uniforms: cInvTexSize (slot 0, a vector) and cSlice (slot 1 when the program has more than
/// one, else 0).
void SetVsmUniforms(ShadowShaderProgram& program, ShadowPassHolder* pHolder, const f32* pInvTexSize, f32 slice) {
    BindShaderProgram(program, pHolder);
    if (program.setupPending != 0) SetupShaderProgram(program);
    if (pInvTexSize != nullptr) {
        if (program.pUniforms[0].location != -1) SetShaderUniform(program.pUniforms[0], pHolder, 4, pInvTexSize);
        if (program.setupPending != 0) SetupShaderProgram(program);
    }
    const ShadowShaderUniform& sliceUniform = program.pUniforms[program.uniformCount > 1 ? 1 : 0];
    if (sliceUniform.location != -1) SetShaderUniform(sliceUniform, pHolder, 1, &slice);
    CommitShaderProgram(program, pHolder);
}

ShadowShaderProgram& GetVsmVariation(ShadowShaderVariations& variations, u32 index) {
    return variations.pOthers[index < variations.count ? index : 0];
}

/// Points the color target view at a texture, layer and slice; a change marks the view dirty.
void SetColorTarget(ShadowColorTargetView& view, const void* pTexture, u32 layer, u32 slice) {
    view.pTexture = pTexture;
    view.dirty |= 4;
    if (layer != view.layer) {
        view.dirty |= ShadowTargetDirty::Layer;
        view.layer = static_cast<u16>(layer);
    }
    if (slice != view.slice) {
        view.dirty |= ShadowTargetDirty::Slice;
        view.slice = static_cast<u8>(slice);
    }
}

/// Draws one fullscreen pass into the view and waits for its texture.
void DrawVsmPass(ShadowColorTargetView& view, ShadowPassHolder* pHolder, const ShadowFramebufferSize& framebuffer,
                 const ShadowViewport& viewport, const void* pTexture) {
    BeginShadowColorTarget(view, pHolder, framebuffer, viewport);
    DrawFullscreenQuad(pHolder);
    EndShadowColorTarget(framebuffer, pHolder);
    ShadowTextureBarrier(pTexture, pHolder, 2);
}

constexpr u32 kFormatRG32F = 0x27;

}  // namespace

void SunShadowTarget::DrawVarianceShadowMap(ShadowPassHolder* pHolder) {
    // The "vsm" target: as many layers as the depth array needs or has
    const s32 needed = GetShadowTextureLayerCount(*pDepthArray);
    const s32 have = pDepthArray->layerCount;
    const s32 layers = needed > have ? needed : have;
    ShadowTextureDesc desc;
    desc.pName = "vsm";
    desc.format = kFormatRG32F;
    desc.textureType = pDepthArray->textureType;
    desc.width = mapWidth;
    desc.height = mapHeight;
    desc.layerCount = layers;
    const u16 textureType = pDepthArray->textureType;
    AllocateShadowTexture(&pVsmTarget, pHolder, viewOverride, desc);
    CreateShadowTextureView(vsmView, pVsmTarget);
    pSampledView = vsmView;

    // The temporary the horizontal blur draws into
    ShadowTextureDesc tempDesc;
    tempDesc.pName = "vsm_temp";
    tempDesc.format = kFormatRG32F;
    tempDesc.textureType = ShadowDepthTextureType::Texture2D;
    tempDesc.width = mapWidth;
    tempDesc.height = mapHeight;
    void* const pTemp = AllocateShadowTemporary(pHolder, tempDesc, 1u & ~static_cast<u32>(viewOverride));
    flags750 = static_cast<u8>((flags750 & ~ShadowTargetFlag::Dirty) | viewOverride);

    // The target's size and the viewport (x and y swapped for the device rotations 1 and 2; empty past 5)
    const s32 width = mapWidth, height = mapHeight;
    ShadowFramebufferSize framebuffer;
    framebuffer.width = static_cast<f32>(width);
    framebuffer.height = static_cast<f32>(height);
    framebuffer.minX = static_cast<f32>(width < 0 ? width : 0);
    framebuffer.minY = static_cast<f32>(height < 0 ? height : 0);
    framebuffer.maxX = static_cast<f32>(width < 0 ? 0 : width);
    framebuffer.maxY = static_cast<f32>(height < 0 ? 0 : height);
    SetVsmDrawState(pHolder);
    ShadowViewport viewport;
    viewport.rotation = GetDeviceRotation();
    const u32 rotation = static_cast<u32>(viewport.rotation);
    if (rotation == 1 || rotation == 2) {
        viewport.minX = framebuffer.minY, viewport.maxX = framebuffer.maxY;
        viewport.minY = framebuffer.width > 0.0f ? 0.0f : framebuffer.width;
        viewport.maxY = framebuffer.width > 0.0f ? framebuffer.width : 0.0f;
    } else if (rotation <= 5) {
        viewport.minX = width <= 0 ? framebuffer.width : 0.0f;
        viewport.maxX = width <= 0 ? 0.0f : framebuffer.width;
        viewport.minY = framebuffer.height > 0.0f ? 0.0f : framebuffer.height;
        viewport.maxY = framebuffer.height > 0.0f ? framebuffer.height : 0.0f;
    }
    SetShadowViewportScissor(viewport, pHolder, framebuffer);
    BindFullscreenQuad(pHolder);

    // Per layer: the moments into the VSM layer, its horizontal blur into the temporary, the vertical blur back
    const f32 invTexSizeH[4] = {1.0f / framebuffer.width, 0.0f, framebuffer.height / framebuffer.width, 1.0f};
    const f32 invTexSizeV[4] = {0.0f, 1.0f / framebuffer.height, framebuffer.height / framebuffer.width, 1.0f};
    const bool isArray = textureType == ShadowDepthTextureType::Texture2DArray;
    ShadowColorTargetView view;
    for (u32 k = 0; k != static_cast<u32>(layers); k++) {
        const f32 slice = static_cast<f32>(k);

        ShadowShaderVariations& moments = GetVsmShaderVariations();
        ShadowShaderProgram& momentsProgram = isArray ? moments.pOthers[0] : *moments.pBase;
        SetVsmUniforms(momentsProgram, pHolder, nullptr, slice);
        BindShaderTexture(momentsProgram, pHolder, 0, {pDepthArray, {0, 0, 0}});
        SetColorTarget(view, pVsmTarget, k, 0);
        DrawVsmPass(view, pHolder, framebuffer, viewport, pVsmTarget);

        ShadowShaderProgram& blurH = GetVsmVariation(GetVsmShaderVariations(), isArray ? 2 : 1);
        SetVsmUniforms(blurH, pHolder, invTexSizeH, slice);
        BindShaderTexture(blurH, pHolder, 0, {pVsmTarget, {1, 1, 0}});
        SetColorTarget(view, pTemp, view.layer, view.slice);
        DrawVsmPass(view, pHolder, framebuffer, viewport, pTemp);

        ShadowShaderProgram& blurV = GetVsmVariation(GetVsmShaderVariations(), isArray ? 4 : 3);
        SetVsmUniforms(blurV, pHolder, invTexSizeV, slice);
        BindShaderTexture(blurV, pHolder, 0, {pTemp, {1, 1, 0}});
        SetColorTarget(view, pVsmTarget, k, 0);
        DrawVsmPass(view, pHolder, framebuffer, viewport, pVsmTarget);
    }
    // (with layers drawn, the temporary is freed unchecked: the passes read it)
    if (layers != 0 || pTemp != nullptr) FreeShadowTemporary(pTemp);
    FinishVarianceShadowMap();
}

}  // namespace gsys
