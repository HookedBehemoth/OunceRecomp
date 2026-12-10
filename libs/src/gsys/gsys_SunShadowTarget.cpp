// The sun shadow's target: its texture views' sync with the graphics system's (per view update).
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_Math.h"

#include "gsys/gsys_SunShadow.h"

namespace gsys {

void SunShadowTarget::SyncViews(s32 cascadeCount) {
    if (cascadeCount == 1 && (viewDescriptorSync & 1) == 0) {
        RefreshDepthView(&depthView, GetDefaultShadowView());
        return;
    }
    depthView.ApplyTextureData(GetShadowViewSource());
}

ShadowViewport CalcCascadeScissor(f32 viewWidth, f32 viewHeight, f32 margin, const nn::util::Float2& offset,
                                  const nn::util::Float2& scale) {
    const f32 left = nn::util::math::floor(viewWidth * offset.x - margin);
    const f32 bottom = nn::util::math::floor(viewHeight * offset.y - margin);
    const f32 minX = left < 0.0f ? 0.0f : left;
    const f32 minY = bottom < 0.0f ? 0.0f : bottom;
    const f32 width = nn::util::math::ceil(viewWidth * scale.x + (margin + margin));
    const f32 height = nn::util::math::ceil(viewHeight * scale.y + (margin + margin));
    const f32 maxX = (viewWidth < width ? viewWidth : width) + minX;
    const f32 maxY = (viewHeight < height ? viewHeight : height) + minY;
    ShadowViewport scissor;
    scissor.minX = minX < maxX ? minX : maxX;
    scissor.maxX = minX < maxX ? maxX : minX;
    scissor.minY = minY < maxY ? minY : maxY;
    scissor.maxY = minY < maxY ? maxY : minY;
    return scissor;
}

void SunShadowTarget::BeginCascade(agl::JobHolder* pHolder, s32 cascade, const nn::util::Float2& scissorOffset,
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
    viewport.rotation = agl::s_ViewportMode;
    if (viewport.rotation == sead::DeviceRotation::kRot90 || viewport.rotation == sead::DeviceRotation::kRot270) {
        viewport.minX = viewMinY, viewport.minY = viewMinX, viewport.maxX = viewMaxY, viewport.maxY = viewMaxX;
    } else if (static_cast<u32>(viewport.rotation) <= static_cast<u32>(sead::DeviceRotation::kFlipY)) {
        viewport.minX = viewMinX, viewport.minY = viewMinY, viewport.maxX = viewMaxX, viewport.maxY = viewMaxY;
    }
    SetShadowViewport(viewport, pHolder, passTarget);
    if (scissorEnabled == 1) {
        ShadowViewport scissor = CalcCascadeScissor(width, height, scissorMargin, scissorOffset, scissorScale);
        scissor.rotation = agl::s_ViewportMode;
        SetShadowScissor(scissor, pHolder, passTarget);
    }

    // The render target, cleared to 1
    f32 clearValues[33];
    for (f32& value : clearValues) value = 1.0f;
    const u32 clearFlags = (clear & 1) != 0 ? 0x100u : 0u;
    SetupShadowRenderTarget(passTarget, pHolder, viewport, clearFlags, clearFlags, clearValues);
}

}  // namespace gsys
