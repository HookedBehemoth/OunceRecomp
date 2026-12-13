#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_State.h"
#include "nn/types.h"

namespace nn::gfx {

class CommandBufferBackend {
public:
    virtual void BindBlendState(NvnCommandBufferObject* pCmd, const BlendTargetState* pState) = 0;
    virtual void BindChannelMaskState(NvnCommandBufferObject* pCmd, const NvnChannelMaskStateObject* pState) = 0;
    virtual void BindColorState(NvnCommandBufferObject* pCmd, const NvnColorStateObject* pState) = 0;
    virtual void SetBlendColor(NvnCommandBufferObject* pCmd, const f32 rgba[4]) = 0;

    virtual void BindDepthStencilState(NvnCommandBufferObject* pCmd, const NvnDepthStencilStateObject* pState) = 0;
    virtual void SetStencilValueMask(NvnCommandBufferObject* pCmd, u32 faces, u32 mask) = 0;
    virtual void SetStencilMask(NvnCommandBufferObject* pCmd, u32 faces, u32 mask) = 0;
    virtual void SetStencilRef(NvnCommandBufferObject* pCmd, u32 faces, u32 ref) = 0;
    virtual void SetDepthBounds(NvnCommandBufferObject* pCmd, bool enable, f32 nearVal, f32 farVal) = 0;

    virtual void BindPolygonState(NvnCommandBufferObject* pCmd, const NvnPolygonStateObject* pState) = 0;
    virtual void SetPolygonOffsetClamp(NvnCommandBufferObject* pCmd, f32 factor, f32 units, f32 clamp) = 0;
    virtual void BindMultisampleState(NvnCommandBufferObject* pCmd, const NvnMultisampleStateObject* pState) = 0;
    virtual void SetSampleMask(NvnCommandBufferObject* pCmd, u32 mask) = 0;
    virtual void SetDepthClamp(NvnCommandBufferObject* pCmd, bool enable) = 0;
    virtual void SetRasterizerDiscard(NvnCommandBufferObject* pCmd, bool enable) = 0;
    virtual void SetConservativeRasterEnable(NvnCommandBufferObject* pCmd, bool enable) = 0;

    virtual void BindProgram(NvnCommandBufferObject* pCmd, const NvnProgramObject* pProgram, u32 nvnStageBits) = 0;
    virtual void BindVertexAttribState(NvnCommandBufferObject* pCmd, s32 count, const NvnVertexAttribStateObject* pAttribs) = 0;
    virtual void BindVertexStreamState(NvnCommandBufferObject* pCmd, s32 count, const NvnVertexStreamStateObject* pStreams) = 0;
    virtual void BindVertexBuffer(NvnCommandBufferObject* pCmd, s32 index, u64 address, usize size) = 0;
    virtual void BindUniformBuffer(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 slot, u64 address, usize size) = 0;
    virtual void BindStorageBuffer(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 slot, u64 address, usize size) = 0;

    virtual u64 GetTextureHandle(const Device* pDevice, u32 textureId, u32 samplerId) = 0;
    virtual void BindTexture(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 slot, u64 handle) = 0;

    virtual void DrawArraysInstanced(NvnCommandBufferObject* pCmd, u32 nvnPrimitive, s32 firstVertex, s32 vertexCount,
                                     s32 instanceCount, s32 baseInstance) {}
    virtual void DrawElementsInstanced(NvnCommandBufferObject* pCmd, u32 nvnPrimitive, u32 nvnIndexType, u64 indexBufferAddress,
                                       s32 indexCount, s32 baseVertex, s32 instanceCount, s32 baseInstance) = 0;
    /// One instance, as NVN's plain call (the same as the instanced one with one)
    virtual void DrawElements(NvnCommandBufferObject* pCmd, u32 nvnPrimitive, u32 nvnIndexType, u64 indexBufferAddress, s32 indexCount) {
        DrawElementsInstanced(pCmd, nvnPrimitive, nvnIndexType, indexBufferAddress, indexCount, 0, 1, 0);
    }

