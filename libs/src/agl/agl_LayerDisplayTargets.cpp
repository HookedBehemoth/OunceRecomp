#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_Layer.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "nn/util/util_MinMax.h"

// The targets a layer display draws to when it does not draw to the window's
namespace agl::lyr {

namespace {

/// Memory of the frame's allocator in place of what the display had; pZcull: gets the memory for what the GPU skips
DynamicTexture* Allocate(DynamicTexture*& pMemory, const char* pName, TextureFormat format, s32 samples, const s32 (&size)[2], GPUMemAddress* pZcull,
                         engine::TexturePlace place, DynamicTextureDescFlag flags) {
    if (pMemory != nullptr) s_pDynamicTextureAllocator->Free(*pMemory);
    pMemory = nullptr;
    const DynamicTextureDesc desc{.pName = pName,
                                  .format = format,
                                  .type = samples == 0 ? DynamicTextureShape::Type_2d : DynamicTextureShape::Type_2dMultisample,
                                  .width = static_cast<u32>(size[0]),
                                  .height = static_cast<u32>(size[1]),
                                  .pExtra = pZcull,
                                  .samples = static_cast<u32>(samples),
                                  .flags = flags};
    pMemory = record::AllocateKeptTexture(desc, place);
    return pMemory;
}

}  // namespace

void LayerDisplay::SetUpTargets(s32 samples, const LayerDisplay* pShared, TextureFormat colorFormat, s32 colorIndex, TextureFormat depthFormat,
                                s32 depthIndex, bool hasZcullMemory) {
    const u32 width = static_cast<u32>(screenSize[0]);
    const u32 height = static_cast<u32>(screenSize[1]);
    const auto setUp = [&](TextureData& texture, TextureFormat format, s32 textureSamples, DynamicTextureShapeFlag shapeFlags) {
        texture.format = format;
        texture.SetUpShape(textureSamples < 1 ? DynamicTextureShape::Type_2d : DynamicTextureShape::Type_2dMultisample, width, height, 1, 1,
                           shapeFlags, static_cast<u8>(nn::util::Max(textureSamples, 0)));
    };
    // (the game leaves Image out, though SMAA's compute writes the picture into the display's colour)
    setUp(ownColorTexture, colorFormat, samples, DynamicTextureShapeFlag::Image);
    setUp(ownDepthTexture, depthFormat, samples, DynamicTextureShapeFlag::None);
    setUp(blitTexture, colorFormat, 0, DynamicTextureShapeFlag::Image);

    if (pShared == nullptr) {
        const s32 memorySize[2] = {nn::util::Max(size[0], static_cast<s32>(width)), nn::util::Max(size[1], static_cast<s32>(height))};
        if (colorIndex != NoTarget) {
            GPUMemAddress zcull;
            ownColorTexture.PlaceOver(*Allocate(pColorMemory, "agl::RenderDisplay(color)", colorFormat, samples, memorySize, &zcull,
                                                engine::TexturePlace::DisplayColor, DynamicTextureDescFlag::Image), true);
            ownColorTarget.zcullMemory = zcull;
        }
        if (depthIndex != NoTarget) {
            GPUMemAddress zcull;
            ownDepthTexture.PlaceOver(*Allocate(pDepthMemory, "agl::RenderDisplay(depth)", depthFormat, samples, memorySize,
                                                hasZcullMemory ? &zcull : nullptr, engine::TexturePlace::DisplayDepth, DynamicTextureDescFlag::None), true);
            ownDepthTarget.SetZcullMemory(zcull);
        }
    } else {
        if (colorIndex != NoTarget) {
            ownColorTexture.PlaceOver(*pShared->pColorMemory, true);
            ownColorTarget.zcullMemory = pShared->ownColorTarget.zcullMemory;
            if (pShared->pBlitMemory != nullptr) blitTexture.PlaceOver(*pShared->pBlitMemory, true);
        }
        if (depthIndex != NoTarget) {
            ownDepthTexture.PlaceOver(*pShared->pDepthMemory, true);
            ownDepthTarget.SetZcullMemory(pShared->ownDepthTarget.zcullMemory);
        }
    }

    if (colorIndex == NoTarget) {
        renderBuffer.SetRenderTargetColor(0, nullptr);
    } else {
        renderBuffer.SetRenderTargetColor(0, &ownColorTarget);
        ownColorTarget.Show(ownColorTexture, ownColorTarget.level, ownColorTarget.layer);
    }
    if (depthIndex == NoTarget) {
        renderBuffer.SetRenderTargetDepth(nullptr);
    } else {
        renderBuffer.SetRenderTargetDepth(&ownDepthTarget);
        ownDepthTarget.Show(ownDepthTexture, ownDepthTarget.level, ownDepthTarget.layer);
    }
    if (pBlitMemory != nullptr) blitTarget.Show(*pBlitMemory, blitTarget.level, blitTarget.layer);
}

}  // namespace agl::lyr
