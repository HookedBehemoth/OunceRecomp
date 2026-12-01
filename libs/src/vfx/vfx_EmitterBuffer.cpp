#include "nn/vfx/vfx_EmitterBuffer.h"

namespace nn::vfx {

nn::gfx::GpuAddress EmitterBuffer::GetCopyAddress(s32 copy) const {
    const u64 offset = (copy > 0) ? (m_Stride * static_cast<u64>(static_cast<u32>(copy))) : 0u;
    return nn::gfx::GpuAddress(m_BaseAddress.GetValue() + offset, m_BaseAddress.GetExtra());
}

void EmitterBuffer::BindConstantBuffer(nn::gfx::CommandBuffer* pCmd, s32 slot, nn::gfx::ShaderStage stage,
                                       s32 copy) const {
    pCmd->SetConstantBuffer(slot, stage, GetCopyAddress(copy), static_cast<usize>(m_Size));
}

void EmitterBuffer::BindStorageBuffer(nn::gfx::CommandBuffer* pCmd, s32 slot, nn::gfx::ShaderStage stage,
                                      s32 copy) const {
    pCmd->SetUnorderedAccessBuffer(slot, stage, GetCopyAddress(copy), static_cast<usize>(m_Size));
}

void EmitterBuffer::BindSlots(nn::gfx::CommandBuffer* pCmd, const BufferSlots& slots, BufferKind kind,
                              s32 copy) const {
    if (kind == BufferKind_Storage) {
        if (slots.vertexSlot >= 0) BindStorageBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Vertex, copy);
        if (slots.fragmentSlot >= 0) BindStorageBuffer(pCmd, slots.fragmentSlot, nn::gfx::ShaderStage_Pixel, copy);
    } else if (kind == BufferKind_Uniform) {
        if (slots.vertexSlot >= 0) BindConstantBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Vertex, copy);
        if (slots.fragmentSlot >= 0) BindConstantBuffer(pCmd, slots.fragmentSlot, nn::gfx::ShaderStage_Pixel, copy);
    }
}

nn::gfx::GpuAddress EmitterBlock::GetCopyAddress(s32 copy) const {
    const u64 offset = (copy > 0) ? (m_Stride * static_cast<u64>(static_cast<u32>(copy))) : 0u;
    return nn::gfx::GpuAddress(m_BaseAddress.GetValue() + offset, m_BaseAddress.GetExtra());
}

void EmitterBlock::BindSlots(nn::gfx::CommandBuffer* pCmd, const BufferSlots& slots, s32 copy) const {
    if (slots.kind == BufferKind_Uniform) {
        if (slots.vertexSlot >= 0) {
            pCmd->SetConstantBuffer(slots.vertexSlot, nn::gfx::ShaderStage_Vertex, GetCopyAddress(copy), BlockSize);
        }
        if (slots.fragmentSlot >= 0) {
            pCmd->SetConstantBuffer(slots.fragmentSlot, nn::gfx::ShaderStage_Pixel, GetCopyAddress(copy), BlockSize);
        }
    } else if (slots.kind == BufferKind_Storage) {
        if (slots.vertexSlot >= 0) {
            pCmd->SetUnorderedAccessBuffer(slots.vertexSlot, nn::gfx::ShaderStage_Vertex, GetCopyAddress(copy),
                                           BlockSize);
        }
        if (slots.fragmentSlot >= 0) {
            pCmd->SetUnorderedAccessBuffer(slots.fragmentSlot, nn::gfx::ShaderStage_Pixel, GetCopyAddress(copy),
                                           BlockSize);
        }
    }
}

void EmitterBlock::BindComputeSlot(nn::gfx::CommandBuffer* pCmd, const BufferSlots& slots, s32 copy) const {
    if (slots.vertexSlot < 0) return;
    if (slots.kind == BufferKind_Uniform) {
        pCmd->SetConstantBuffer(slots.vertexSlot, nn::gfx::ShaderStage_Compute, GetCopyAddress(copy), BlockSize);
    } else if (slots.kind == BufferKind_Storage) {
        pCmd->SetUnorderedAccessBuffer(slots.vertexSlot, nn::gfx::ShaderStage_Compute, GetCopyAddress(copy),
                                       BlockSize);
    }
}

void BindRingBufferSlots(nn::gfx::CommandBuffer* pCmd, const TemporaryBuffer* pBuffer, const BufferSlots& slots,
                         s32 copy) {
    if (slots.kind == BufferKind_Storage) {
        if (slots.vertexSlot >= 0) pBuffer->BindStorageBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Vertex, copy);
        if (slots.fragmentSlot >= 0) pBuffer->BindStorageBuffer(pCmd, slots.fragmentSlot, nn::gfx::ShaderStage_Pixel, copy);
    } else if (slots.kind == BufferKind_Uniform) {
        if (slots.vertexSlot >= 0) pBuffer->BindConstantBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Vertex, copy);
        if (slots.fragmentSlot >= 0) pBuffer->BindConstantBuffer(pCmd, slots.fragmentSlot, nn::gfx::ShaderStage_Pixel, copy);
    }
}

}  // namespace nn::vfx