    virtual void CallCommands(NvnCommandBufferObject* pCmd, const u64* pList) {}
    virtual void DrawMeshTasks(NvnCommandBufferObject* pCmd, u32 first, u32 count) {}
    virtual void ResetCounter(NvnCommandBufferObject* pCmd) {}
    virtual void SetPointSize(NvnCommandBufferObject* pCmd, f32 size) {}
    virtual void SetLineWidth(NvnCommandBufferObject* pCmd, f32 width) {}
    virtual void ReportCounter(NvnCommandBufferObject* pCmd, u64 address) {}
    virtual void SetRenderEnable(NvnCommandBufferObject* pCmd, bool enable) {}
    virtual void SetRenderEnableConditional(NvnCommandBufferObject* pCmd, u32 mode, u64 address) {}
    virtual void SetGeometryMode(NvnCommandBufferObject* pCmd, u8 mode) {}
    virtual void DispatchCompute(NvnCommandBufferObject* pCmd, s32 groupCountX, s32 groupCountY, s32 groupCountZ) {}
    virtual void CallCommandLists(NvnCommandBufferObject* pCmd, s32 count, const u64* pHandles) {}
    virtual void Barrier(NvnCommandBufferObject* pCmd, u32 bits) {}
    virtual void DispatchComputeIndirect(NvnCommandBufferObject* pCmd, u64 indirectAddress) {}
    virtual void DrawMeshTasksIndirect(NvnCommandBufferObject* pCmd, u64 indirectAddress) {}
    virtual void SetTiledCacheAction(NvnCommandBufferObject* pCmd, u32 action) {}
    virtual void SetPrimitiveRestart(NvnCommandBufferObject* pCmd, bool enable, u32 index) {}
    virtual void SetTiledCacheTileSize(NvnCommandBufferObject* pCmd, u32 width, u32 height) {}

    // Pass & target scoping
    virtual void BeginRendering(NvnCommandBufferObject* pCmd, const RenderingInfo& info) {}
    virtual void EndRendering(NvnCommandBufferObject* pCmd) {}
    virtual void SetRenderTargets(NvnCommandBufferObject* pCmd, s32 count, const NvnTextureObject* const* ppTextures, const NvnTextureViewObject* const* ppViews,
                                  const NvnTextureObject* pDepthTexture, const NvnTextureViewObject* pDepthView) {}
    virtual void BeginSecondary(NvnCommandBufferObject* pCmd, const SecondaryInheritanceInfo& info) {}
    virtual void EndSecondary(NvnCommandBufferObject* pCmd) {}
    virtual void SetRecordingMode(NvnCommandBufferObject* pCmd, u32 mode) {}
    virtual void SetComputeOverlapMode(NvnCommandBufferObject* pCmd, u32 mode) {}
    virtual void SetTexturePool(NvnCommandBufferObject* pCmd, const NvnTexturePoolObject* pPool) {}
    virtual void SetSamplerPool(NvnCommandBufferObject* pCmd, const NvnSamplerPoolObject* pPool) {}
    virtual void SetShaderScratchMemory(NvnCommandBufferObject* pCmd, NvnMemoryPoolObject* pPool, s64 offset, u64 size) {}
    virtual void SetComputeWorkloadPriority(NvnCommandBufferObject* pCmd, u32 priority) {}

    // Viewports, scissors, depth range
    virtual void SetViewport(NvnCommandBufferObject* pCmd, s32 x, s32 y, s32 width, s32 height) {}
    virtual void SetViewports(NvnCommandBufferObject* pCmd, s32 first, s32 count, const f32* pRects) {}
    virtual void SetDepthRange(NvnCommandBufferObject* pCmd, f32 nearValue, f32 farValue) {}
    virtual void SetDepthRanges(NvnCommandBufferObject* pCmd, s32 first, s32 count, const f32* pRanges) {}
    virtual void SetScissor(NvnCommandBufferObject* pCmd, s32 x, s32 y, s32 width, s32 height) {}
    virtual void SetScissors(NvnCommandBufferObject* pCmd, s32 first, s32 count, const s32* pRects) {}

