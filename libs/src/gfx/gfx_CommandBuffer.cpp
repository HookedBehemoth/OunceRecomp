#include "nn/gfx/gfx_CommandBuffer.h"

namespace nn::gfx {

void CommandBuffer::SetBlendState(const BlendState* pBlendState) {
    if (!m_pBackend || !pBlendState) return;

    const auto targets = pBlendState->GetTargetStates();
    for (const BlendTargetState& target : targets) {
        m_pBackend->BindBlendState(m_pNativeCommandBuffer, &target);
    }
    m_pBackend->BindChannelMaskState(m_pNativeCommandBuffer, pBlendState->GetChannelMaskState());
    m_pBackend->BindColorState(m_pNativeCommandBuffer, pBlendState->GetColorState());
    m_pBackend->SetBlendColor(m_pNativeCommandBuffer, pBlendState->GetBlendConstant());
}

void CommandBuffer::SetDepthStencilState(const DepthStencilState* pDepthStencilState) {
    if (!m_pBackend || !pDepthStencilState) return;

    m_pBackend->BindDepthStencilState(m_pNativeCommandBuffer, pDepthStencilState->GetDepthStencilState());
    m_pBackend->SetStencilValueMask(m_pNativeCommandBuffer, 3u, pDepthStencilState->GetStencilValueMask());
    m_pBackend->SetStencilMask(m_pNativeCommandBuffer, 3u, pDepthStencilState->GetStencilMask());
    m_pBackend->SetStencilRef(m_pNativeCommandBuffer, 2u, pDepthStencilState->GetStencilRefBack());
    m_pBackend->SetStencilRef(m_pNativeCommandBuffer, 1u, pDepthStencilState->GetStencilRefFront());
    if (!pDepthStencilState->IsDepthBoundsTestEnabled()) {
        m_pBackend->SetDepthBounds(m_pNativeCommandBuffer, false, 0.0f, 1.0f);
    }
}

void CommandBuffer::SetRasterizerState(const RasterizerState* pRasterizerState) {
    if (!m_pBackend || !pRasterizerState) return;

    m_pBackend->BindPolygonState(m_pNativeCommandBuffer, pRasterizerState->GetPolygonState());
    m_pBackend->SetPolygonOffsetClamp(
        m_pNativeCommandBuffer,
        pRasterizerState->GetSlopeScaledDepthBias(),
        pRasterizerState->GetDepthBias(),
        pRasterizerState->GetDepthBiasClamp());
    m_pBackend->BindMultisampleState(m_pNativeCommandBuffer, pRasterizerState->GetMultisampleState());
    if (pRasterizerState->IsSampleMaskEnabled()) {
        m_pBackend->SetSampleMask(m_pNativeCommandBuffer, pRasterizerState->GetSampleMask());
    }
    m_pBackend->SetDepthClamp(m_pNativeCommandBuffer, !pRasterizerState->IsDepthClipEnabled());
    m_pBackend->SetRasterizerDiscard(m_pNativeCommandBuffer, !pRasterizerState->IsRasterEnabled());
    m_pBackend->SetConservativeRasterEnable(m_pNativeCommandBuffer, pRasterizerState->IsConservativeRasterEnabled());
}

void CommandBuffer::SetShader(const Shader* pShader, u32 stageBits) {
    if (!m_pBackend) return;

    const void* pProgram = nullptr;
    u32 nvnStageBits = 0;
    if (pShader) {
        pProgram = pShader->GetProgram();
        nvnStageBits = pShader->IsSeparationEnabled() ? ToNvnShaderStageBits(stageBits) : pShader->GetStageBits();
    } else {
        nvnStageBits = ToNvnShaderStageBits(stageBits);
    }
    m_pBackend->BindProgram(m_pNativeCommandBuffer, pProgram, nvnStageBits);
}

void CommandBuffer::SetVertexState(const VertexState* pVertexState) {
    if (!m_pBackend || !pVertexState) return;

    m_pBackend->BindVertexAttribState(m_pNativeCommandBuffer, pVertexState->GetAttribCount(), pVertexState->GetAttribs());
    m_pBackend->BindVertexStreamState(m_pNativeCommandBuffer, pVertexState->GetStreamCount(), pVertexState->GetStreams());
}

void CommandBuffer::SetVertexBuffer(s32 bufferIndex, const GpuAddress& gpuAddress, usize, usize size) {
    if (!m_pBackend) return;

    m_pBackend->BindVertexBuffer(m_pNativeCommandBuffer, bufferIndex, gpuAddress.GetValue(), size);
}

void CommandBuffer::SetConstantBuffer(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress, usize size) {
    if (!m_pBackend) return;

    m_pBackend->BindUniformBuffer(m_pNativeCommandBuffer, ToNvnShaderStage(stage), slot, gpuAddress.GetValue(), size);
}

void CommandBuffer::SetUnorderedAccessBuffer(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress, usize size) {
    if (!m_pBackend) return;

    m_pBackend->BindStorageBuffer(m_pNativeCommandBuffer, ToNvnShaderStage(stage), slot, gpuAddress.GetValue(), size);
}

void CommandBuffer::SetTextureAndSampler(s32 slot, ShaderStage stage, const DescriptorSlot& textureSlot,
                                         const DescriptorSlot& samplerSlot) {
    if (!m_pBackend) return;

    const u64 handle = m_pBackend->GetTextureHandle(m_pDevice, textureSlot.GetIndex(), samplerSlot.GetIndex());
    m_pBackend->BindTexture(m_pNativeCommandBuffer, ToNvnShaderStage(stage), slot, handle);
}

void CommandBuffer::Draw(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset, s32 instanceCount,
                         s32 baseInstance) {
    if (!m_pBackend) return;

    m_pBackend->DrawArraysInstanced(
        m_pNativeCommandBuffer,
        ToNvnPrimitive(topology),
        vertexOffset,
        vertexCount,
        instanceCount,
        baseInstance);
}

void CommandBuffer::DrawIndexed(PrimitiveTopology topology, IndexFormat indexFormat,
                                const GpuAddress& indexBufferAddress, s32 indexCount, s32 instanceCount,
                                s32 baseVertex, s32 baseInstance) {
    if (!m_pBackend) return;

    m_pBackend->DrawElementsInstanced(
        m_pNativeCommandBuffer,
        ToNvnPrimitive(topology),
        ToNvnIndexType(indexFormat),
        indexBufferAddress.GetValue(),
        indexCount,
        baseVertex,
        instanceCount,
        baseInstance);
}

void CommandBuffer::DrawElements(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, s32 indexCount,
                                 s32 instanceCount, s32 baseVertex, s32 baseInstance) {
    if (!m_pBackend) return;
    m_pBackend->DrawElementsInstanced(m_pNativeCommandBuffer, nvnPrimitive, nvnIndexType, indexAddress, indexCount,
                                      baseVertex, instanceCount, baseInstance);
}

void CommandBuffer::SetPrimitiveRestart(bool enable, u32 index) {
    if (!m_pBackend) return;
    m_pBackend->SetPrimitiveRestart(m_pNativeCommandBuffer, enable, index);
}

void CommandBuffer::CallCommands(const u64* pList) {
    if (!m_pBackend) return;
    m_pBackend->CallCommands(m_pNativeCommandBuffer, pList);
}

void CommandBuffer::CallCommands(s32 count, const u64* pHandles) {
    if (!m_pBackend) return;
    m_pBackend->CallCommandLists(m_pNativeCommandBuffer, count, pHandles);
}

void CommandBuffer::DrawMeshTasks(u32 first, u32 count) {
    if (!m_pBackend) return;
    m_pBackend->DrawMeshTasks(m_pNativeCommandBuffer, first, count);
}

void CommandBuffer::SetPointSize(f32 size) {
    if (!m_pBackend) return;
    m_pBackend->SetPointSize(m_pNativeCommandBuffer, size);
}

void CommandBuffer::SetLineWidth(f32 width) {
    if (!m_pBackend) return;
    m_pBackend->SetLineWidth(m_pNativeCommandBuffer, width);
}

void CommandBuffer::ResetCounter() {
    if (!m_pBackend) return;
    m_pBackend->ResetCounter(m_pNativeCommandBuffer);
}

void CommandBuffer::ReportCounter(u64 address) {
    if (!m_pBackend) return;
    m_pBackend->ReportCounter(m_pNativeCommandBuffer, address);
}

void CommandBuffer::SetRenderEnable(bool enable) {
    if (!m_pBackend) return;
    m_pBackend->SetRenderEnable(m_pNativeCommandBuffer, enable);
}

void CommandBuffer::SetRenderEnableConditional(u32 mode, u64 address) {
    if (!m_pBackend) return;
    m_pBackend->SetRenderEnableConditional(m_pNativeCommandBuffer, mode, address);
}

void CommandBuffer::SetGeometryMode(u8 mode) {
    if (!m_pBackend) return;
    m_pBackend->SetGeometryMode(m_pNativeCommandBuffer, mode);
}

void CommandBuffer::Dispatch(s32 groupCountX, s32 groupCountY, s32 groupCountZ) {
    if (!m_pBackend) return;
    m_pBackend->DispatchCompute(m_pNativeCommandBuffer, groupCountX, groupCountY, groupCountZ);
}

void CommandBuffer::Barrier(u32 bits) {
    if (!m_pBackend) return;
    m_pBackend->Barrier(m_pNativeCommandBuffer, bits);
}

void CommandBuffer::DispatchIndirect(u64 indirectAddress) {
    if (!m_pBackend) return;
    m_pBackend->DispatchComputeIndirect(m_pNativeCommandBuffer, indirectAddress);
}

void CommandBuffer::DrawMeshTasksIndirect(u64 indirectAddress) {
    if (!m_pBackend) return;
    m_pBackend->DrawMeshTasksIndirect(m_pNativeCommandBuffer, indirectAddress);
}

void CommandBuffer::SetTiledCacheAction(u32 action) {
    if (!m_pBackend) return;
    m_pBackend->SetTiledCacheAction(m_pNativeCommandBuffer, action);
}

void CommandBuffer::SetTiledCacheTileSize(u32 width, u32 height) {
    if (!m_pBackend) return;
    m_pBackend->SetTiledCacheTileSize(m_pNativeCommandBuffer, width, height);
}

}  // namespace nn::gfx
