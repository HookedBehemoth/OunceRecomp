#pragma once

#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/types.h"

namespace nn::gfx::vk {

using VkDevice = struct VkDevice_T*;
using VkCommandBuffer = struct VkCommandBuffer_T*;
using VkBuffer = struct VkBuffer_T*;
using VkDeviceMemory = struct VkDeviceMemory_T*;
using VkPipeline = struct VkPipeline_T*;
using VkPipelineLayout = struct VkPipelineLayout_T*;
using VkDescriptorSet = struct VkDescriptorSet_T*;

struct VulkanBufferHandle {
    VkDevice device = nullptr;
    VkBuffer buffer = nullptr;
    VkDeviceMemory memory = nullptr;
    void* pMapped = nullptr;
};

struct VulkanDispatch {
    void (*cmdBindBlendState)(VkCommandBuffer cmd, const BlendTargetState* pState) = nullptr;
    void (*cmdBindChannelMaskState)(VkCommandBuffer cmd, const void* pState) = nullptr;
    void (*cmdBindColorState)(VkCommandBuffer cmd, const void* pState) = nullptr;
    void (*cmdSetBlendConstants)(VkCommandBuffer cmd, const f32 rgba[4]) = nullptr;
    void (*cmdCopyTextureToBuffer)(VkCommandBuffer cmd, const void* pFrom, const void* pFromView,
                                   const CopyRegion* pFromRegion, u64 toAddress, u32 flags) = nullptr;
    void (*cmdCopyBufferToTexture)(VkCommandBuffer cmd, u64 fromAddress, const void* pTo, const void* pToView,
                                   const CopyRegion* pToRegion, u32 flags) = nullptr;

    void (*cmdBindDepthStencilState)(VkCommandBuffer cmd, const void* pState) = nullptr;
    void (*cmdSetStencilCompareMask)(VkCommandBuffer cmd, u32 faceMask, u32 compareMask) = nullptr;
    void (*cmdSetStencilWriteMask)(VkCommandBuffer cmd, u32 faceMask, u32 writeMask) = nullptr;
    void (*cmdSetStencilReference)(VkCommandBuffer cmd, u32 faceMask, u32 reference) = nullptr;
    void (*cmdSetDepthBounds)(VkCommandBuffer cmd, bool enable, f32 minDepth, f32 maxDepth) = nullptr;

    void (*cmdBindPolygonState)(VkCommandBuffer cmd, const void* pState) = nullptr;
    void (*cmdSetDepthBias)(VkCommandBuffer cmd, f32 slopeFactor, f32 constantFactor, f32 clamp) = nullptr;
    void (*cmdBindMultisampleState)(VkCommandBuffer cmd, const void* pState) = nullptr;
    void (*cmdSetSampleMask)(VkCommandBuffer cmd, u32 mask) = nullptr;
    void (*cmdSetDepthClampEnable)(VkCommandBuffer cmd, bool enable) = nullptr;
    void (*cmdSetRasterizerDiscardEnable)(VkCommandBuffer cmd, bool enable) = nullptr;
    void (*cmdSetConservativeRasterEnable)(VkCommandBuffer cmd, bool enable) = nullptr;

    void (*cmdBindShaderProgram)(VkCommandBuffer cmd, const void* pProgram, u32 stageBits) = nullptr;
    void (*cmdBindVertexAttribs)(VkCommandBuffer cmd, s32 count, const void* pAttribs) = nullptr;
    void (*cmdBindVertexStreams)(VkCommandBuffer cmd, s32 count, const void* pStreams) = nullptr;
    void (*cmdBindVertexBuffer)(VkCommandBuffer cmd, s32 binding, u64 address, usize size) = nullptr;
    void (*cmdBindUniformBuffer)(VkCommandBuffer cmd, u32 stage, s32 slot, u64 address, usize size) = nullptr;
    void (*cmdBindStorageBuffer)(VkCommandBuffer cmd, u32 stage, s32 slot, u64 address, usize size) = nullptr;