    // Additional draws
    virtual void DrawArrays(NvnCommandBufferObject* pCmd, u32 nvnPrimitive, s32 first, s32 count) {}
    virtual void DrawElementsIndirect(NvnCommandBufferObject* pCmd, u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress,
                                      u64 indirectAddress) {}

    // Copies and clears
    virtual void CopyTextureToTexture(NvnCommandBufferObject* pCmd, const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion,
                                      const NvnTextureObject* pTo, const NvnTextureViewObject* pToView, const CopyRegion* pToRegion, u32 flags) {}
    virtual void CopyTextureToBuffer(NvnCommandBufferObject* pCmd, const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion,
                                     u64 toAddress, u32 flags) = 0;
    virtual void CopyBufferToTexture(NvnCommandBufferObject* pCmd, u64 fromAddress, const NvnTextureObject* pTo, const NvnTextureViewObject* pToView,
                                     const CopyRegion* pToRegion, u32 flags) = 0;
    virtual void ClearColor(NvnCommandBufferObject* pCmd, s32 index, const f32* pColor, u32 mask) {}
    virtual void ClearDepthStencil(NvnCommandBufferObject* pCmd, f32 depth, u32 depthMask, s32 stencil, u32 stencilMask) {}
    virtual void ClearTexture(NvnCommandBufferObject* pCmd, const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion,
                              const f32* pColor, u32 mask) {}
    virtual void ClearBuffer(NvnCommandBufferObject* pCmd, u64 address, u64 size, u32 value) {}
    virtual void UpdateUniformBuffer(NvnCommandBufferObject* pCmd, u64 address, u64 size, s64 offset, u64 dataSize, const void* pData) {}

    // Push constants, deferred/batch/image binds, shading rate
    virtual void PushComputeConstants(NvnCommandBufferObject* pCmd, u32 unk, s32 offset, u32 size, const void* pData) {}
    virtual void BindTextures(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) {}
    virtual void BindTexturesDeferred(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) {}
    virtual void BindStorageBuffers(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 first, s32 count, const BufferRange* pRanges) {}
    virtual u64 GetImageHandle(const Device* pDevice, s32 textureId) { return 0; }
    virtual void BindImage(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 slot, u64 handle) {}
    virtual void BindImages(NvnCommandBufferObject* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) {}
    virtual void BindShadingRateImage(NvnCommandBufferObject* pCmd, const NvnTextureObject* pTexture, u32 level) {}
    virtual void SetShadingRatePaletteMode(NvnCommandBufferObject* pCmd, u32 mode) {}
    virtual void ShadingRateImagePalette(NvnCommandBufferObject* pCmd, u32 viewport, u32 count, const void* pRates) {}
    virtual void SetConservativeRasterMode(NvnCommandBufferObject* pCmd, u32 mode, u32 bits) {}

    // Events & counters
    virtual void SignalEvent(NvnCommandBufferObject* pCmd, NvnEventObject* pEvent, u32 mode, u32 stages, u32 flags, u32 value) {}
    virtual void WaitEvent(NvnCommandBufferObject* pCmd, NvnEventObject* pEvent, u32 mode, u32 value) {}
    virtual void ReportValue(NvnCommandBufferObject* pCmd, u32 value, u64 address) {}
    virtual void ResetCounter(NvnCommandBufferObject* pCmd, u32 type) {
        (void)type;
        ResetCounter(pCmd);
    }
    virtual void ReportCounter(NvnCommandBufferObject* pCmd, u32 type, u64 address) {
        (void)type;
        ReportCounter(pCmd, address);
    }

