#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_CommandList.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_State.h"
#include "nn/types.h"

namespace nn::gfx {

/// Called before each command recorded and each list called (a twin's child refuses them: hrhost/twin.cpp); null: nothing
extern void (*g_pBeforeCommand)();

/// Records the renderer's lists: each command is a call of the renderer's (renderer/api/gpu_cmd_api.h), which records it in
/// Vulkan as it comes. What it is lies in the room the engine's classes have for an NVN command buffer
class CommandBuffer {
public:
    CommandBuffer() = default;
    explicit CommandBuffer(NvnCommandBufferObject* pNativeCommandBuffer, Device* pDevice = nullptr)
        : m_pDevice(pDevice), m_pNativeCommandBuffer(pNativeCommandBuffer) {}

    /// The blend targets, channel masks, colour state and blend colour
    GUEST_REPLACE(gfx_bind_blend_state) void SetBlendState(const BlendState* pBlendState) const;
    /// The depth and stencil state, masks and references
    GUEST_REPLACE(gfx_bind_depth_state) void SetDepthStencilState(const DepthStencilState* pDepthStencilState) const;
    /// The rasterizer state: polygon, offset clamp, multisample, depth clamp and rasterizer discard
    GUEST_REPLACE(gfx_bind_polygon_state) void SetRasterizerState(const RasterizerState* pRasterizerState) const;
    /// The shader's program for the stages
    GUEST_REPLACE(gfx_bind_program) void SetShader(const Shader* pShader, u32 stageBits) const;
    /// The vertex attributes, then the vertex streams
    GUEST_REPLACE(gfx_bind_vertex_state) void SetVertexState(const VertexState* pVertexState) const;
    /// A vertex buffer of the stream; the stride is not used
    GUEST_REPLACE(gfx_bind_vertex_buffer) void SetVertexBuffer(s32 bufferIndex, const GpuAddress& gpuAddress, usize stride, usize size) const;
    /// A uniform block of the stage
    GUEST_REPLACE(vfx_emitter_ubo_write) void SetConstantBuffer(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress, usize size) const;
    /// A storage block of the stage
    GUEST_REPLACE(gfx_bind_storage) void SetUnorderedAccessBuffer(s32 slot, ShaderStage stage, const GpuAddress& gpuAddress, usize size) const;
    /// The texture and sampler's handle, bound to the stage's slot
    GUEST_REPLACE(draw_texture_handle) void SetTextureAndSampler(s32 slot, ShaderStage stage, const DescriptorSlot& textureSlot,
                                                                 const DescriptorSlot& samplerSlot) const;
    /// Instances of the vertices
    GUEST_REPLACE(gfx_draw_arrays_instanced) void Draw(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset, s32 instanceCount,
                                                       s32 baseInstance) const;
    /// Vertices without instances
    GUEST_REPLACE(gfx_draw_arrays) void Draw(PrimitiveTopology topology, s32 vertexCount, s32 vertexOffset) const;
    void DrawIndexed(PrimitiveTopology topology, IndexFormat indexFormat, const GpuAddress& indexBufferAddress, s32 indexCount,
                     s32 instanceCount, s32 baseVertex, s32 baseInstance) const;
    /// The same in the order of the game's arguments
    GUEST_REPLACE(draw_elements_instanced) void DrawIndexedOfGame(PrimitiveTopology topology, IndexFormat indexFormat,
                                                                  const GpuAddress& indexBufferAddress, s32 indexCount,
                                                                  s32 baseVertex, s32 instanceCount, s32 baseInstance) const;
    /// Resets the target's counter; none for compute invocations, which NVN does not count
    GUEST_REPLACE(gfx_query_begin) void BeginQuery(QueryTarget target) const;
    /// Reports the target's counter to the address; none for compute invocations
    GUEST_REPLACE(gfx_query_end) void EndQuery(const GpuAddress& address, QueryTarget target) const;
    /// Reports the time stamp counter to the address
    GUEST_REPLACE(gfx_write_timestamp) void WriteTimestamp(const GpuAddress& address) const;

