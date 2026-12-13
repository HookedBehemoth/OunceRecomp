#include "nn/gfx/gfx_VulkanShim.h"

#include "nn/gfx/gfx_ResourceBackend.h"

namespace nn::gfx::vk {

namespace {
const VulkanDispatch* g_pActiveDispatch = nullptr;

/// The command buffer's slot holds a Vulkan command buffer under this back end, and the device slot a Vulkan device
VkCommandBuffer ToVkCommandBuffer(NvnCommandBufferObject* pCmd) { return reinterpret_cast<VkCommandBuffer>(pCmd); }
VkDevice ToVkDevice(const Device* pDevice) { return reinterpret_cast<VkDevice>(const_cast<Device*>(pDevice)); }
}  // namespace

void SetActiveVulkanDispatch(const VulkanDispatch* pDispatch) {
    g_pActiveDispatch = pDispatch;
}

const VulkanDispatch* GetActiveVulkanDispatch() {
    return g_pActiveDispatch;
}

void VulkanCommandBufferBackend::BindBlendState(NvnCommandBufferObject* pCmd, const BlendTargetState* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindBlendState) {
        m_pDispatch->cmdBindBlendState(ToVkCommandBuffer(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::CopyTextureToBuffer(NvnCommandBufferObject* pCmd, const NvnTextureObject* pFrom, const NvnTextureViewObject* pFromView, const CopyRegion* pFromRegion, u64 toAddress, u32 flags) {
    if (m_pDispatch && m_pDispatch->cmdCopyTextureToBuffer) {
        m_pDispatch->cmdCopyTextureToBuffer(ToVkCommandBuffer(pCmd), pFrom, pFromView, pFromRegion, toAddress,
                                            flags);
    }
}

void VulkanCommandBufferBackend::CopyBufferToTexture(NvnCommandBufferObject* pCmd, u64 fromAddress, const NvnTextureObject* pTo, const NvnTextureViewObject* pToView, const CopyRegion* pToRegion, u32 flags) {
    if (m_pDispatch && m_pDispatch->cmdCopyBufferToTexture) {
        m_pDispatch->cmdCopyBufferToTexture(ToVkCommandBuffer(pCmd), fromAddress, pTo, pToView, pToRegion,
                                            flags);
    }
}

void VulkanCommandBufferBackend::BindChannelMaskState(NvnCommandBufferObject* pCmd, const NvnChannelMaskStateObject* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindChannelMaskState) {
        m_pDispatch->cmdBindChannelMaskState(ToVkCommandBuffer(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::BindColorState(NvnCommandBufferObject* pCmd, const NvnColorStateObject* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindColorState) {
        m_pDispatch->cmdBindColorState(ToVkCommandBuffer(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::SetBlendColor(NvnCommandBufferObject* pCmd, const f32 rgba[4]) {
    if (m_pDispatch && m_pDispatch->cmdSetBlendConstants) {
        m_pDispatch->cmdSetBlendConstants(ToVkCommandBuffer(pCmd), rgba);
    }
}

void VulkanCommandBufferBackend::BindDepthStencilState(NvnCommandBufferObject* pCmd, const NvnDepthStencilStateObject* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindDepthStencilState) {
        m_pDispatch->cmdBindDepthStencilState(ToVkCommandBuffer(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::SetStencilValueMask(NvnCommandBufferObject* pCmd, u32 faces, u32 mask) {
    if (m_pDispatch && m_pDispatch->cmdSetStencilCompareMask) {
        m_pDispatch->cmdSetStencilCompareMask(ToVkCommandBuffer(pCmd), faces, mask);
    }
}

void VulkanCommandBufferBackend::SetStencilMask(NvnCommandBufferObject* pCmd, u32 faces, u32 mask) {
    if (m_pDispatch && m_pDispatch->cmdSetStencilWriteMask) {
        m_pDispatch->cmdSetStencilWriteMask(ToVkCommandBuffer(pCmd), faces, mask);
    }
}

void VulkanCommandBufferBackend::SetStencilRef(NvnCommandBufferObject* pCmd, u32 faces, u32 ref) {
    if (m_pDispatch && m_pDispatch->cmdSetStencilReference) {
        m_pDispatch->cmdSetStencilReference(ToVkCommandBuffer(pCmd), faces, ref);
    }
}

void VulkanCommandBufferBackend::SetDepthBounds(NvnCommandBufferObject* pCmd, bool enable, f32 nearVal, f32 farVal) {
    if (m_pDispatch && m_pDispatch->cmdSetDepthBounds) {
        m_pDispatch->cmdSetDepthBounds(ToVkCommandBuffer(pCmd), enable, nearVal, farVal);
    }
}

void VulkanCommandBufferBackend::BindPolygonState(NvnCommandBufferObject* pCmd, const NvnPolygonStateObject* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindPolygonState) {
        m_pDispatch->cmdBindPolygonState(ToVkCommandBuffer(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::SetPolygonOffsetClamp(NvnCommandBufferObject* pCmd, f32 factor, f32 units, f32 clamp) {
    if (m_pDispatch && m_pDispatch->cmdSetDepthBias) {
        m_pDispatch->cmdSetDepthBias(ToVkCommandBuffer(pCmd), factor, units, clamp);
    }
}

void VulkanCommandBufferBackend::BindMultisampleState(NvnCommandBufferObject* pCmd, const NvnMultisampleStateObject* pState) {
    if (m_pDispatch && m_pDispatch->cmdBindMultisampleState) {
        m_pDispatch->cmdBindMultisampleState(ToVkCommandBuffer(pCmd), pState);
    }
}

void VulkanCommandBufferBackend::SetSampleMask(NvnCommandBufferObject* pCmd, u32 mask) {
    if (m_pDispatch && m_pDispatch->cmdSetSampleMask) {
        m_pDispatch->cmdSetSampleMask(ToVkCommandBuffer(pCmd), mask);
    }
}

void VulkanCommandBufferBackend::SetDepthClamp(NvnCommandBufferObject* pCmd, bool enable) {
    if (m_pDispatch && m_pDispatch->cmdSetDepthClampEnable) {
        m_pDispatch->cmdSetDepthClampEnable(ToVkCommandBuffer(pCmd), enable);
    }
}

void VulkanCommandBufferBackend::SetRasterizerDiscard(NvnCommandBufferObject* pCmd, bool enable) {
    if (m_pDispatch && m_pDispatch->cmdSetRasterizerDiscardEnable) {
        m_pDispatch->cmdSetRasterizerDiscardEnable(ToVkCommandBuffer(pCmd), enable);
    }
}

void VulkanCommandBufferBackend::SetConservativeRasterEnable(NvnCommandBufferObject* pCmd, bool enable) {
    if (m_pDispatch && m_pDispatch->cmdSetConservativeRasterEnable) {
        m_pDispatch->cmdSetConservativeRasterEnable(ToVkCommandBuffer(pCmd), enable);
    }
}

void VulkanCommandBufferBackend::BindProgram(NvnCommandBufferObject* pCmd, const NvnProgramObject* pProgram, u32 stageBits) {
    if (m_pDispatch && m_pDispatch->cmdBindShaderProgram) {
        m_pDispatch->cmdBindShaderProgram(ToVkCommandBuffer(pCmd), pProgram, stageBits);
    }
}

void VulkanCommandBufferBackend::BindVertexAttribState(NvnCommandBufferObject* pCmd, s32 count, const NvnVertexAttribStateObject* pAttribs) {
    if (m_pDispatch && m_pDispatch->cmdBindVertexAttribs) {
        m_pDispatch->cmdBindVertexAttribs(ToVkCommandBuffer(pCmd), count, pAttribs);
    }
}

void VulkanCommandBufferBackend::BindVertexStreamState(NvnCommandBufferObject* pCmd, s32 count, const NvnVertexStreamStateObject* pStreams) {
    if (m_pDispatch && m_pDispatch->cmdBindVertexStreams) {
        m_pDispatch->cmdBindVertexStreams(ToVkCommandBuffer(pCmd), count, pStreams);
    }
}

void VulkanCommandBufferBackend::BindVertexBuffer(NvnCommandBufferObject* pCmd, s32 index, u64 address, usize size) {
    if (m_pDispatch && m_pDispatch->cmdBindVertexBuffer) {
        m_pDispatch->cmdBindVertexBuffer(ToVkCommandBuffer(pCmd), index, address, size);
    }
}

void VulkanCommandBufferBackend::BindUniformBuffer(NvnCommandBufferObject* pCmd, u32 stage, s32 slot, u64 address, usize size) {
    if (m_pDispatch && m_pDispatch->cmdBindUniformBuffer) {
        m_pDispatch->cmdBindUniformBuffer(ToVkCommandBuffer(pCmd), stage, slot, address, size);
    }
}

void VulkanCommandBufferBackend::BindStorageBuffer(NvnCommandBufferObject* pCmd, u32 stage, s32 slot, u64 address, usize size) {
    if (m_pDispatch && m_pDispatch->cmdBindStorageBuffer) {
        m_pDispatch->cmdBindStorageBuffer(ToVkCommandBuffer(pCmd), stage, slot, address, size);
    }
}

u64 VulkanCommandBufferBackend::GetTextureHandle(const Device* pDevice, u32 textureId, u32 samplerId) {
    if (m_pDispatch && m_pDispatch->getTextureHandle) {
        return m_pDispatch->getTextureHandle(ToVkDevice(pDevice), textureId, samplerId);
    }
    return 0;
}

void VulkanCommandBufferBackend::BindTexture(NvnCommandBufferObject* pCmd, u32 stage, s32 slot, u64 handle) {
    if (m_pDispatch && m_pDispatch->cmdBindTexture) {
        m_pDispatch->cmdBindTexture(ToVkCommandBuffer(pCmd), stage, slot, handle);
    }
}

void VulkanCommandBufferBackend::DrawArraysInstanced(NvnCommandBufferObject* pCmd, u32 topology, s32 firstVertex, s32 vertexCount, s32 instanceCount, s32 baseInstance) {
    if (m_pDispatch && m_pDispatch->cmdDraw) {
        m_pDispatch->cmdDraw(ToVkCommandBuffer(pCmd), topology, firstVertex, vertexCount, instanceCount,
                             baseInstance);
    }
}

void VulkanCommandBufferBackend::DrawElementsInstanced(NvnCommandBufferObject* pCmd, u32 topology, u32 indexType, u64 indexBufferAddress, s32 indexCount, s32 baseVertex, s32 instanceCount, s32 baseInstance) {
    if (m_pDispatch && m_pDispatch->cmdDrawIndexed) {
        m_pDispatch->cmdDrawIndexed(ToVkCommandBuffer(pCmd), topology, indexType, indexBufferAddress,
                                    indexCount, baseVertex, instanceCount, baseInstance);
    }
}

}  // namespace nn::gfx::vk