    // CommandBuffer lifecycle & memory
    virtual bool InitializeNative(NvnCommandBufferObject* pCmd, NvnDeviceObject* pNvnDevice) { return false; }
    virtual void FinalizeNative(NvnCommandBufferObject* pCmd) {}
    virtual void AddControlMemory(NvnCommandBufferObject* pCmd, void* pMemory, u64 size) {}
    virtual void AddCommandMemory(NvnCommandBufferObject* pCmd, NvnMemoryPoolObject* pPool, u64 offset, u64 size) {}
    virtual void BeginRecording(NvnCommandBufferObject* pCmd) {}
    virtual u64 EndRecording(NvnCommandBufferObject* pCmd) { return 0; }
    virtual u64 GetControlMemoryUsed(NvnCommandBufferObject* pCmd) { return 0; }
    virtual u64 GetCommandMemoryUsed(NvnCommandBufferObject* pCmd) { return 0; }
    virtual void SetMemoryCallback(NvnCommandBufferObject* pCmd, const void* pCallback) {}
    virtual void SetMemoryCallbackData(NvnCommandBufferObject* pCmd, void* pData) {}
    virtual void SetCommandMemoryCallbackEnabled(NvnCommandBufferObject* pCmd, bool enable) {}

    // Dynamic state construction + binding
    virtual void BindBlendDesc(NvnCommandBufferObject* pCmd, const BlendDesc& desc) {}
    virtual void BindChannelMasks(NvnCommandBufferObject* pCmd, u32 colorMask) {}
    virtual void BindDepthStencilDesc(NvnCommandBufferObject* pCmd, const DepthStencilDesc& desc) {}
    virtual void BindPolygonDesc(NvnCommandBufferObject* pCmd, const PolygonDesc& desc) {}
};

class CommandBufferBackend;

CommandBufferBackend& GetDefaultCommandBackend();
void SetDefaultCommandBackend(CommandBufferBackend* pBackend);

class CommandBuffer {
public:
    CommandBuffer() = default;
    explicit CommandBuffer(NvnCommandBufferObject* pNativeCommandBuffer, Device* pDevice = nullptr)
        : m_pDevice(pDevice), m_pBackend(&GetDefaultCommandBackend()), m_pNativeCommandBuffer(pNativeCommandBuffer) {}

    static CommandBuffer Wrap(const CommandBuffer& engine) {
        CommandBuffer out;
        out.SetDevice(engine.GetDevice());
        out.SetNativeCommandBuffer(engine.GetNativeCommandBuffer());
        out.SetBackend(&GetDefaultCommandBackend());
        return out;
    }
    void SetBlendState(const BlendState* pBlendState);
    void SetDepthStencilState(const DepthStencilState* pDepthStencilState);
    void SetRasterizerState(const RasterizerState* pRasterizerState);
    void SetShader(const Shader* pShader, u32 stageBits);
    void SetVertexState(const VertexState* pVertexState);
    void SetVertexBuffer(s32 bufferIndex, const GpuAddress& gpuAddress, usize stride, usize size);
    void SetConstantBuffer(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress, usize size);
    void SetUnorderedAccessBuffer(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress, usize size);
    void SetTextureAndSampler(s32 slot, ShaderStage stage, const DescriptorSlot& textureSlot,
                              const DescriptorSlot& samplerSlot);
    void Draw(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset, s32 instanceCount, s32 baseInstance);
    /// Without instances: NVN's plain call
    void Draw(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset);
    void DrawIndexed(PrimitiveTopology topology, IndexFormat indexFormat, const GpuAddress& indexBufferAddress,
                     s32 indexCount, s32 instanceCount, s32 baseVertex, s32 baseInstance);
    void CallCommands(const u64* pList);
    void CallCommands(s32 count, const u64* pHandles);
    void DrawMeshTasks(u32 first, u32 count);
    void ResetCounter();
    void SetPointSize(f32 size);
    void SetLineWidth(f32 width);
    void ReportCounter(u64 address);
    void SetRenderEnable(bool enable);
    void SetRenderEnableConditional(u32 mode, u64 address);
    void SetGeometryMode(u8 mode);
    void Dispatch(s32 groupCountX, s32 groupCountY, s32 groupCountZ);
    void Barrier(u32 bits);
    void DispatchIndirect(u64 indirectAddress);
    void DrawMeshTasksIndirect(u64 indirectAddress);
    void SetTiledCacheAction(u32 action);
    void SetPrimitiveRestart(bool enable, u32 index);
    void DrawElements(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, s32 indexCount, s32 instanceCount,
                      s32 baseVertex, s32 baseInstance);
    /// One instance, through NVN's plain call
    void DrawElements(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, s32 indexCount);
    void SetTiledCacheTileSize(u32 width, u32 height);

