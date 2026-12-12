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
    virtual void BindBlendState(void* pCmd, const BlendTargetState* pState) = 0;
    virtual void BindChannelMaskState(void* pCmd, const void* pState) = 0;
    virtual void BindColorState(void* pCmd, const void* pState) = 0;
    virtual void SetBlendColor(void* pCmd, const f32 rgba[4]) = 0;

    virtual void BindDepthStencilState(void* pCmd, const void* pState) = 0;
    virtual void SetStencilValueMask(void* pCmd, u32 faces, u32 mask) = 0;
    virtual void SetStencilMask(void* pCmd, u32 faces, u32 mask) = 0;
    virtual void SetStencilRef(void* pCmd, u32 faces, u32 ref) = 0;
    virtual void SetDepthBounds(void* pCmd, bool enable, f32 nearVal, f32 farVal) = 0;

    virtual void BindPolygonState(void* pCmd, const void* pState) = 0;
    virtual void SetPolygonOffsetClamp(void* pCmd, f32 factor, f32 units, f32 clamp) = 0;
    virtual void BindMultisampleState(void* pCmd, const void* pState) = 0;
    virtual void SetSampleMask(void* pCmd, u32 mask) = 0;
    virtual void SetDepthClamp(void* pCmd, bool enable) = 0;
    virtual void SetRasterizerDiscard(void* pCmd, bool enable) = 0;
    virtual void SetConservativeRasterEnable(void* pCmd, bool enable) = 0;

    virtual void BindProgram(void* pCmd, const void* pProgram, u32 nvnStageBits) = 0;
    virtual void BindVertexAttribState(void* pCmd, s32 count, const void* pAttribs) = 0;
    virtual void BindVertexStreamState(void* pCmd, s32 count, const void* pStreams) = 0;
    virtual void BindVertexBuffer(void* pCmd, s32 index, u64 address, usize size) = 0;
    virtual void BindUniformBuffer(void* pCmd, u32 nvnStage, s32 slot, u64 address, usize size) = 0;
    virtual void BindStorageBuffer(void* pCmd, u32 nvnStage, s32 slot, u64 address, usize size) = 0;

    virtual u64 GetTextureHandle(void* pDevice, u32 textureId, u32 samplerId) = 0;
    virtual void BindTexture(void* pCmd, u32 nvnStage, s32 slot, u64 handle) = 0;

    virtual void DrawArraysInstanced(void* pCmd, u32 nvnPrimitive, s32 firstVertex, s32 vertexCount,
                                     s32 instanceCount, s32 baseInstance) {}
    virtual void DrawElementsInstanced(void* pCmd, u32 nvnPrimitive, u32 nvnIndexType, u64 indexBufferAddress,
                                       s32 indexCount, s32 baseVertex, s32 instanceCount, s32 baseInstance) = 0;
    /// One instance, as NVN's plain call (the same as the instanced one with one)
    virtual void DrawElements(void* pCmd, u32 nvnPrimitive, u32 nvnIndexType, u64 indexBufferAddress, s32 indexCount) {
        DrawElementsInstanced(pCmd, nvnPrimitive, nvnIndexType, indexBufferAddress, indexCount, 0, 1, 0);
    }

    virtual void CallCommands(void* pCmd, const u64* pList) {}
    virtual void DrawMeshTasks(void* pCmd, u32 first, u32 count) {}
    virtual void ResetCounter(void* pCmd) {}
    virtual void SetPointSize(void* pCmd, f32 size) {}
    virtual void SetLineWidth(void* pCmd, f32 width) {}
    virtual void ReportCounter(void* pCmd, u64 address) {}
    virtual void SetRenderEnable(void* pCmd, bool enable) {}
    virtual void SetRenderEnableConditional(void* pCmd, u32 mode, u64 address) {}
    virtual void SetGeometryMode(void* pCmd, u8 mode) {}
    virtual void DispatchCompute(void* pCmd, s32 groupCountX, s32 groupCountY, s32 groupCountZ) {}
    virtual void CallCommandLists(void* pCmd, s32 count, const u64* pHandles) {}
    virtual void Barrier(void* pCmd, u32 bits) {}
    virtual void DispatchComputeIndirect(void* pCmd, u64 indirectAddress) {}
    virtual void DrawMeshTasksIndirect(void* pCmd, u64 indirectAddress) {}
    virtual void SetTiledCacheAction(void* pCmd, u32 action) {}
    virtual void SetPrimitiveRestart(void* pCmd, bool enable, u32 index) {}
    virtual void SetTiledCacheTileSize(void* pCmd, u32 width, u32 height) {}

    // Pass & target scoping
    virtual void BeginRendering(void* pCmd, const RenderingInfo& info) {}
    virtual void EndRendering(void* pCmd) {}
    virtual void SetRenderTargets(void* pCmd, s32 count, const void* const* ppTextures, const void* const* ppViews,
                                  const void* pDepthTexture, const void* pDepthView) {}
    virtual void BeginSecondary(void* pCmd, const SecondaryInheritanceInfo& info) {}
    virtual void EndSecondary(void* pCmd) {}
    virtual void SetRecordingMode(void* pCmd, u32 mode) {}
    virtual void SetComputeOverlapMode(void* pCmd, u32 mode) {}
    virtual void SetTexturePool(void* pCmd, const void* pPool) {}
    virtual void SetSamplerPool(void* pCmd, const void* pPool) {}
    virtual void SetShaderScratchMemory(void* pCmd, void* pPool, s64 offset, u64 size) {}
    virtual void SetComputeWorkloadPriority(void* pCmd, u32 priority) {}

    // Viewports, scissors, depth range
    virtual void SetViewport(void* pCmd, s32 x, s32 y, s32 width, s32 height) {}
    virtual void SetViewports(void* pCmd, s32 first, s32 count, const f32* pRects) {}
    virtual void SetDepthRange(void* pCmd, f32 nearValue, f32 farValue) {}
    virtual void SetDepthRanges(void* pCmd, s32 first, s32 count, const f32* pRanges) {}
    virtual void SetScissor(void* pCmd, s32 x, s32 y, s32 width, s32 height) {}
    virtual void SetScissors(void* pCmd, s32 first, s32 count, const s32* pRects) {}

    // Additional draws
    virtual void DrawArrays(void* pCmd, u32 nvnPrimitive, s32 first, s32 count) {}
    virtual void DrawElementsIndirect(void* pCmd, u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress,
                                      u64 indirectAddress) {}

    // Copies and clears
    virtual void CopyTextureToTexture(void* pCmd, const void* pFrom, const void* pFromView, const CopyRegion* pFromRegion,
                                      const void* pTo, const void* pToView, const CopyRegion* pToRegion, u32 flags) {}
    virtual void CopyTextureToBuffer(void* pCmd, const void* pFrom, const void* pFromView, const CopyRegion* pFromRegion,
                                     u64 toAddress, u32 flags) = 0;
    virtual void CopyBufferToTexture(void* pCmd, u64 fromAddress, const void* pTo, const void* pToView,
                                     const CopyRegion* pToRegion, u32 flags) = 0;
    virtual void ClearColor(void* pCmd, s32 index, const f32* pColor, u32 mask) {}
    virtual void ClearDepthStencil(void* pCmd, f32 depth, u32 depthMask, s32 stencil, u32 stencilMask) {}
    virtual void ClearTexture(void* pCmd, const void* pTexture, const void* pView, const CopyRegion* pRegion,
                              const f32* pColor, u32 mask) {}
    virtual void ClearBuffer(void* pCmd, u64 address, u64 size, u32 value) {}
    virtual void UpdateUniformBuffer(void* pCmd, u64 address, u64 size, s64 offset, u64 dataSize, const void* pData) {}

    // Push constants, deferred/batch/image binds, shading rate
    virtual void PushComputeConstants(void* pCmd, u32 unk, s32 offset, u32 size, const void* pData) {}
    virtual void BindTextures(void* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) {}
    virtual void BindTexturesDeferred(void* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) {}
    virtual void BindStorageBuffers(void* pCmd, u32 nvnStage, s32 first, s32 count, const BufferRange* pRanges) {}
    virtual u64 GetImageHandle(void* pDevice, s32 textureId) { return 0; }
    virtual void BindImage(void* pCmd, u32 nvnStage, s32 slot, u64 handle) {}
    virtual void BindImages(void* pCmd, u32 nvnStage, s32 first, s32 count, const u64* pHandles) {}
    virtual void BindShadingRateImage(void* pCmd, const void* pTexture, u32 level) {}
    virtual void SetShadingRatePaletteMode(void* pCmd, u32 mode) {}
    virtual void ShadingRateImagePalette(void* pCmd, u32 viewport, u32 count, const void* pRates) {}
    virtual void SetConservativeRasterMode(void* pCmd, u32 mode, u32 bits) {}

    // Events & counters
    virtual void SignalEvent(void* pCmd, void* pEvent, u32 mode, u32 stages, u32 flags, u32 value) {}
    virtual void WaitEvent(void* pCmd, void* pEvent, u32 mode, u32 value) {}
    virtual void ReportValue(void* pCmd, u32 value, u64 address) {}
    virtual void ResetCounter(void* pCmd, u32 type) {
        (void)type;
        ResetCounter(pCmd);
    }
    virtual void ReportCounter(void* pCmd, u32 type, u64 address) {
        (void)type;
        ReportCounter(pCmd, address);
    }

    // CommandBuffer lifecycle & memory
    virtual bool InitializeNative(void* pCmd, void* pDevice) { return false; }
    virtual void FinalizeNative(void* pCmd) {}
    virtual void AddControlMemory(void* pCmd, void* pMemory, u64 size) {}
    virtual void AddCommandMemory(void* pCmd, void* pPool, u64 offset, u64 size) {}
    virtual void BeginRecording(void* pCmd) {}
    virtual u64 EndRecording(void* pCmd) { return 0; }
    virtual u64 GetControlMemoryUsed(void* pCmd) { return 0; }
    virtual u64 GetCommandMemoryUsed(void* pCmd) { return 0; }
    virtual void SetMemoryCallback(void* pCmd, const void* pCallback) {}
    virtual void SetMemoryCallbackData(void* pCmd, void* pData) {}
    virtual void SetCommandMemoryCallbackEnabled(void* pCmd, bool enable) {}

    // Dynamic state construction + binding
    virtual void BindBlendDesc(void* pCmd, const BlendDesc& desc) {}
    virtual void BindChannelMasks(void* pCmd, u32 colorMask) {}
    virtual void BindDepthStencilDesc(void* pCmd, const DepthStencilDesc& desc) {}
    virtual void BindPolygonDesc(void* pCmd, const PolygonDesc& desc) {}
};