    // State
    /// The blend of the targets that do (color.blendTargets), then which they are
    void BindBlend(const ColorState& color, const BlendTargetState (&targets)[8]) const;
    /// The channel masks of the 8 targets, 4 bits each
    GUEST_REPLACE(gfx_bind_colour_write_mask) void BindChannelMasks(u32 colorMask) const;
    void BindDepthStencilTest(const DepthStencilTestState& state) const;
    void BindPolygon(const PolygonState& state) const;
    void SetBlendColor(const f32 rgba[4]) const;
    void SetStencilValueMask(u32 faces, u32 mask) const;
    void SetStencilMask(u32 faces, u32 mask) const;
    void SetStencilRef(u32 faces, u32 ref) const;
    void SetPolygonOffsetClamp(f32 factor, f32 units, f32 clamp) const;
    void SetDepthClamp(bool enable) const;
    void SetPrimitiveRestart(bool enable, u32 index) const;
    void SetRenderEnable(bool enable) const;
    void SetRenderEnableConditional(u32 mode, u64 address) const;

    // Programs, vertices and resources, by NVN's stages
    void BindProgram(const NvnProgramObject* pProgram, u32 nvnStageBits) const;
    void BindVertexAttribState(s32 count, const VertexAttribState* pAttribs) const;
    void BindVertexStreamState(s32 count, const VertexStreamState* pStreams) const;
    void BindUniformBuffer(u32 nvnStage, s32 slot, u64 address, usize size) const;
    void BindStorageBuffer(u32 nvnStage, s32 slot, u64 address, usize size) const;
    void BindStorageBuffers(u32 nvnStage, s32 first, s32 count, const BufferRange* pRanges) const;
    void BindTexture(u32 nvnStage, s32 slot, u64 handle) const;
    void BindTextures(u32 nvnStage, s32 first, s32 count, const u64* pHandles) const;
    /// Handles read from the array when the list is submitted, not now
    void BindTexturesDeferred(u32 nvnStage, s32 first, s32 count, const u64* pHandles) const;
    void BindImage(s32 slot, ShaderStage stage, const DescriptorSlot& imageSlot) const;
    void BindImage(u32 nvnStage, s32 slot, u64 handle) const;
    void BindImages(u32 nvnStage, s32 first, s32 count, const u64* pHandles) const;
    void SetTexturePool(const NvnTexturePoolObject* pPool) const;
    void SetSamplerPool(const NvnSamplerPoolObject* pPool) const;
    void PushComputeConstants(s32 offset, u32 size, const void* pData) const;

    // Targets, viewports, scissors
    /// The targets, the scissor and the viewport of the area, and the clears that the attachments ask for
    void BeginRendering(const RenderingInfo& info) const;
    void SetRenderTargets(s32 count, const NvnTextureObject* const* ppTextures, const NvnTextureViewObject* const* ppViews,
                          const NvnTextureObject* pDepthTexture, const NvnTextureViewObject* pDepthView) const;
    void SetViewport(s32 x, s32 y, s32 width, s32 height) const;
    void SetViewports(s32 first, s32 count, const f32* pRects) const;
    void SetDepthRange(f32 nearValue, f32 farValue) const;
    void SetDepthRanges(s32 first, s32 count, const f32* pRanges) const;
    void SetScissor(s32 x, s32 y, s32 width, s32 height) const;
    void SetScissors(s32 first, s32 count, const s32* pRects) const;

    // Draws, dispatches and called lists
    void DrawArrays(u32 nvnPrimitive, s32 first, s32 count) const;
    void DrawArrays(DrawPrimitive primitive, s32 first, s32 count) const { DrawArrays(static_cast<u32>(primitive), first, count); }
    void DrawArraysInstanced(u32 nvnPrimitive, s32 first, s32 count, s32 instanceCount, s32 baseInstance) const;
    void DrawElements(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, s32 indexCount, s32 instanceCount, s32 baseVertex,
                      s32 baseInstance) const;
    /// One instance (NVN's plain call: other command bytes than the instanced one)
    void DrawElements(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, s32 indexCount) const;
    void DrawElementsIndirect(u32 nvnPrimitive, u32 nvnIndexType, u64 indexAddress, u64 indirectAddress) const;
    void DrawElementsIndirect(PrimitiveTopology topology, IndexFormat indexFormat, const GpuAddress& indexAddress,
                              const GpuAddress& indirectAddress) const;
    void DrawMeshTasks(u32 first, u32 count) const;
    void DrawMeshTasksIndirect(u64 indirectAddress) const;
    void Dispatch(s32 groupCountX, s32 groupCountY, s32 groupCountZ) const;
    void DispatchIndirect(u64 indirectAddress) const;
    void CallCommands(const CommandListRef& list) const;
    void CallCommands(s32 count, NativeCommandList* const* ppLists) const;

