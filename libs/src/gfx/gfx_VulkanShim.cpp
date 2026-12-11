#include "nn/gfx/gfx_VulkanShim.h"

#include "nn/gfx/gfx_ResourceBackend.h"

namespace nn::gfx::vk {

namespace {
const VulkanDispatch* g_pActiveDispatch = nullptr;
}  // namespace

void SetActiveVulkanDispatch(const VulkanDispatch* pDispatch) {
    g_pActiveDispatch = pDispatch;
}

const VulkanDispatch* GetActiveVulkanDispatch() {
    return g_pActiveDispatch;
}

void VulkanCommandBufferBackend::BindBlendState(void* pCmd, const BlendTargetState* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindBlendState) {
        m_pDispatch->cmdBindBlendState(static_cast<VkCommandBuffer>(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::CopyTextureToBuffer(void* pCmd, const void* pFrom, const void* pFromView,
                                                     const CopyRegion* pFromRegion, u64 toAddress, u32 flags) {
    if (m_pDispatch && m_pDispatch->cmdCopyTextureToBuffer) {
        m_pDispatch->cmdCopyTextureToBuffer(static_cast<VkCommandBuffer>(pCmd), pFrom, pFromView, pFromRegion, toAddress,
                                            flags);
    }
}

void VulkanCommandBufferBackend::CopyBufferToTexture(void* pCmd, u64 fromAddress, const void* pTo, const void* pToView,
                                                     const CopyRegion* pToRegion, u32 flags) {
    if (m_pDispatch && m_pDispatch->cmdCopyBufferToTexture) {
        m_pDispatch->cmdCopyBufferToTexture(static_cast<VkCommandBuffer>(pCmd), fromAddress, pTo, pToView, pToRegion,
                                            flags);
    }
}

void VulkanCommandBufferBackend::BindChannelMaskState(void* pCmd, const void* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindChannelMaskState) {
        m_pDispatch->cmdBindChannelMaskState(static_cast<VkCommandBuffer>(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::BindColorState(void* pCmd, const void* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindColorState) {
        m_pDispatch->cmdBindColorState(static_cast<VkCommandBuffer>(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::SetBlendColor(void* pCmd, const f32 rgba[4]) {
    if (m_pDispatch && m_pDispatch->cmdSetBlendConstants) {
        m_pDispatch->cmdSetBlendConstants(static_cast<VkCommandBuffer>(pCmd), rgba);
    }
}

void VulkanCommandBufferBackend::BindDepthStencilState(void* pCmd, const void* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindDepthStencilState) {
        m_pDispatch->cmdBindDepthStencilState(static_cast<VkCommandBuffer>(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::SetStencilValueMask(void* pCmd, u32 faces, u32 mask) {
    if (m_pDispatch && m_pDispatch->cmdSetStencilCompareMask) {
        m_pDispatch->cmdSetStencilCompareMask(static_cast<VkCommandBuffer>(pCmd), faces, mask);
    }
}

void VulkanCommandBufferBackend::SetStencilMask(void* pCmd, u32 faces, u32 mask) {
    if (m_pDispatch && m_pDispatch->cmdSetStencilWriteMask) {
        m_pDispatch->cmdSetStencilWriteMask(static_cast<VkCommandBuffer>(pCmd), faces, mask);
    }
}

void VulkanCommandBufferBackend::SetStencilRef(void* pCmd, u32 faces, u32 ref) {
    if (m_pDispatch && m_pDispatch->cmdSetStencilReference) {
        m_pDispatch->cmdSetStencilReference(static_cast<VkCommandBuffer>(pCmd), faces, ref);
    }
}

void VulkanCommandBufferBackend::SetDepthBounds(void* pCmd, bool enable, f32 nearVal, f32 farVal) {
    if (m_pDispatch && m_pDispatch->cmdSetDepthBounds) {
        m_pDispatch->cmdSetDepthBounds(static_cast<VkCommandBuffer>(pCmd), enable, nearVal, farVal);
    }
}

void VulkanCommandBufferBackend::BindPolygonState(void* pCmd, const void* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindPolygonState) {
        m_pDispatch->cmdBindPolygonState(static_cast<VkCommandBuffer>(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::SetPolygonOffsetClamp(void* pCmd, f32 factor, f32 units, f32 clamp) {
    if (m_pDispatch && m_pDispatch->cmdSetDepthBias) {
        m_pDispatch->cmdSetDepthBias(static_cast<VkCommandBuffer>(pCmd), factor, units, clamp);
    }
}

void VulkanCommandBufferBackend::BindMultisampleState(void* pCmd, const void* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindMultisampleState) {
        m_pDispatch->cmdBindMultisampleState(static_cast<VkCommandBuffer>(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::SetSampleMask(void* pCmd, u32 mask) {
    if (m_pDispatch && m_pDispatch->cmdSetSampleMask) {
        m_pDispatch->cmdSetSampleMask(static_cast<VkCommandBuffer>(pCmd), mask);
    }
}

void VulkanCommandBufferBackend::SetDepthClamp(void* pCmd, bool enable) {
    if (m_pDispatch && m_pDispatch->cmdSetDepthClampEnable) {
        m_pDispatch->cmdSetDepthClampEnable(static_cast<VkCommandBuffer>(pCmd), enable);
    }
}

void VulkanCommandBufferBackend::SetRasterizerDiscard(void* pCmd, bool enable) {
    if (m_pDispatch && m_pDispatch->cmdSetRasterizerDiscardEnable) {
        m_pDispatch->cmdSetRasterizerDiscardEnable(static_cast<VkCommandBuffer>(pCmd), enable);
    }
}

void VulkanCommandBufferBackend::SetConservativeRasterEnable(void* pCmd, bool enable) {
    if (m_pDispatch && m_pDispatch->cmdSetConservativeRasterEnable) {
        m_pDispatch->cmdSetConservativeRasterEnable(static_cast<VkCommandBuffer>(pCmd), enable);
    }
}

void VulkanCommandBufferBackend::BindProgram(void* pCmd, const void* pProgram, u32 stageBits) {
    if (m_pDispatch && m_pDispatch->cmdBindShaderProgram) {
        m_pDispatch->cmdBindShaderProgram(static_cast<VkCommandBuffer>(pCmd), pProgram, stageBits);
    }
}

void VulkanCommandBufferBackend::BindVertexAttribState(void* pCmd, s32 count, const void* pAttribs) {
    if (m_pDispatch && m_pDispatch->cmdBindVertexAttribs) {
        m_pDispatch->cmdBindVertexAttribs(static_cast<VkCommandBuffer>(pCmd), count, pAttribs);
    }
}

void VulkanCommandBufferBackend::BindVertexStreamState(void* pCmd, s32 count, const void* pStreams) {
    if (m_pDispatch && m_pDispatch->cmdBindVertexStreams) {
        m_pDispatch->cmdBindVertexStreams(static_cast<VkCommandBuffer>(pCmd), count, pStreams);
    }
}

void VulkanCommandBufferBackend::BindVertexBuffer(void* pCmd, s32 index, u64 address, usize size) {
    if (m_pDispatch && m_pDispatch->cmdBindVertexBuffer) {
        m_pDispatch->cmdBindVertexBuffer(static_cast<VkCommandBuffer>(pCmd), index, address, size);
    }
}

void VulkanCommandBufferBackend::BindUniformBuffer(void* pCmd, u32 stage, s32 slot, u64 address, usize size) {
    if (m_pDispatch && m_pDispatch->cmdBindUniformBuffer) {
        m_pDispatch->cmdBindUniformBuffer(static_cast<VkCommandBuffer>(pCmd), stage, slot, address, size);
    }
}

void VulkanCommandBufferBackend::BindStorageBuffer(void* pCmd, u32 stage, s32 slot, u64 address, usize size) {
    if (m_pDispatch && m_pDispatch->cmdBindStorageBuffer) {
        m_pDispatch->cmdBindStorageBuffer(static_cast<VkCommandBuffer>(pCmd), stage, slot, address, size);
    }
}

u64 VulkanCommandBufferBackend::GetTextureHandle(void* pDevice, u32 textureId, u32 samplerId) {
    if (m_pDispatch && m_pDispatch->getTextureHandle) {
        return m_pDispatch->getTextureHandle(static_cast<VkDevice>(pDevice), textureId, samplerId);
    }
    return 0;
}

void VulkanCommandBufferBackend::BindTexture(void* pCmd, u32 stage, s32 slot, u64 handle) {
    if (m_pDispatch && m_pDispatch->cmdBindTexture) {
        m_pDispatch->cmdBindTexture(static_cast<VkCommandBuffer>(pCmd), stage, slot, handle);
    }
}

void VulkanCommandBufferBackend::DrawArraysInstanced(void* pCmd, u32 topology, s32 firstVertex, s32 vertexCount,
                                                     s32 instanceCount, s32 baseInstance) {
    if (m_pDispatch && m_pDispatch->cmdDraw) {
        m_pDispatch->cmdDraw(static_cast<VkCommandBuffer>(pCmd), topology, firstVertex, vertexCount, instanceCount,
                             baseInstance);
    }
}

void VulkanCommandBufferBackend::DrawElementsInstanced(void* pCmd, u32 topology, u32 indexType, u64 indexBufferAddress,
                                                       s32 indexCount, s32 baseVertex, s32 instanceCount,
                                                       s32 baseInstance) {
    if (m_pDispatch && m_pDispatch->cmdDrawIndexed) {
        m_pDispatch->cmdDrawIndexed(static_cast<VkCommandBuffer>(pCmd), topology, indexType, indexBufferAddress,
                                    indexCount, baseVertex, instanceCount, baseInstance);
    }
}

}  // namespace nn::gfx::vk

namespace nn::gfx::detail {

void* MapBufferHandle(void* pHandle) {
    if (void* pMapped = GetResourceBackend().BufferMap(pHandle)) return pMapped;
    const auto* pDispatch = vk::GetActiveVulkanDispatch();
    if (pDispatch && pDispatch->mapBuffer) {
        return pDispatch->mapBuffer(static_cast<vk::VulkanBufferHandle*>(pHandle));
    }
    auto* pBuf = static_cast<vk::VulkanBufferHandle*>(pHandle);
    return pBuf ? pBuf->pMapped : nullptr;
}

void FlushBufferHandle(void* pHandle, isize offset, usize size) {
    GetResourceBackend().BufferFlushMappedRange(pHandle, offset, size);
    const auto* pDispatch = vk::GetActiveVulkanDispatch();
    if (pDispatch && pDispatch->flushBuffer) {
        pDispatch->flushBuffer(static_cast<vk::VulkanBufferHandle*>(pHandle), offset, size);
    }
}

void InvalidateBufferHandle(void* pHandle, isize offset, usize size) {
    GetResourceBackend().BufferInvalidateMappedRange(pHandle, offset, size);
    // Host-visible Vulkan memory here is coherent: nothing to invalidate.
}

}  // namespace nn::gfx::detail