    void BeginRendering(const RenderingInfo& info);
    void EndRendering();
    void SetRenderTargets(s32 count, const NvnTextureObject* const* ppTextures, const NvnTextureViewObject* const* ppViews, const NvnTextureObject* pDepthTexture, const NvnTextureViewObject* pDepthView);
    void BeginSecondary(const SecondaryInheritanceInfo& info);
    void EndSecondary();
    void SetRecordingMode(u32 mode);
    void SetComputeOverlapMode(u32 mode);

    void SetViewport(s32 x, s32 y, s32 width, s32 height);
    void SetViewports(s32 first, s32 count, const f32* pRects);
    void SetDepthRange(f32 nearValue, f32 farValue);
    void SetDepthRanges(s32 first, s32 count, const f32* pRanges);
    void SetScissor(s32 x, s32 y, s32 width, s32 height);
    void SetScissors(s32 first, s32 count, const s32* pRects);

    void DrawArrays(u32 nvnPrimitive, s32 first, s32 count);
    void DrawArrays(DrawPrimitive primitive, s32 first, s32 count) {
        DrawArrays(static_cast<u32>(primitive), first, count);
    }
    void DrawArraysInstanced(u32 nvnPrimitive, s32 first, s32 count, s32 instanceCount, s32 baseInstance);
    void DrawElementsIndirect(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, u64 indirectAddress);
    void DrawElementsIndirect(PrimitiveTopology topology, IndexFormat indexFormat, const GpuAddress& indexAddress,
                              const GpuAddress& indirectAddress);

    void CopyTextureToTexture(const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion, const NvnTextureObject* pTo, const NvnTextureViewObject* pToView, const CopyRegion* pToRegion, u32 flags);
    void CopyTextureToBuffer(const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion, u64 toAddress, u32 flags);
    void CopyBufferToTexture(u64 fromAddress, const NvnTextureObject* pTo, const NvnTextureViewObject* pToView, const CopyRegion* pToRegion, u32 flags);
    void ClearColor(s32 index, const f32* pColor, u32 mask);
    void ClearDepthStencil(f32 depth, u32 depthMask, s32 stencil, u32 stencilMask);
    void ClearTexture(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion, const f32* pColor, u32 mask);
    void ClearBuffer(u64 address, u64 size, u32 value);
    void UpdateUniformBuffer(u64 address, u64 size, s64 offset, u64 dataSize, const void* pData);

    void PushComputeConstants(u32 unk, s32 offset, u32 size, const void* pData);
    void BindTextures(u32 nvnStage, s32 first, s32 count, const u64* pHandles);
    void BindTexturesDeferred(u32 nvnStage, s32 first, s32 count, const u64* pHandles);
    void BindStorageBuffers(u32 nvnStage, s32 first, s32 count, const BufferRange* pRanges);
    void BindImage(s32 slot, ShaderStage stage, const DescriptorSlot& imageSlot);
    void BindImage(u32 nvnStage, s32 slot, u64 handle);
    void BindImages(u32 nvnStage, s32 first, s32 count, const u64* pHandles);
    void BindShadingRateImage(const NvnTextureObject* pTexture, u32 level);
    void SetShadingRatePaletteMode(u32 mode);
    void ShadingRateImagePalette(u32 viewport, u32 count, const void* pRates);
    void SetConservativeRasterEnable(bool enable);
    void SetConservativeRasterMode(u32 mode, u32 bits);
    void BindTexture(u32 nvnStage, s32 slot, u64 handle);

