#include "gsys/gsys_CameraAlpha.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

constexpr u32 kColorFormat = 0x1e;   // agl texture formats
constexpr u32 kDepthFormat = 0x5c;
constexpr u32 kSetupFlags = 0x101;   // pass_rt_setup's: color 0 and depth, cleared

void DrawMesh(agl::DrawHolder& holder, const agl::IndexStream& mesh) {
    agl::record::DrawIndices(holder, mesh, mesh.primitive, 1);
}

void BindView(agl::DrawHolder& holder, const CameraAlphaRenderer& renderer, const CameraAlphaView& view,
              const agl::ShaderProgram& program) {
    agl::record::BindProgram(holder, program);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, view.block, program.GetUniformBlockLocation(0), 0);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, renderer.results, program.GetStorageBlockLocation(0), 0);
}

}  // namespace

void CameraAlphaItem::Draw(agl::DrawHolder& holder, u32 location, bool lines) const {
    const agl::PrimitiveShapeVertexArrays& vertexArrays = agl::record::GetShapeVertexArrays();
    const agl::PrimitiveShapeMeshes& meshes = agl::record::GetShapeMeshes();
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
        pTriangles = &meshes.spheres[2].triangles;
        pLines = &meshes.spheres[2].lines;
        break;
    case CameraAlphaShape::kShape2:
        pVertexArray = &vertexArrays.unk3c8;
        pTriangles = &meshes.unk2e70[2];
        pLines = &meshes.unk2fa8[2];
        break;
    default:
        return;
    }
    agl::record::BindVertexStates(holder, *pVertexArray);
    agl::record::BindVertexBuffers(holder, *pVertexArray);
    agl::record::BindBlock(holder, block, location, 0);
    if (!lines) {
        DrawMesh(holder, *pTriangles);
        return;
    }

    agl::DrawState state;
    agl::record::Initialize(state);
    state.flags |= 1u;
    if (mode == 0) {
        state.depthTest = 1;
        state.depthWrite = 0;
        agl::record::Apply(holder, state);
        DrawMesh(holder, *pTriangles);
        state.flags &= ~1u;
        agl::record::Apply(holder, state);
        DrawMesh(holder, *pLines);
    } else {
        state.depthTest = 1;
        state.depthWrite = 1;
        agl::record::Apply(holder, state);
        DrawMesh(holder, *pTriangles);
    }
}

void CameraAlphaRenderer::DrawDepthItems(agl::DrawHolder& holder, u32 viewIndex, bool second) const {
    const CameraAlphaView& view = views.get(static_cast<s32>(viewIndex));
    const agl::ShaderProgramVariations& programs = *pDrawProgram->pVariations;
    const agl::ShaderProgram& program = second ? programs.pPrograms[programs.count > 1u ? 1 : 0] : *programs.pDefault;
    BindView(holder, *this, view, program);
    for (s32 i = 0; i < depthItems.size(); ++i)
        depthItems[i]->Draw(holder, program.GetUniformBlockLocation(1), second);
}

void CameraAlphaRenderer::DrawColorItems(agl::DrawHolder& holder, u32 viewIndex, agl::TextureSampler* pTexture, bool second) const {
    const CameraAlphaView& view = views.get(static_cast<s32>(viewIndex));
    const agl::ShaderProgramVariations& programs = *pDrawProgram->pVariations;
    const agl::ShaderProgram& program = programs.pPrograms[second && programs.count > 1u ? 1 : 0];
    BindView(holder, *this, view, program);
    if (pTexture != nullptr) agl::record::BindTexture(holder, program, 0, *pTexture);
    for (s32 i = 0; i < colorItems.size(); ++i)
        colorItems[i]->Draw(holder, program.GetUniformBlockLocation(1), second);
}

void CameraAlphaRenderer::Draw(agl::DrawHolder& holder, u32 viewIndex) {
    // The compute, every frame
    const CameraAlphaView& view = views.get(static_cast<s32>(viewIndex));
    const agl::ShaderProgram& computeProgram = *pComputeProgram->pVariations->pDefault;
    BindView(holder, *this, view, computeProgram);
    nn::gfx::CommandBuffer(holder.pCommands).Dispatch(1, 1, 1);

    if ((flags & Flag_Draw) == 0) return;
    if (depthItems.size() == 0) return;
    if (colorItems.size() == 0) return;

    // The targets: a color and a depth texture of the view's size
    const auto allocate = [&](const char* pName, u32 format, engine::TexturePlace place) {
        agl::DynamicTextureDesc desc;
        desc.pName = pName;
        desc.format = format;
        desc.type = 1;
        desc.width = view.width;
        desc.height = view.height;
        desc.depth = 1;
        desc.mipLevels = 1;
        desc.unk30 = 4;
        return static_cast<void*>(&agl::record::AllocateTexture(holder, desc, place));
    };
    void* pColorTexture = allocate("Color", kColorFormat, engine::TexturePlace::CameraAlphaColor);
    void* pDepthTexture = allocate("Depth", kDepthFormat, engine::TexturePlace::CameraAlphaDepth);
    {
        agl::record::LocalColorTarget colorTarget;
        colorTarget.SetTexture(pColorTexture);
        agl::record::LocalDepthTarget depthTarget;
        depthTarget.SetTexture(pDepthTexture);
        agl::record::LocalBuffer buffer;
        buffer.buffer.SetRenderTargetColor(0, &colorTarget.Get());
        buffer.buffer.SetRenderTargetDepth(&depthTarget.Get());
        buffer.SetSize(agl::record::GetSize(colorTarget.Get()));
        DrawDepthItemsInto(holder, viewIndex, buffer);

        agl::record::Sampler texture(false);
        texture.Set(pColorTexture);
        DrawColorItems(holder, viewIndex, &texture.Get(), false);
        agl::record::PopTarget(holder);
    }
    agl::record::FreeTexture(pColorTexture);
    agl::record::FreeTexture(pDepthTexture);
}

void CameraAlphaRenderer::DrawDepthItemsInto(agl::DrawHolder& holder, u32 viewIndex, agl::record::LocalBuffer& buffer) const {
    // The depth items: depth test and write, back faces culled
    agl::DrawState state;
    agl::record::Initialize(state);
    state.flags &= ~1u;
    agl::record::SetViewport(holder, buffer.viewport, buffer.buffer);
    agl::record::Apply(holder, state);
    agl::RenderBufferClearValues clearValues;
    for (auto& color : clearValues.colors) {
        for (f32& channel : color) channel = 1.0f;
    }
    clearValues.depth = 1.0f;
    clearValues.stencil = 0;
    agl::record::SetUpTargets(holder, buffer.buffer, buffer.viewport, kSetupFlags, kSetupFlags, clearValues);
    DrawDepthItems(holder, viewIndex, false);
    agl::record::PopTarget(holder);

    // The colour items: depth test only, no culling, green / blue / alpha written, over the depth
    constexpr u32 kTargetWrites = 2;
    agl::record::Barrier(holder, buffer.buffer, {kTargetWrites});
    state.colorMask = nn::gfx::ChannelMask_G | nn::gfx::ChannelMask_B | nn::gfx::ChannelMask_A;
    state.cullMode = 0;
    state.depthTest = 1;
    state.depthWrite = 0;
    agl::record::Apply(holder, state);
    agl::record::BeginTargets(holder, buffer.buffer, 0);
}

}  // namespace gsys
