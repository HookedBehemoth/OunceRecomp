#pragma once

#include <algorithm>

#include "agl/agl_Draw.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/types.h"

// What the passes of the depth of field and the bloom share: a pass over a render buffer, a sampler, uniforms, a quad.

namespace gsys {

inline u32 Max1(u32 size) {
    return size > 1 ? size : 1;
}

inline f32 GetWidth(const agl::TextureData& texture) {
    return static_cast<f32>(Max1(texture.GetWidth()));
}

inline f32 GetHeight(const agl::TextureData& texture) {
    return static_cast<f32>(std::max<u32>(texture.GetHeight(), texture.GetMinHeight()));
}

inline f32 GetWidth(const agl::RenderTarget& target) {
    return static_cast<f32>(Max1(target.GetWidth()));
}

inline f32 GetHeight(const agl::RenderTarget& target) {
    const u32 minHeight = target.GetImageDimension() == 3 ? target.GetHeight() : 1;
    return static_cast<f32>(std::max<u32>(target.GetHeight(), minHeight));
}

/// Binds the buffer's targets, its whole area, no depth test and no blending
inline agl::Viewport BeginPass(agl::JobHolder& holder, const agl::RenderBuffer& buffer, u32 colorMask) {
    agl::Viewport viewport;
    viewport.bounds = agl::CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(), agl::GetViewportMode());
    buffer.Begin(holder, 0);
    agl::ApplyViewportScissor(viewport, holder, buffer);
    agl::DrawState state;
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    if (colorMask != 0) state.colorMask = (state.colorMask & ~0xfu) | colorMask;
    state.Apply(holder);
    return viewport;
}

inline void BindSampler(agl::JobHolder& holder, const agl::ShaderProgram& program, u32 slot, ShadowTextureSampler& sampler) {
    program.state.Update(program);
    const s32 location = program.GetTextureLocation(slot);
    if (location == -1) return;
    sampler.Update();
    agl::BindTexture(holder, location, &sampler.viewId, &sampler.samplerId);
}

inline void BindUniforms(agl::JobHolder& holder, const agl::ShaderProgram& program, const void* pData, u64 size) {
    const agl::UniformBlock* pBlock = agl::AllocFrameUniformBlock(pData, size);
    program.state.Update(program);
    pBlock->Bind(&holder.commandBuffer, program.pUniformLocations[0].location, 0);
}

inline void DrawScreenQuad(agl::JobHolder& holder) {
    auto& vertices = const_cast<agl::VertexArray&>(agl::GetPrimitiveShapeVertexArrays().screenQuad);
    vertices.BindAttributes(holder);
    vertices.BindBuffers(holder);
    const agl::IndexMesh& mesh = agl::GetPrimitiveShapeMeshes().screenQuad;
    mesh.Draw(holder, mesh.indexCount, 1);
}

/// The size of a mip level of a sampled texture
inline f32 GetLevelWidth(const ShadowTextureSampler& sampler, u32 level) {
    return static_cast<f32>(Max1(static_cast<u32>(sampler.view.info.width) >> level));
}

inline f32 GetLevelHeight(const ShadowTextureSampler& sampler, u32 level) {
    const ShadowTextureInfo& info = sampler.view.info;
    const u32 minHeight = info.dimension == ShadowTextureDimension::Array2d ? info.height : 1;
    return static_cast<f32>(std::max<u32>(static_cast<u32>(info.height) >> level, minHeight));
}

}  // namespace gsys