class CommandBufferBackend;

CommandBufferBackend& GetDefaultCommandBackend();
void SetDefaultCommandBackend(CommandBufferBackend* pBackend);

class CommandBuffer {
public:
    CommandBuffer() = default;
    explicit CommandBuffer(void* pNativeCommandBuffer, void* pDevice = nullptr)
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
    void SetRenderTargets(s32 count, const void* const* ppTextures, const void* const* ppViews,
                          const void* pDepthTexture, const void* pDepthView);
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

    void CopyTextureToTexture(const void* pFrom, const void* pFromView, const CopyRegion* pFromRegion,
                              const void* pTo, const void* pToView, const CopyRegion* pToRegion, u32 flags);
    void CopyTextureToBuffer(const void* pFrom, const void* pFromView, const CopyRegion* pFromRegion, u64 toAddress,
                             u32 flags);
    void CopyBufferToTexture(u64 fromAddress, const void* pTo, const void* pToView, const CopyRegion* pToRegion, u32 flags);
    void ClearColor(s32 index, const f32* pColor, u32 mask);
    void ClearDepthStencil(f32 depth, u32 depthMask, s32 stencil, u32 stencilMask);
    void ClearTexture(const void* pTexture, const void* pView, const CopyRegion* pRegion, const f32* pColor, u32 mask);
    void ClearBuffer(u64 address, u64 size, u32 value);
    void UpdateUniformBuffer(u64 address, u64 size, s64 offset, u64 dataSize, const void* pData);

