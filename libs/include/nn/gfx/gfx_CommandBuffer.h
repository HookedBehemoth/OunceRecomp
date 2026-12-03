#pragma once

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
};

class CommandBuffer {
public:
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
    void SetTiledCacheTileSize(u32 width, u32 height);

    void SetBackend(CommandBufferBackend* pBackend) { m_pBackend = pBackend; }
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
