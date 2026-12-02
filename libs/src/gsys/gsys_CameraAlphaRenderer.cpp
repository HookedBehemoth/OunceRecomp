#include <cfloat>
#include <cmath>

#include "gsys/gsys_CameraAlpha.h"
#include "nvn/nvn_Enum.h"

namespace gsys {

namespace {

constexpr u32 kColorFormat = 0x1e;   // agl texture formats
constexpr u32 kDepthFormat = 0x5c;
constexpr u16 kTarget2DArray = 3u;
constexpr u32 kSetupFlags = 0x101;   // pass_rt_setup's: color 0 and depth, cleared

void DrawMesh(agl::JobHolder& holder, const agl::IndexStream& mesh) {
    if (mesh.indexCount != 0) mesh.Draw(holder);
}

}  // namespace

void CameraAlphaItem::Draw(agl::JobHolder& holder, u32 location, bool lines) const {
    const agl::PrimitiveShapeVertexArrays& vertexArrays = agl::GetPrimitiveShapeVertexArrays();
    const agl::PrimitiveShapeMeshes& meshes = agl::GetPrimitiveShapeMeshes();
    const agl::VertexArray* pVertexArray;
    const agl::IndexStream* pTriangles;
    const agl::IndexStream* pLines;
    switch (static_cast<CameraAlphaShape>(shape)) {
    case CameraAlphaShape::kBox:
        pVertexArray = &vertexArrays.unk1e8;
        pTriangles = &meshes.boxTriangles;
        pLines = &meshes.boxLines;
        break;
    case CameraAlphaShape::kCylinder:
        pVertexArray = &vertexArrays.cylinder;
        pTriangles = &meshes.cylinders[2];
        pLines = &meshes.cylinderLines[2];
        break;
    case CameraAlphaShape::kShape1:
        pVertexArray = &vertexArrays.unk968;
        pTriangles = &meshes.unk1850;
        pLines = &meshes.unk18b8;
        break;
    case CameraAlphaShape::kShape2:
        pVertexArray = &vertexArrays.unk3c8;
        pTriangles = &meshes.unk2e70[2];
        pLines = &meshes.unk2fa8[2];
        break;
    default:
        return;
    }
    pVertexArray->Bind(holder);
    block.Bind(holder, location, 0);
    if (!lines) {
        DrawMesh(holder, *pTriangles);
        return;
    }

    agl::DrawState state;
    state.flags |= 1u;
    if (mode == 0) {
        state.depthTest = 1;
        state.depthWrite = 0;
        state.Apply(holder);
        DrawMesh(holder, *pTriangles);
        state.flags &= ~1u;
        state.Apply(holder);
        DrawMesh(holder, *pLines);
    } else {
        state.depthTest = 1;
        state.depthWrite = 1;
        state.Apply(holder);
        DrawMesh(holder, *pTriangles);
    }
}

void CameraAlphaRenderer::DrawDepthItems(agl::JobHolder& holder, u32 viewIndex, bool second) const {
    const CameraAlphaView& view = views.get(static_cast<s32>(viewIndex));
    const agl::ShaderProgramVariations& programs = *pDrawProgram->pVariations;
    const agl::ShaderProgram& program = second ? programs.pPrograms[programs.count > 1u ? 1 : 0] : *programs.pDefault;
    program.Activate(holder);
    view.block.Bind(holder, program.GetUniformBlockLocation(0), 0);
    results.Bind(holder, program.GetStorageBlockLocation(0), 0);
    for (s32 i = 0; i < depthItems.size(); ++i)
        depthItems[i]->Draw(holder, program.GetUniformBlockLocation(1), second);
}

void CameraAlphaRenderer::DrawColorItems(agl::JobHolder& holder, u32 viewIndex, const agl::TextureSampler* pTexture,
                                         bool second) const {
    const CameraAlphaView& view = views.get(static_cast<s32>(viewIndex));
    const agl::ShaderProgramVariations& programs = *pDrawProgram->pVariations;
    const agl::ShaderProgram& program = programs.pPrograms[second && programs.count > 1u ? 1 : 0];
    program.Activate(holder);
    view.block.Bind(holder, program.GetUniformBlockLocation(0), 0);
    results.Bind(holder, program.GetStorageBlockLocation(0), 0);
    if (pTexture != nullptr) program.BindTextureSampler(holder, 0, *pTexture);
    for (s32 i = 0; i < colorItems.size(); ++i)
        colorItems[i]->Draw(holder, program.GetUniformBlockLocation(1), second);
}

void CameraAlphaRenderer::Draw(agl::JobHolder& holder, u32 viewIndex) {
    // The compute, every frame
    const CameraAlphaView& view = views.get(static_cast<s32>(viewIndex));
    const agl::ShaderProgram& computeProgram = *pComputeProgram->pVariations->pDefault;
    computeProgram.Activate(holder);
    view.block.Bind(holder, computeProgram.GetUniformBlockLocation(0), 0);
    results.Bind(holder, computeProgram.GetStorageBlockLocation(0), 0);
    holder.commandBuffer.Dispatch(1, 1, 1);

    if ((flags & Flag_Draw) == 0) return;
    if (depthItems.size() == 0) return;
    if (colorItems.size() == 0) return;

    // The targets: a color and a depth texture of the view's size
    agl::DynamicTextureAllocator* pAllocator = agl::GetDynamicTextureAllocator();
    agl::DynamicTextureDesc desc;
    desc.pName = "Color";
    desc.format = kColorFormat;
    desc.type = 1;
    desc.width = view.width;
    desc.height = view.height;
    desc.depth = 1;
    desc.mipLevels = 1;
    desc.unk30 = 4;
    agl::TextureData* pColorData = agl::AllocDynamicTexture(pAllocator, holder, desc, 1);
    desc.pName = "Depth";
    desc.format = kDepthFormat;
    desc.width = view.width;
    desc.height = view.height;
    agl::TextureData* pDepthData = agl::AllocDynamicTexture(pAllocator, holder, desc, 1);
    agl::RenderTargetColor colorTarget;
    colorTarget.ApplyTextureData(pColorData, 0, 0);
    agl::RenderTargetDepth depthTarget;
    depthTarget.ApplyTextureData(pDepthData, 0, 0);
    agl::RenderBuffer renderBuffer;
    renderBuffer.SetRenderTargetColor(0, &colorTarget);
    renderBuffer.SetRenderTargetDepth(&depthTarget);

    // The render buffer's size: the color target's at its mip level
    const u32 mipLevel = colorTarget.GetMipLevel() & 31u;
    const u32 levelWidth = static_cast<u32>(colorTarget.GetWidth()) >> mipLevel;
    const u32 levelHeight = static_cast<u32>(colorTarget.GetHeight()) >> mipLevel;
    const u32 minHeight = colorTarget.GetImageDimension() == kTarget2DArray ? colorTarget.GetHeight() : 1u;
    const f32 width = static_cast<f32>(levelWidth > 1u ? levelWidth : 1u);
    const f32 height = static_cast<f32>(minHeight > levelHeight ? minHeight : levelHeight);
    renderBuffer.SetVirtualSize(width, height);
    renderBuffer.SetPhysicalArea(0.0f, 0.0f, width, height);

    // The depth items: depth test and write, back faces culled
    agl::DrawState state;
    state.flags &= ~1u;
    agl::Viewport viewport;
    viewport.bounds.x0 = FLT_MAX;
    viewport.bounds.y0 = FLT_MAX;
    viewport.bounds.x1 = -FLT_MAX;
    viewport.bounds.y1 = -FLT_MAX;
    viewport.bounds.mode = agl::GetViewportMode();
    viewport.bounds.depthNear = 0.0f;
    viewport.bounds.depthFar = 1.0f;
    const u32 mode = static_cast<u32>(viewport.bounds.mode);
    if (mode == 0u || mode - 3u < 3u) {
        viewport.bounds.x0 = width > 0.0f ? 0.0f : width;
        viewport.bounds.y0 = height > 0.0f ? 0.0f : height;
        viewport.bounds.x1 = std::fmax(width, 0.0f);
        viewport.bounds.y1 = std::fmax(height, 0.0f);
    } else if (mode - 1u < 2u) {
        viewport.bounds.x0 = height > 0.0f ? 0.0f : height;
        viewport.bounds.y0 = width > 0.0f ? 0.0f : width;
        viewport.bounds.x1 = std::fmax(height, 0.0f);
        viewport.bounds.y1 = std::fmax(width, 0.0f);
    }
    agl::ApplyViewportScissor(viewport, holder, renderBuffer);
    state.Apply(holder);
    agl::RenderBufferClearValues clearValues;
    for (s32 i = 0; i < 8; ++i) {
        clearValues.colors[i][0] = 1.0f;
        clearValues.colors[i][1] = 1.0f;
        clearValues.colors[i][2] = 1.0f;
        clearValues.colors[i][3] = 1.0f;
    }
    clearValues.depth = 1.0f;
    clearValues.stencil = 0;
    agl::SetupRenderBuffer(renderBuffer, holder, viewport, kSetupFlags, kSetupFlags, clearValues);
    DrawDepthItems(holder, viewIndex, false);
    renderBuffer.End(holder);

    // The colour items: depth test only, no culling, green / blue / alpha written, over the depth
    bool anyTarget = renderBuffer.GetRenderTargetDepth() != nullptr;
    for (s32 i = 0; i < agl::RenderBuffer::ColorTargetCount; ++i)
        if (renderBuffer.GetRenderTargetColor(i) != nullptr) anyTarget = true;
    if (anyTarget) {
        u32 barrier = nvn::BarrierBits_OrderFragments | nvn::BarrierBits_InvalidateTexture;
        if ((GetGraphicsBarrierFlags() & 2u) != 0) barrier |= nvn::BarrierBits_InvalidateL2Cache;
        holder.commandBuffer.Barrier(barrier);
    }
    state.colorMask = nvn::ChannelMask_G | nvn::ChannelMask_B | nvn::ChannelMask_A;
    state.cullMode = 0;
    state.depthTest = 1;
    state.depthWrite = 0;
    state.Apply(holder);
    agl::PushRenderBuffer(holder, renderBuffer, anyTarget ? "" : "Empty");
    renderBuffer.Bind(holder, 0, 0);
    agl::TextureSampler texture;
    texture.ApplyTextureData(*pColorData);
    DrawColorItems(holder, viewIndex, &texture, false);
    renderBuffer.End(holder);
    agl::FreeDynamicTexture(pAllocator, pColorData);
    agl::FreeDynamicTexture(pAllocator, pDepthData);
}

}  // namespace gsys
