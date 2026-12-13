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

    const NvnProgramObject* pProgram = nullptr;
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

void CommandBuffer::Draw(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset) {
    if (!m_pBackend) return;
    m_pBackend->DrawArrays(m_pNativeCommandBuffer, ToNvnPrimitive(topology), vertexOffset, vertexCount);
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

void CommandBuffer::DrawElements(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, s32 indexCount) {
    if (!m_pBackend) return;
    m_pBackend->DrawElements(m_pNativeCommandBuffer, nvnPrimitive, nvnIndexType, indexAddress, indexCount);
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

void CommandBuffer::BeginRendering(const RenderingInfo& info) {
    if (!m_pBackend) return;
    m_pBackend->BeginRendering(m_pNativeCommandBuffer, info);
}

void CommandBuffer::EndRendering() {
    if (!m_pBackend) return;
    m_pBackend->EndRendering(m_pNativeCommandBuffer);
}

void CommandBuffer::SetRenderTargets(s32 count, const NvnTextureObject* const* ppTextures, const NvnTextureViewObject* const* ppViews, const NvnTextureObject* pDepthTexture, const NvnTextureViewObject* pDepthView) {
    if (!m_pBackend) return;
    m_pBackend->SetRenderTargets(m_pNativeCommandBuffer, count, ppTextures, ppViews, pDepthTexture, pDepthView);
}

void CommandBuffer::BeginSecondary(const SecondaryInheritanceInfo& info) {
    if (!m_pBackend) return;
    m_pBackend->BeginSecondary(m_pNativeCommandBuffer, info);
}

void CommandBuffer::EndSecondary() {
    if (!m_pBackend) return;
    m_pBackend->EndSecondary(m_pNativeCommandBuffer);
}

void CommandBuffer::SetRecordingMode(u32 mode) {
    if (!m_pBackend) return;
    m_pBackend->SetRecordingMode(m_pNativeCommandBuffer, mode);
}

void CommandBuffer::SetComputeOverlapMode(u32 mode) {
    if (!m_pBackend) return;
    m_pBackend->SetComputeOverlapMode(m_pNativeCommandBuffer, mode);
}

void CommandBuffer::SetViewport(s32 x, s32 y, s32 width, s32 height) {
    if (!m_pBackend) return;
    m_pBackend->SetViewport(m_pNativeCommandBuffer, x, y, width, height);
}

void CommandBuffer::SetViewports(s32 first, s32 count, const f32* pRects) {
    if (!m_pBackend) return;
    m_pBackend->SetViewports(m_pNativeCommandBuffer, first, count, pRects);
}

void CommandBuffer::SetDepthRange(f32 nearValue, f32 farValue) {
    if (!m_pBackend) return;
    m_pBackend->SetDepthRange(m_pNativeCommandBuffer, nearValue, farValue);
}

void CommandBuffer::SetDepthRanges(s32 first, s32 count, const f32* pRanges) {
    if (!m_pBackend) return;
    m_pBackend->SetDepthRanges(m_pNativeCommandBuffer, first, count, pRanges);
}

void CommandBuffer::SetScissor(s32 x, s32 y, s32 width, s32 height) {
    if (!m_pBackend) return;
    m_pBackend->SetScissor(m_pNativeCommandBuffer, x, y, width, height);
}

void CommandBuffer::SetScissors(s32 first, s32 count, const s32* pRects) {
    if (!m_pBackend) return;
    m_pBackend->SetScissors(m_pNativeCommandBuffer, first, count, pRects);
}

void CommandBuffer::DrawArrays(u32 nvnPrimitive, s32 first, s32 count) {
    if (!m_pBackend) return;
    m_pBackend->DrawArrays(m_pNativeCommandBuffer, nvnPrimitive, first, count);
}

void CommandBuffer::DrawArraysInstanced(u32 nvnPrimitive, s32 first, s32 count, s32 instanceCount, s32 baseInstance) {
    if (!m_pBackend) return;
    m_pBackend->DrawArraysInstanced(m_pNativeCommandBuffer, nvnPrimitive, first, count, instanceCount, baseInstance);
}

void CommandBuffer::DrawElementsIndirect(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, u64 indirectAddress) {
    if (!m_pBackend) return;
    m_pBackend->DrawElementsIndirect(m_pNativeCommandBuffer, nvnPrimitive, nvnIndexType, indexAddress, indirectAddress);
}

void CommandBuffer::DrawElementsIndirect(PrimitiveTopology topology, IndexFormat indexFormat,
                                         const GpuAddress& indexAddress, const GpuAddress& indirectAddress) {
    if (!m_pBackend) return;
    m_pBackend->DrawElementsIndirect(m_pNativeCommandBuffer, ToNvnPrimitive(topology), ToNvnIndexType(indexFormat),
                                     indexAddress.GetValue(), indirectAddress.GetValue());
}

void CommandBuffer::CopyTextureToTexture(const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion, const NvnTextureObject* pTo, const NvnTextureViewObject* pToView, const CopyRegion* pToRegion, u32 flags) {
    if (!m_pBackend) return;
    m_pBackend->CopyTextureToTexture(m_pNativeCommandBuffer, pFrom, pFromView, pFromRegion, pTo, pToView, pToRegion,
                                     flags);
}

void CommandBuffer::CopyTextureToBuffer(const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion, u64 toAddress, u32 flags) {
    if (!m_pBackend) return;
    m_pBackend->CopyTextureToBuffer(m_pNativeCommandBuffer, pFrom, pFromView, pFromRegion, toAddress, flags);
}

void CommandBuffer::CopyBufferToTexture(u64 fromAddress, const NvnTextureObject* pTo, const NvnTextureViewObject* pToView, const CopyRegion* pToRegion, u32 flags) {
    if (!m_pBackend) return;
    m_pBackend->CopyBufferToTexture(m_pNativeCommandBuffer, fromAddress, pTo, pToView, pToRegion, flags);
}

void CommandBuffer::ClearColor(s32 index, const f32* pColor, u32 mask) {
    if (!m_pBackend) return;
    m_pBackend->ClearColor(m_pNativeCommandBuffer, index, pColor, mask);
}

void CommandBuffer::ClearDepthStencil(f32 depth, u32 depthMask, s32 stencil, u32 stencilMask) {
    if (!m_pBackend) return;
    m_pBackend->ClearDepthStencil(m_pNativeCommandBuffer, depth, depthMask, stencil, stencilMask);
}

void CommandBuffer::ClearTexture(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion, const f32* pColor, u32 mask) {
    if (!m_pBackend) return;
    m_pBackend->ClearTexture(m_pNativeCommandBuffer, pTexture, pView, pRegion, pColor, mask);
}

void CommandBuffer::ClearBuffer(u64 address, u64 size, u32 value) {
    if (!m_pBackend) return;
    m_pBackend->ClearBuffer(m_pNativeCommandBuffer, address, size, value);
}

void CommandBuffer::UpdateUniformBuffer(u64 address, u64 size, s64 offset, u64 dataSize, const void* pData) {
    if (!m_pBackend) return;
    m_pBackend->UpdateUniformBuffer(m_pNativeCommandBuffer, address, size, offset, dataSize, pData);
}

void CommandBuffer::PushComputeConstants(u32 unk, s32 offset, u32 size, const void* pData) {
    if (!m_pBackend) return;
    m_pBackend->PushComputeConstants(m_pNativeCommandBuffer, unk, offset, size, pData);
}

void CommandBuffer::BindTextures(u32 nvnStage, s32 first, s32 count, const u64* pHandles) {
    if (!m_pBackend) return;
    m_pBackend->BindTextures(m_pNativeCommandBuffer, nvnStage, first, count, pHandles);
}

void CommandBuffer::BindTexturesDeferred(u32 nvnStage, s32 first, s32 count, const u64* pHandles) {
    if (!m_pBackend) return;
    m_pBackend->BindTexturesDeferred(m_pNativeCommandBuffer, nvnStage, first, count, pHandles);
}

void CommandBuffer::BindStorageBuffers(u32 nvnStage, s32 first, s32 count, const BufferRange* pRanges) {
    if (!m_pBackend) return;
    m_pBackend->BindStorageBuffers(m_pNativeCommandBuffer, nvnStage, first, count, pRanges);
}

void CommandBuffer::BindImage(s32 slot, ShaderStage stage, const DescriptorSlot& imageSlot) {
    if (!m_pBackend) return;
    const u64 handle = m_pBackend->GetImageHandle(m_pDevice, static_cast<s32>(imageSlot.GetIndex()));
    m_pBackend->BindImage(m_pNativeCommandBuffer, ToNvnShaderStage(stage), slot, handle);
}

void CommandBuffer::BindImage(u32 nvnStage, s32 slot, u64 handle) {
    if (!m_pBackend) return;
    m_pBackend->BindImage(m_pNativeCommandBuffer, nvnStage, slot, handle);
}

void CommandBuffer::BindImages(u32 nvnStage, s32 first, s32 count, const u64* pHandles) {
    if (!m_pBackend) return;
    m_pBackend->BindImages(m_pNativeCommandBuffer, nvnStage, first, count, pHandles);
}

void CommandBuffer::BindShadingRateImage(const NvnTextureObject* pTexture, u32 level) {
    if (!m_pBackend) return;
    m_pBackend->BindShadingRateImage(m_pNativeCommandBuffer, pTexture, level);
}

void CommandBuffer::SetShadingRatePaletteMode(u32 mode) {
    if (!m_pBackend) return;
    m_pBackend->SetShadingRatePaletteMode(m_pNativeCommandBuffer, mode);
}

void CommandBuffer::ShadingRateImagePalette(u32 viewport, u32 count, const void* pRates) {
    if (!m_pBackend) return;
    m_pBackend->ShadingRateImagePalette(m_pNativeCommandBuffer, viewport, count, pRates);
}

void CommandBuffer::SetConservativeRasterMode(u32 mode, u32 bits) {
    if (!m_pBackend) return;
    m_pBackend->SetConservativeRasterMode(m_pNativeCommandBuffer, mode, bits);
}

void CommandBuffer::SetConservativeRasterEnable(bool enable) {
    if (!m_pBackend) return;
    m_pBackend->SetConservativeRasterEnable(m_pNativeCommandBuffer, enable);
}

void CommandBuffer::BindTexture(u32 nvnStage, s32 slot, u64 handle) {
    if (!m_pBackend) return;
    m_pBackend->BindTexture(m_pNativeCommandBuffer, nvnStage, slot, handle);
}

void CommandBuffer::SignalEvent(NvnEventObject* pEvent, u32 mode, u32 stages, u32 flags, u32 value) {
    if (!m_pBackend) return;
    m_pBackend->SignalEvent(m_pNativeCommandBuffer, pEvent, mode, stages, flags, value);
}

void CommandBuffer::WaitEvent(NvnEventObject* pEvent, u32 mode, u32 value) {
    if (!m_pBackend) return;
    m_pBackend->WaitEvent(m_pNativeCommandBuffer, pEvent, mode, value);
}

void CommandBuffer::ReportValue(u32 value, u64 address) {
    if (!m_pBackend) return;
    m_pBackend->ReportValue(m_pNativeCommandBuffer, value, address);
}

void CommandBuffer::ResetCounter(u32 type) {
    if (!m_pBackend) return;
    m_pBackend->ResetCounter(m_pNativeCommandBuffer, type);
}

void CommandBuffer::ReportCounter(u32 type, u64 address) {
    if (!m_pBackend) return;
    m_pBackend->ReportCounter(m_pNativeCommandBuffer, type, address);
}

bool CommandBuffer::InitializeNative(NvnDeviceObject* pNvnDevice) {
    if (!m_pBackend) return false;
    return m_pBackend->InitializeNative(m_pNativeCommandBuffer, pNvnDevice);
}

void CommandBuffer::FinalizeNative() {
    if (!m_pBackend) return;
    m_pBackend->FinalizeNative(m_pNativeCommandBuffer);
}

void CommandBuffer::AddControlMemory(void* pMemory, u64 size) {
    if (!m_pBackend) return;
    m_pBackend->AddControlMemory(m_pNativeCommandBuffer, pMemory, size);
}

void CommandBuffer::AddCommandMemory(NvnMemoryPoolObject* pPool, u64 offset, u64 size) {
    if (!m_pBackend) return;
    m_pBackend->AddCommandMemory(m_pNativeCommandBuffer, pPool, offset, size);
}

void CommandBuffer::BeginRecording() {
    if (!m_pBackend) return;
    m_pBackend->BeginRecording(m_pNativeCommandBuffer);
}

u64 CommandBuffer::EndRecording() {
    if (!m_pBackend) return 0;
    return m_pBackend->EndRecording(m_pNativeCommandBuffer);
}

u64 CommandBuffer::GetControlMemoryUsed() {
    if (!m_pBackend) return 0;
    return m_pBackend->GetControlMemoryUsed(m_pNativeCommandBuffer);
}

u64 CommandBuffer::GetCommandMemoryUsed() {
    if (!m_pBackend) return 0;
    return m_pBackend->GetCommandMemoryUsed(m_pNativeCommandBuffer);
}

void CommandBuffer::SetMemoryCallback(const void* pCallback) {
    if (!m_pBackend) return;
    m_pBackend->SetMemoryCallback(m_pNativeCommandBuffer, pCallback);
}

void CommandBuffer::SetMemoryCallbackData(void* pData) {
    if (!m_pBackend) return;
    m_pBackend->SetMemoryCallbackData(m_pNativeCommandBuffer, pData);
}

void CommandBuffer::SetCommandMemoryCallbackEnabled(bool enable) {
    if (!m_pBackend) return;
    m_pBackend->SetCommandMemoryCallbackEnabled(m_pNativeCommandBuffer, enable);
}

void CommandBuffer::SetTexturePool(const NvnTexturePoolObject* pPool) {
    if (!m_pBackend) return;
    m_pBackend->SetTexturePool(m_pNativeCommandBuffer, pPool);
}

void CommandBuffer::SetSamplerPool(const NvnSamplerPoolObject* pPool) {
    if (!m_pBackend) return;
    m_pBackend->SetSamplerPool(m_pNativeCommandBuffer, pPool);
}

void CommandBuffer::SetShaderScratchMemory(NvnMemoryPoolObject* pPool, s64 offset, u64 size) {
    if (!m_pBackend) return;
    m_pBackend->SetShaderScratchMemory(m_pNativeCommandBuffer, pPool, offset, size);
}

void CommandBuffer::SetComputeWorkloadPriority(u32 priority) {
    if (!m_pBackend) return;
    m_pBackend->SetComputeWorkloadPriority(m_pNativeCommandBuffer, priority);
}

void CommandBuffer::BindBlendDesc(const BlendDesc& desc) {
    if (!m_pBackend) return;
    m_pBackend->BindBlendDesc(m_pNativeCommandBuffer, desc);
}

void CommandBuffer::BindChannelMasks(u32 colorMask) {
    if (!m_pBackend) return;
    m_pBackend->BindChannelMasks(m_pNativeCommandBuffer, colorMask);
}

void CommandBuffer::BindDepthStencilDesc(const DepthStencilDesc& desc) {
    if (!m_pBackend) return;
    m_pBackend->BindDepthStencilDesc(m_pNativeCommandBuffer, desc);
}

void CommandBuffer::BindPolygonDesc(const PolygonDesc& desc) {
    if (!m_pBackend) return;
    m_pBackend->BindPolygonDesc(m_pNativeCommandBuffer, desc);
}

void CommandBuffer::SetRasterizerStateOfGame(const RasterizerState* pRasterizerState) const {
    Wrap(*this).SetRasterizerState(pRasterizerState);
}

void CommandBuffer::SetShaderOfGame(const Shader* pShader, u32 stageBits) const {
    Wrap(*this).SetShader(pShader, stageBits);
}

void CommandBuffer::BeginQuery(QueryTarget target) const {
    CounterType type;
    if (!ToNvnCounterType(target, &type)) return;
    Wrap(*this).ResetCounter(static_cast<u32>(type));
}

void CommandBuffer::EndQuery(const GpuAddress& address, QueryTarget target) const {
    CounterType type;
    if (!ToNvnCounterType(target, &type)) return;
    Wrap(*this).ReportCounter(static_cast<u32>(type), address.GetValue());
}

void CommandBuffer::WriteTimestamp(const GpuAddress& address) const {
    Wrap(*this).ReportCounter(static_cast<u32>(CounterType::Timestamp), address.GetValue());
}

void CommandBuffer::SetBlendStateOfGame(const BlendState* pBlendState) const {
    Wrap(*this).SetBlendState(pBlendState);
}

void CommandBuffer::SetDepthStencilStateOfGame(const DepthStencilState* pDepthStencilState) const {
    Wrap(*this).SetDepthStencilState(pDepthStencilState);
}

void CommandBuffer::SetConstantBufferOfGame(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress, usize size) const {
    Wrap(*this).SetConstantBuffer(slot, stage, gpuAddress, size);
}

void CommandBuffer::SetUnorderedAccessBufferOfGame(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress,
                                                   usize size) const {
    Wrap(*this).SetUnorderedAccessBuffer(slot, stage, gpuAddress, size);
}

void CommandBuffer::SetTextureAndSamplerOfGame(s32 slot, ShaderStage stage, const DescriptorSlot& textureSlot,
                                               const DescriptorSlot& samplerSlot) const {
    Wrap(*this).SetTextureAndSampler(slot, stage, textureSlot, samplerSlot);
}

void CommandBuffer::DrawOfGame(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset) const {
    Wrap(*this).Draw(topology, vertexCount, vertexOffset);
}

void CommandBuffer::DrawOfGame(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset, s32 instanceCount,
                               s32 baseInstance) const {
    Wrap(*this).Draw(topology, vertexCount, vertexOffset, instanceCount, baseInstance);
}

void CommandBuffer::BindChannelMasksOfGame(u32 colorMask) const {
    Wrap(*this).BindChannelMasks(colorMask);
}

void CommandBuffer::SetVertexStateOfGame(const VertexState* pVertexState) const {
    Wrap(*this).SetVertexState(pVertexState);
}

void CommandBuffer::SetVertexBufferOfGame(s32 bufferIndex, const GpuAddress& gpuAddress, usize stride,
                                          usize size) const {
    Wrap(*this).SetVertexBuffer(bufferIndex, gpuAddress, stride, size);
}

void CommandBuffer::DrawIndexedOfGame(PrimitiveTopology topology, IndexFormat indexFormat,
                                      const GpuAddress& indexBufferAddress, s32 indexCount, s32 baseVertex,
                                      s32 instanceCount, s32 baseInstance) const {
    Wrap(*this).DrawIndexed(topology, indexFormat, indexBufferAddress, indexCount, instanceCount, baseVertex,
                            baseInstance);
}

}  // namespace nn::gfx
