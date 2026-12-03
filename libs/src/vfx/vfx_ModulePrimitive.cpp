#include "nn/vfx/vfx_ModulePrimitive.h"

#include "nn/gfx/gfx_CommandBuffer.h"

namespace nn::vfx {

void ModulePrimitive::BindVertexBuffer(nn::gfx::CommandBuffer* pCmd, s32 index) const {
    if (!IsFilled() || index < 0 || index >= MaxBufferCount) return;
    pCmd->SetVertexBuffer(index, m_VertexBuffers[index], m_Stride, m_BufferSizes[index]);
}

void ModulePrimitive::DrawInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance) const {
    if (!IsFilled()) return;
    BindVertexBuffer(pCmd, 0);
    pCmd->DrawIndexed(nn::gfx::PrimitiveTopology_TriangleList, nn::gfx::IndexFormat_Uint32, m_IndexBuffer,
                      static_cast<s32>(m_IndexCount), instanceCount, 0, baseInstance);
}

}  // namespace nn::vfx