    void PushComputeConstants(u32 unk, s32 offset, u32 size, const void* pData);
    void BindTextures(u32 nvnStage, s32 first, s32 count, const u64* pHandles);
    void BindTexturesDeferred(u32 nvnStage, s32 first, s32 count, const u64* pHandles);
    void BindStorageBuffers(u32 nvnStage, s32 first, s32 count, const BufferRange* pRanges);
    void BindImage(s32 slot, ShaderStage stage, const DescriptorSlot& imageSlot);
    void BindImage(u32 nvnStage, s32 slot, u64 handle);
    void BindImages(u32 nvnStage, s32 first, s32 count, const u64* pHandles);
    void BindShadingRateImage(const void* pTexture, u32 level);
    void SetShadingRatePaletteMode(u32 mode);
    void ShadingRateImagePalette(u32 viewport, u32 count, const void* pRates);
    void SetConservativeRasterEnable(bool enable);
    void SetConservativeRasterMode(u32 mode, u32 bits);
    void BindTexture(u32 nvnStage, s32 slot, u64 handle);

    void SignalEvent(void* pEvent, u32 mode, u32 stages, u32 flags, u32 value);
    void WaitEvent(void* pEvent, u32 mode, u32 value);
    void ReportValue(u32 value, u64 address);
    void ResetCounter(u32 type);
    void ReportCounter(u32 type, u64 address);
    void ReportCounter(CounterType type, u64 address) { ReportCounter(static_cast<u32>(type), address); }

