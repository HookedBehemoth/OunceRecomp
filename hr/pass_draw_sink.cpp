// The engine functions libs declares for the small graphics passes, defined for hr (hr/pass_draw_sink.h): each goes to
// the thread's g_draw_sink; outside a pass they do nothing (the env cube bake's DrawState::Apply / VertexArray::Bind and
// the foliage gather's BindTextureSampler are defined with theirs and look at g_draw_sink first)
#include <cstring>

#include "agl/agl_OcclusionQuery.h"
#include "stand_in.h"
#include "gsys/gsys_CameraAlpha.h"
#include "nvn/nvn_Buffer.h"
#include "pass_draw_sink.h"

using hr::g_draw_sink;

// The engine's DrawState constructor f_802a2bf0: depth test and write on, LEQUAL (+0x64 = 4), back faces culled (+0x65 =
// 2), every channel written, the blend words as it sets them
agl::DrawState::DrawState() {
    depthTest = 1;
    depthWrite = 1;
    unk02 = 0;
    flags = 0xff;
    colorMask = 0xffffffffu;
    blend[0].srcColor = blend[0].srcAlpha = 5;
    blend[0].dstColor = blend[0].dstAlpha = 6;
    depthFunc = 4;
    cullMode = 2;
    depthClamp = 0;
}

agl::DynamicTextureAllocator* agl::GetDynamicTextureAllocator() { HR_STAND_IN();
    return nullptr;
}
agl::TextureData* agl::AllocDynamicTexture(DynamicTextureAllocator*, JobHolder&, const DynamicTextureDesc& desc, u32) { HR_STAND_IN();
    return g_draw_sink ? g_draw_sink->alloc_texture(desc) : nullptr;
}
void agl::FreeDynamicTexture(DynamicTextureAllocator*, TextureData* pData) { HR_STAND_IN();
    if (g_draw_sink) g_draw_sink->free_texture(pData);
}
void agl::RenderTargetColor::ApplyTextureData(const TextureData* pData, u32 mipLevel, u32 layer) { HR_STAND_IN();
    m_TextureId = -1;
    m_MipLevel = static_cast<u8>(mipLevel);
    m_Layer = static_cast<u16>(layer);
    if (g_draw_sink && pData) g_draw_sink->texture_info(pData, m_Width, m_Height, m_TextureId);
}
void agl::RenderTargetDepth::ApplyTextureData(const TextureData* pData, u32 mipLevel, u32 layer) { HR_STAND_IN();
    m_TextureId = -1;
    m_MipLevel = static_cast<u8>(mipLevel);
    m_Layer = static_cast<u16>(layer);
    if (g_draw_sink && pData) g_draw_sink->texture_info(pData, m_Width, m_Height, m_TextureId);
}
// (the sampler keeps the texture data's address in its first word)
void agl::TextureSampler::ApplyTextureData(const TextureData& data) { HR_STAND_IN();
    const TextureData* pData = &data;
    std::memcpy(m_Reserved00, &pData, sizeof pData);
}
s32 agl::GetViewportMode() { HR_STAND_IN();
    return g_draw_sink ? g_draw_sink->viewport_mode() : 0;
}
u32 gsys::GetGraphicsBarrierFlags() { HR_STAND_IN();
    return g_draw_sink ? g_draw_sink->graphics_barrier_flags() : 0u;
}
void agl::ApplyViewportScissor(const Viewport& viewport, JobHolder&, const RenderBuffer& renderBuffer) { HR_STAND_IN();
    if (g_draw_sink) g_draw_sink->viewport(viewport, renderBuffer);
}
void agl::SetupRenderBuffer(const RenderBuffer& renderBuffer, JobHolder&, const Viewport&, u32, u32 clearFlags,
                            const RenderBufferClearValues& clearValues) {
    if (g_draw_sink) g_draw_sink->setup(renderBuffer, clearFlags, clearValues);
}
void agl::PushRenderBuffer(JobHolder&, const RenderBuffer& renderBuffer, const char* pName) { HR_STAND_IN();
    if (g_draw_sink) g_draw_sink->push(renderBuffer, pName);
}
void agl::RenderBuffer::Bind(JobHolder&, u32, u32) const { HR_STAND_IN();
    if (g_draw_sink) g_draw_sink->bind(*this);
}
void agl::RenderBuffer::End(JobHolder&) const { HR_STAND_IN();
    if (g_draw_sink) g_draw_sink->end(*this);
}
void agl::OcclusionDepthCallback::Invoke(const OcclusionDepthCallbackArg& arg) { HR_STAND_IN();
    if (g_draw_sink) g_draw_sink->occlusion_callback(arg);
}
const agl::PrimitiveShapeMeshes& agl::GetPrimitiveShapeMeshes() { HR_STAND_IN();
    static const PrimitiveShapeMeshes none{};
    return g_draw_sink ? g_draw_sink->primitive_meshes() : none;
}
const agl::PrimitiveShapeVertexArrays& agl::GetPrimitiveShapeVertexArrays() { HR_STAND_IN();
    static const PrimitiveShapeVertexArrays none{};
    return g_draw_sink ? g_draw_sink->primitive_vertex_arrays() : none;
}
void agl::VertexArray::BindAttributes(JobHolder&) const { HR_STAND_IN();
    if (g_draw_sink) g_draw_sink->vertex_array(*this, true, false);
}
void agl::VertexArray::BindBuffers(JobHolder&) const { HR_STAND_IN();
    if (g_draw_sink) g_draw_sink->vertex_array(*this, false, true);
}
void agl::IndexStream::Draw(JobHolder&) const { HR_STAND_IN();
    if (g_draw_sink) g_draw_sink->draw(*this, 0, 1);
}
void agl::IndexStream::DrawInstanced(JobHolder&, s32, s32 baseInstance, u32 instanceCount) const { HR_STAND_IN();
    if (g_draw_sink) g_draw_sink->draw(*this, static_cast<uint32_t>(baseInstance), instanceCount);
}
void agl::IndexStream::DrawInstances(JobHolder&, u32 firstInstance, u32 instanceCount) const { HR_STAND_IN();
    if (g_draw_sink) g_draw_sink->draw(*this, firstInstance, instanceCount);
}
// (hr keeps a buffer's GPU address in its first word)
u64 nvn::Buffer::GetAddress() const {
    u64 address = 0;
    std::memcpy(&address, storage, sizeof address);
    return address;
}