    // Copies and clears
    void CopyTextureToTexture(const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion,
                              const NvnTextureObject* pTo, const NvnTextureViewObject* pToView, const CopyRegion* pToRegion, u32 flags) const;
    void CopyTextureToBuffer(const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion,
                             u64 toAddress, u32 flags) const;
    void CopyBufferToTexture(u64 fromAddress, const NvnTextureObject* pTo, const NvnTextureViewObject* pToView, const CopyRegion* pToRegion,
                             u32 flags) const;
    void ClearColor(s32 index, const f32* pColor, u32 mask) const;
    void ClearDepthStencil(f32 depth, u32 depthMask, s32 stencil, u32 stencilMask) const;
    void ClearTexture(const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const CopyRegion* pRegion, const f32* pColor,
                      u32 mask) const;
    void ClearBuffer(u64 address, u64 size, u32 value) const;
    void UpdateUniformBuffer(u64 address, u64 size, s64 offset, u64 dataSize, const void* pData) const;

    // Barriers, events and counters
    void Barrier(u32 bits) const;
    /// The event is set to the value once the work before it is done
    void SignalEvent(Event& event, u32 value) const;
    /// The work after it waits until the event has the value
    void WaitEvent(Event& event, u32 value) const;
    void ResetCounter() const;
    void ResetCounter(u32 type) const;
    void ReportCounter(u64 address) const;
    void ReportCounter(u32 type, u64 address) const;
    void ReportCounter(CounterType type, u64 address) const { ReportCounter(static_cast<u32>(type), address); }

    // What the game sets and the renderer has no use for: points and line widths come out of the shaders, the tiled cache,
    // the scratch memory and the recording modes are the console's, and there is no conservative raster or variable rate shading
    void EndRendering() const {}
    void BeginSecondary(const SecondaryInheritanceInfo&) const {}
    void EndSecondary() const {}
    void SetRecordingMode(u32) const {}
    void SetComputeOverlapMode(u32) const {}
    void SetComputeWorkloadPriority(u32) const {}
    void SetShaderScratchMemory(NvnMemoryPoolObject*, s64, u64) const {}
    void SetTiledCacheAction(u32) const {}
    void SetTiledCacheTileSize(u32, u32) const {}
    void SetGeometryMode(u8) const {}
    void SetPointSize(f32) const {}
    void SetLineWidth(f32 width) const;   // (a width other than 1 is logged once)
    void SetConservativeRasterEnable(bool) const {}
    void BindShadingRateImage(const NvnTextureObject*, u32) const {}
    void ShadingRateImagePalette(u32, u32, const void*) const {}
    // Not implemented: each stops the game
    void SetShadingRatePaletteMode(u32 mode) const;
    void SetConservativeRasterMode(u32 mode, u32 bits) const;
    void ReportValue(u32 value, u64 address) const;

    /// Made in its native object, over any bytes; its end lets go of a list begun and not ended
    void InitializeNative() const;
    void FinalizeNative() const;
    /// Begins a list of the kind
    void BeginRecording(const CommandListInfo& info) const;
    /// Begins a list of the last one's kind: what follows a part submitted on its own
    void ContinueRecording() const;
    /// Ends the list: the caller's from here
    CommandListRef EndRecording() const;
    /// The renderer's list being recorded, or null
    void* GetOpenList() const;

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
    u8 m_Reserved10[0xc0] = {};                   // +0x10
    NvnCommandBufferObject* m_pNativeCommandBuffer = nullptr;   // +0xd0

    friend struct CommandBufferLayoutAssert;
};

struct CommandBufferLayoutAssert {
    static_assert(NN_OFFSETOF(CommandBuffer, m_StateFlags) == 0x01);
    static_assert(NN_OFFSETOF(CommandBuffer, m_pDevice) == 0x08);
    static_assert(NN_OFFSETOF(CommandBuffer, m_pNativeCommandBuffer) == 0xd0);
};

}  // namespace nn::gfx