    bool InitializeNative(void* pDevice);
    void FinalizeNative();
    void AddControlMemory(void* pMemory, u64 size);
    void AddCommandMemory(void* pPool, u64 offset, u64 size);
    void BeginRecording();
    u64 EndRecording();
    u64 GetControlMemoryUsed();
    u64 GetCommandMemoryUsed();
    void SetMemoryCallback(const void* pCallback);
    void SetMemoryCallbackData(void* pData);
    void SetCommandMemoryCallbackEnabled(bool enable);
    void SetTexturePool(const void* pPool);
    void SetSamplerPool(const void* pPool);
    void SetShaderScratchMemory(void* pPool, s64 offset, u64 size);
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
    void SetNativeCommandBuffer(void* pNative) { m_pNativeCommandBuffer = pNative; }
    void* GetNativeCommandBuffer() const { return m_pNativeCommandBuffer; }
    void* GetDevice() const { return m_pDevice; }
    void SetDevice(void* pDevice) { m_pDevice = pDevice; }
    /// Targets are set (the game's nn::gfx keeps the bit; its End of a target clears it)
    void SetTargetsFlag(bool isSet) { m_StateFlags = static_cast<u8>(isSet ? m_StateFlags | 2u : m_StateFlags & ~2u); }
    u8 GetStateFlags() const { return m_StateFlags; }
    void SetStateFlags(u8 flags) { m_StateFlags = flags; }

private:
    u8 m_Reserved00 = 0;                          // +0x00
    u8 m_StateFlags = 0;                          // +0x01: bit 1 restored from the job holder's saved flags (U)
    u8 m_Reserved02[6] = {};                      // +0x02
    void* m_pDevice = nullptr;                    // +0x08
    CommandBufferBackend* m_pBackend = nullptr;   // +0x10 (the host's backend, in the engine's reserved words)
    u8 m_Reserved18[0xb8] = {};                   // +0x18
    void* m_pNativeCommandBuffer = nullptr;       // +0xd0

    friend struct CommandBufferLayoutAssert;
};

struct CommandBufferLayoutAssert {
    static_assert(NN_OFFSETOF(CommandBuffer, m_StateFlags) == 0x01);
    static_assert(NN_OFFSETOF(CommandBuffer, m_pDevice) == 0x08);
    static_assert(NN_OFFSETOF(CommandBuffer, m_pBackend) == 0x10);
    static_assert(NN_OFFSETOF(CommandBuffer, m_pNativeCommandBuffer) == 0xd0);
};

}  // namespace nn::gfx
