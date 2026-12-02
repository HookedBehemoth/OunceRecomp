#include <cfloat>
#include <cmath>

#include "agl/agl_OcclusionDepth.h"

namespace agl {

namespace {

constexpr u32 kOcclusionDepthFormat = 0x5c;   // the depth target's agl format
constexpr u32 kOcclusionColorFormat = 0x1a;   // the color target's
constexpr u32 kNoSlot = 0xffffffffu;
constexpr u16 kTarget2DArray = 3u;

}  // namespace

void DepthBufferEx::BindDepthGrid(JobHolder& holder, const ShaderProgram& program, u32 slot) const {
    viewBlock.Bind(holder, program.GetUniformBlockLocation(0), 0);
    workBlock.Bind(holder, program.GetStorageBlockLocation(0), 0);
    if (slot == kNoSlot) return;
    occlusionData[static_cast<s32>(slot)].Bind(holder, program.GetStorageBlockLocation(1), 0);
}

void DepthBufferEx::DrawOcclusionDepth(JobHolder& holder, OcclusionDepthCallback& callback, void* pViewElement,
                                       const OcclusionDepthGlobals& globals) {
    // The depth target: 8 pixels a grid cell
    DynamicTextureDesc depthDesc;
    depthDesc.pName = "agl::utl::DepthBufferEx::OcclusionDepthBuffer";
    depthDesc.format = kOcclusionDepthFormat;
    depthDesc.type = 1;
    depthDesc.width = gridX << 3;
    depthDesc.height = gridY << 3;
    depthDesc.depth = 1;
    depthDesc.mipLevels = 1;
    TextureData* pDepthData = AllocDynamicTexture(*globals.ppAllocator, holder, depthDesc, 1);
    RenderTargetColor colorTarget;
    RenderTargetDepth depthTarget;
    depthTarget.ApplyTextureData(pDepthData, 0, 0);
    RenderBuffer renderBuffer;
    renderBuffer.SetRenderTargetDepth(&depthTarget);

    // A color target too when the buffer has one
    TextureData* pColorData = nullptr;
    if ((flags0d & Flag0d_ColorTarget) != 0) {
        DynamicTextureDesc colorDesc;
        colorDesc.pName = "agl::utl::DepthBufferEx::OcclusionColorBuffer";
        colorDesc.format = kOcclusionColorFormat;
        colorDesc.type = 1;
        colorDesc.width = depthDesc.width;
        colorDesc.height = depthDesc.height;
        colorDesc.depth = 1;
        colorDesc.mipLevels = 1;
        pColorData = AllocDynamicTexture(*globals.ppAllocator, holder, colorDesc, 1);
        colorTarget.ApplyTextureData(pColorData, colorTarget.GetMipLevel(), colorTarget.GetLayer());
        renderBuffer.SetRenderTargetColor(0, &colorTarget);
    }

    // The render buffer's size: the depth target's at its mip level
    const u32 mipLevel = depthTarget.GetMipLevel() & 31u;
    const u32 levelWidth = static_cast<u32>(depthTarget.GetWidth()) >> mipLevel;
    const u32 levelHeight = static_cast<u32>(depthTarget.GetHeight()) >> mipLevel;
    const u32 minHeight = depthTarget.GetImageDimension() == kTarget2DArray ? depthTarget.GetHeight() : 1u;
    const f32 width = static_cast<f32>(levelWidth > 1u ? levelWidth : 1u);
    const f32 height = static_cast<f32>(minHeight > levelHeight ? minHeight : levelHeight);
    renderBuffer.SetVirtualSize(width, height);
    renderBuffer.SetPhysicalArea(0.0f, 0.0f, width, height);

    // The viewport of that size (by the device rotation: modes 1 and 2 turn it)
    Viewport viewport;
    viewport.bounds.x0 = FLT_MAX;
    viewport.bounds.y0 = FLT_MAX;
    viewport.bounds.x1 = -FLT_MAX;
    viewport.bounds.y1 = -FLT_MAX;
    viewport.bounds.mode = *globals.pViewportMode;
    viewport.bounds.depthNear = 0.0f;
    viewport.bounds.depthFar = 1.0f;
    const u32 mode = static_cast<u32>(viewport.bounds.mode);
    if (mode == 0u || mode - 3u < 3u) {
        viewport.bounds.x0 = 0.0f;
        viewport.bounds.y0 = height > 0.0f ? 0.0f : height;
        viewport.bounds.x1 = width;
        viewport.bounds.y1 = std::fmax(height, 0.0f);
    } else if (mode - 1u <= 1u) {
        viewport.bounds.x0 = 0.0f;
        viewport.bounds.y0 = width > 0.0f ? 0.0f : width;
        viewport.bounds.x1 = height;
        viewport.bounds.y1 = std::fmax(width, 0.0f);
    }
    ApplyViewportScissor(viewport, holder, renderBuffer);

    RenderBufferClearValues clearValues;
    for (s32 i = 0; i < 8; ++i) clearValues.colors[i][3] = 1.0f;
    clearValues.depth = 1.0f;
    clearValues.stencil = 0;
    u32 clearFlags = RenderBufferClearFlag::kDepth;
    if (pColorData != nullptr) clearFlags |= RenderBufferClearFlag::kColor0;
    SetupRenderBuffer(renderBuffer, holder, viewport, 0, clearFlags, clearValues);

    // The occluders: the box, instanced over the grid, with the previous frame's occlusion data
    if ((flags10 & Flag10_OccluderDraw) != 0) {
        DrawState state;
        state.depthTest = 1;
        state.depthWrite = 1;
        state.flags = 0;
        state.colorMask = 0;
        state.Apply(holder);
        const ShaderProgram& program =
            *GetSystemShaderProgram(SystemShaderProgram::kOcclusionDepth)->pVariations->pDefault;
        program.Activate(holder);
        BindDepthGrid(holder, program, previousSlot);
        (*globals.ppVertexArrays)->box.Bind(holder);
        const IndexStream& mesh = (*globals.ppMeshes)->boxTriangles;
        if (mesh.indexCount != 0) {
            const u32 cellCount = gridY * gridX;
            if (cellCount < 2u) mesh.Draw(holder);
            else mesh.DrawInstanced(holder, 0, 0, cellCount);
        }
    }

    OcclusionDepthCallbackArg arg;
    arg.pHolder = &holder;
    arg.pDepthBuffer = this;
    arg.pViewElement = pViewElement;
    arg.hasColorTarget = pColorData != nullptr;
    callback.Invoke(arg);

    renderBuffer.End(holder);
    if (pColorData != nullptr) FreeDynamicTexture(*globals.ppAllocator, pColorData);
    FreeDynamicTexture(*globals.ppAllocator, pDepthData);
}

}  // namespace agl