    void SignalEvent(NvnEventObject* pEvent, u32 mode, u32 stages, u32 flags, u32 value);
    void WaitEvent(NvnEventObject* pEvent, u32 mode, u32 value);
    void ReportValue(u32 value, u64 address);
    void ResetCounter(u32 type);
    void ReportCounter(u32 type, u64 address);
    void ReportCounter(CounterType type, u64 address) { ReportCounter(static_cast<u32>(type), address); }

    bool InitializeNative(NvnDeviceObject* pNvnDevice);
    void FinalizeNative();
    void AddControlMemory(void* pMemory, u64 size);
    void AddCommandMemory(NvnMemoryPoolObject* pPool, u64 offset, u64 size);
    void BeginRecording();
    u64 EndRecording();
    u64 GetControlMemoryUsed();
    u64 GetCommandMemoryUsed();
    void SetMemoryCallback(const void* pCallback);
    void SetMemoryCallbackData(void* pData);
    void SetCommandMemoryCallbackEnabled(bool enable);
    void SetTexturePool(const NvnTexturePoolObject* pPool);
    void SetSamplerPool(const NvnSamplerPoolObject* pPool);
    void SetShaderScratchMemory(NvnMemoryPoolObject* pPool, s64 offset, u64 size);
    void SetComputeWorkloadPriority(u32 priority);

    void BindBlendDesc(const BlendDesc& desc);
    void BindChannelMasks(u32 colorMask);
    void BindDepthStencilDesc(const DepthStencilDesc& desc);
    void BindPolygonDesc(const PolygonDesc& desc);

    // The game's nn::gfx on a command buffer of its own, which holds no backend of libs' (+0x10): each call goes
    // through the default backend to the NVN command buffer at +0xd0, as Wrap does
    /// The rasterizer state: polygon, offset clamp, multisample, the sample mask when enabled, depth clamp, rasterizer
    /// discard and conservative raster (gfx_bind_polygon_state)
    GUEST_REPLACE(gfx_bind_polygon_state) void SetRasterizerStateOfGame(const RasterizerState* pRasterizerState) const;
    /// The shader's program for the stages (gfx_bind_program)
    GUEST_REPLACE(gfx_bind_program) void SetShaderOfGame(const Shader* pShader, u32 stageBits) const;
    /// Resets the target's counter; none for compute invocations, which NVN does not count (gfx_query_begin)
    GUEST_REPLACE(gfx_query_begin) void BeginQuery(QueryTarget target) const;
    /// Reports the target's counter to the address; none for compute invocations (gfx_query_end)
    GUEST_REPLACE(gfx_query_end) void EndQuery(const GpuAddress& address, QueryTarget target) const;
    /// Reports the time stamp counter to the address (gfx_write_timestamp)
    GUEST_REPLACE(gfx_write_timestamp) void WriteTimestamp(const GpuAddress& address) const;
    /// The blend targets, channel masks, colour state and blend colour (gfx_bind_blend_state)
    GUEST_REPLACE(gfx_bind_blend_state) void SetBlendStateOfGame(const BlendState* pBlendState) const;
    /// The depth and stencil state, masks and references; depth bounds off unless the state keeps them
    /// (gfx_bind_depth_state)
    GUEST_REPLACE(gfx_bind_depth_state) void SetDepthStencilStateOfGame(const DepthStencilState* pDepthStencilState) const;
    /// A uniform block of the stage (vfx_emitter_ubo_write)
    GUEST_REPLACE(vfx_emitter_ubo_write) void SetConstantBufferOfGame(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress,
                                                                      usize size) const;
    /// A storage block of the stage (gfx_bind_storage)
    GUEST_REPLACE(gfx_bind_storage) void SetUnorderedAccessBufferOfGame(s32 slot, ShaderStage stage,
                                                                        const GpuAddress& gpuAddress, usize size) const;
    /// The texture and sampler's handle, bound to the stage's slot (draw_texture_handle)
    GUEST_REPLACE(draw_texture_handle) void SetTextureAndSamplerOfGame(s32 slot, ShaderStage stage,
                                                                       const DescriptorSlot& textureSlot,
                                                                       const DescriptorSlot& samplerSlot) const;
    /// Vertices without instances: nvnCommandBufferDrawArrays (gfx_draw_arrays)
    GUEST_REPLACE(gfx_draw_arrays) void DrawOfGame(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset) const;
    /// Instances of the vertices (gfx_draw_arrays_instanced)
    GUEST_REPLACE(gfx_draw_arrays_instanced) void DrawOfGame(PrimitiveTopology topology, s32 vertexCount,
                                                             s32 vertexOffset, s32 instanceCount, s32 baseInstance) const;
    /// The channel masks of the 8 targets, 4 bits each (gfx_bind_colour_write_mask)
    GUEST_REPLACE(gfx_bind_colour_write_mask) void BindChannelMasksOfGame(u32 colorMask) const;
    /// The vertex attributes, then the vertex streams (gfx_bind_vertex_state)
    GUEST_REPLACE(gfx_bind_vertex_state) void SetVertexStateOfGame(const VertexState* pVertexState) const;
    /// A vertex buffer of the stream; the stride is not used (gfx_bind_vertex_buffer)
    GUEST_REPLACE(gfx_bind_vertex_buffer) void SetVertexBufferOfGame(s32 bufferIndex, const GpuAddress& gpuAddress,
                                                                     usize stride, usize size) const;
    /// Instances of the indexed vertices, in nn::gfx's order of the arguments (draw_elements_instanced)
    GUEST_REPLACE(draw_elements_instanced) void DrawIndexedOfGame(PrimitiveTopology topology, IndexFormat indexFormat,
                                                                  const GpuAddress& indexBufferAddress, s32 indexCount,
                                                                  s32 baseVertex, s32 instanceCount,
                                                                  s32 baseInstance) const;

