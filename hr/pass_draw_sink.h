// The small graphics passes hr runs on libs code (the renderer's W3: agl::DepthBufferEx::DrawOcclusionDepth with the query
// set's agl::OcclusionQueryContext::DrawQueries; W4: gsys::CameraAlphaRenderer::Draw): while g_draw_sink is set on a
// thread, the engine functions libs declares for them (the dynamic textures, the render buffer's setup / push / bind /
// end, the viewport, the draw state, the primitive shapes' vertex arrays and index streams, the texture sampler, the
// depth pass's callback) go to it (hr/pass_draw_sink.cpp defines them). The NVN binds and draws go to the command
// buffer's backend and the program binds to g_program_sink, as for the compute passes.
#pragma once

#include <cstdint>

#include "agl/agl_Draw.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"

namespace hr {

struct DrawSink {
    virtual ~DrawSink() = default;
    /// AllocDynamicTexture: the texture hr gives the description (nullptr: none)
    virtual agl::TextureData* alloc_texture(const agl::DynamicTextureDesc& desc) = 0;
    virtual void free_texture(agl::TextureData* pData) = 0;
    /// A render target's view of the texture: its size and the id the sink knows it by
    virtual void texture_info(const agl::TextureData* pData, uint16_t& width, uint16_t& height, int32_t& id) = 0;
    virtual int32_t viewport_mode() = 0;
    virtual uint32_t graphics_barrier_flags() = 0;
    virtual void viewport(const agl::Viewport& viewport, const agl::RenderBuffer& renderBuffer) = 0;
    /// SetupRenderBuffer: the targets bound and cleared by the flags
    virtual void setup(const agl::RenderBuffer& renderBuffer, uint32_t clearFlags, const agl::RenderBufferClearValues& values) = 0;
    /// PushRenderBuffer, then RenderBuffer::Bind: the targets bound again (kept)
    virtual void push(const agl::RenderBuffer& renderBuffer, const char* pName) = 0;
    virtual void bind(const agl::RenderBuffer& renderBuffer) = 0;
    virtual void end(const agl::RenderBuffer& renderBuffer) = 0;
    virtual void state(const agl::DrawState& state) = 0;
    /// A vertex array's attribute / stream states and buffers bound (attributes, buffers: which parts)
    virtual void vertex_array(const agl::VertexArray& array, bool attributes, bool buffers) = 0;
    virtual void draw(const agl::IndexStream& stream, uint32_t firstInstance, uint32_t instanceCount) = 0;
    virtual void texture_sampler(int32_t slot, const agl::TextureData* pData) = 0;
    /// The depth pass's callback (the view set's queries)
    virtual void occlusion_callback(const agl::OcclusionDepthCallbackArg& arg) = 0;
    virtual const agl::PrimitiveShapeMeshes& primitive_meshes() = 0;
    virtual const agl::PrimitiveShapeVertexArrays& primitive_vertex_arrays() = 0;
};
inline thread_local DrawSink* g_draw_sink = nullptr;

}  // namespace hr
