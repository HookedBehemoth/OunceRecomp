#include "nn/vfx/vfx_Primitive.h"

#include "nn/gfx/gfx_Enum.h"

namespace nn::vfx {

void MeshPrimitive::BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index, PrimitiveDrawInfo& /*info*/) const {
    if (index < 0 || m_SubCount < 1 || index >= m_VertexBufferCount) return;

    const VertexBufferRecord& rec = m_pVertexBuffers[index];
    pCmd->SetVertexBuffer(index, rec.address, static_cast<usize>(rec.stride), static_cast<usize>(rec.size));
}

void MeshPrimitive::DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance,
                                  PrimitiveDrawInfo& /*info*/) const {
    if (m_SubCount < 1) return;

    pCmd->DrawIndexed(
        nn::gfx::PrimitiveTopology_TriangleList,
        nn::gfx::IndexFormat_Uint32,
        m_IndexBuffer,
        static_cast<s32>(m_IndexCount),
        instanceCount,
        0,
        baseInstance);
}

}  // namespace nn::vfx