    void SetBackend(CommandBufferBackend* pBackend) { m_pBackend = pBackend; }
    CommandBufferBackend* GetBackend() const { return m_pBackend; }
    void SetNativeCommandBuffer(NvnCommandBufferObject* pNative) { m_pNativeCommandBuffer = pNative; }
    NvnCommandBufferObject* GetNativeCommandBuffer() const { return m_pNativeCommandBuffer; }
    Device* GetDevice() const { return m_pDevice; }
    void SetDevice(Device* pDevice) { m_pDevice = pDevice; }
    /// Targets are set (the game's nn::gfx keeps the bit; its End of a target clears it)
    void SetTargetsFlag(bool isSet) { m_StateFlags = static_cast<u8>(isSet ? m_StateFlags | 2u : m_StateFlags & ~2u); }
    u8 GetStateFlags() const { return m_StateFlags; }
    void SetStateFlags(u8 flags) { m_StateFlags = flags; }

private:
    u8 m_Reserved00 = 0;                          // +0x00
    u8 m_StateFlags = 0;                          // +0x01: bit 1 restored from the job holder's saved flags (U)
    u8 m_Reserved02[6] = {};                      // +0x02
    Device* m_pDevice = nullptr;                  // +0x08
    CommandBufferBackend* m_pBackend = nullptr;   // +0x10 (the host's backend, in the engine's reserved words)
    u8 m_Reserved18[0xb8] = {};                   // +0x18
    NvnCommandBufferObject* m_pNativeCommandBuffer = nullptr;   // +0xd0

    friend struct CommandBufferLayoutAssert;
};

struct CommandBufferLayoutAssert {
    static_assert(NN_OFFSETOF(CommandBuffer, m_StateFlags) == 0x01);
    static_assert(NN_OFFSETOF(CommandBuffer, m_pDevice) == 0x08);
    static_assert(NN_OFFSETOF(CommandBuffer, m_pBackend) == 0x10);
    static_assert(NN_OFFSETOF(CommandBuffer, m_pNativeCommandBuffer) == 0xd0);
};

}  // namespace nn::gfx