    u64 (*getTextureHandle)(VkDevice device, u32 textureId, u32 samplerId) = nullptr;
    void (*cmdBindTexture)(VkCommandBuffer cmd, u32 stage, s32 slot, u64 handle) = nullptr;
    void (*cmdDraw)(VkCommandBuffer cmd, u32 topology, s32 firstVertex, s32 vertexCount, s32 instanceCount,
                    s32 firstInstance) = nullptr;
    void (*cmdDrawIndexed)(VkCommandBuffer cmd, u32 topology, u32 indexType, u64 indexBufferAddr, s32 indexCount,
                           s32 vertexOffset, s32 instanceCount, s32 firstInstance) = nullptr;

    void* (*mapBuffer)(VulkanBufferHandle* pHandle) = nullptr;
    void (*flushBuffer)(VulkanBufferHandle* pHandle, isize offset, usize size) = nullptr;
};

class VulkanCommandBufferBackend final : public CommandBufferBackend {
public:
    explicit VulkanCommandBufferBackend(const VulkanDispatch* pDispatch = nullptr) : m_pDispatch(pDispatch) {}

    void SetDispatch(const VulkanDispatch* pDispatch) { m_pDispatch = pDispatch; }
    const VulkanDispatch* GetDispatch() const { return m_pDispatch; }

    void BindBlendState(void* pCmd, const BlendTargetState* pState) override;
    void BindChannelMaskState(void* pCmd, const void* pState) override;
    void BindColorState(void* pCmd, const void* pState) override;
    void SetBlendColor(void* pCmd, const f32 rgba[4]) override;
    void CopyTextureToBuffer(void* pCmd, const void* pFrom, const void* pFromView, const CopyRegion* pFromRegion,
                             u64 toAddress, u32 flags) override;
    void CopyBufferToTexture(void* pCmd, u64 fromAddress, const void* pTo, const void* pToView, const CopyRegion* pToRegion,
                             u32 flags) override;

    void BindDepthStencilState(void* pCmd, const void* pState) override;
    void SetStencilValueMask(void* pCmd, u32 faces, u32 mask) override;
    void SetStencilMask(void* pCmd, u32 faces, u32 mask) override;
    void SetStencilRef(void* pCmd, u32 faces, u32 ref) override;
    void SetDepthBounds(void* pCmd, bool enable, f32 nearVal, f32 farVal) override;

    void BindPolygonState(void* pCmd, const void* pState) override;
    void SetPolygonOffsetClamp(void* pCmd, f32 factor, f32 units, f32 clamp) override;
    void BindMultisampleState(void* pCmd, const void* pState) override;
    void SetSampleMask(void* pCmd, u32 mask) override;
    void SetDepthClamp(void* pCmd, bool enable) override;
    void SetRasterizerDiscard(void* pCmd, bool enable) override;
    void SetConservativeRasterEnable(void* pCmd, bool enable) override;

    void BindProgram(void* pCmd, const void* pProgram, u32 stageBits) override;
    void BindVertexAttribState(void* pCmd, s32 count, const void* pAttribs) override;
    void BindVertexStreamState(void* pCmd, s32 count, const void* pStreams) override;
    void BindVertexBuffer(void* pCmd, s32 index, u64 address, usize size) override;
    void BindUniformBuffer(void* pCmd, u32 stage, s32 slot, u64 address, usize size) override;
    void BindStorageBuffer(void* pCmd, u32 stage, s32 slot, u64 address, usize size) override;

    u64 GetTextureHandle(void* pDevice, u32 textureId, u32 samplerId) override;
    void BindTexture(void* pCmd, u32 stage, s32 slot, u64 handle) override;

    void DrawArraysInstanced(void* pCmd, u32 topology, s32 firstVertex, s32 vertexCount, s32 instanceCount,
                             s32 baseInstance) override;
    void DrawElementsInstanced(void* pCmd, u32 topology, u32 indexType, u64 indexBufferAddress, s32 indexCount,
                               s32 baseVertex, s32 instanceCount, s32 baseInstance) override;

private:
    const VulkanDispatch* m_pDispatch;
};

void SetActiveVulkanDispatch(const VulkanDispatch* pDispatch);
const VulkanDispatch* GetActiveVulkanDispatch();

}  // namespace nn::gfx::vk
