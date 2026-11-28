#include "nn/vfx/vfx_TemporaryBuffer.h"

#include "nn/util/util_BitUtil.h"
#include "nn/util/util_Memory.h"

namespace nn::vfx {

u8* TemporaryBuffer::Map(s32 copy) const {
    auto* pMap = static_cast<u8*>(m_Buffer.Map());
    if (!pMap) return nullptr;
    return pMap + m_Stride * static_cast<u64>(static_cast<s64>(copy));
}

void TemporaryBuffer::Flush() const {
    m_Buffer.FlushMappedRange(0, static_cast<usize>(m_FlushSize));
}

void TemporaryBuffer::BindConstantBuffer(nn::gfx::CommandBuffer* pCmd, s32 slot, nn::gfx::ShaderStage stage,
                                         s32 copy) const {
    const nn::gfx::GpuAddress addr(m_BaseAddress.GetValue() + m_Stride * static_cast<u64>(static_cast<s64>(copy)),
                                   m_BaseAddress.GetExtra());
    pCmd->SetConstantBuffer(slot, stage, addr, static_cast<usize>(m_Size));
}

void TemporaryBuffer::BindStorageBuffer(nn::gfx::CommandBuffer* pCmd, s32 slot, nn::gfx::ShaderStage stage,
                                        s32 copy) const {
    const nn::gfx::GpuAddress addr(m_BaseAddress.GetValue() + m_Stride * static_cast<u64>(static_cast<s64>(copy)),
                                   m_BaseAddress.GetExtra());
    pCmd->SetUnorderedAccessBuffer(slot, stage, addr, static_cast<usize>(m_Size));
}

bool TemporaryBuffer::UploadBlock(nn::gfx::GpuAddress* pOutAddress, u64* pCursor, const void* pSrc, usize size,
                                  s32 slot, u64 alignment) const {
    const u64 offset = nn::util::AlignUp(*pCursor, static_cast<usize>(alignment));
    const u64 end = offset + size;
    if (end > m_Size) return false;

    u8* pMap = Map(slot);
    if (!pMap) return false;

    nn::util::CopyMemory(pMap + offset, pSrc, size);
    Flush();
    *pCursor = end;

    *pOutAddress = nn::gfx::GpuAddress(
        m_BaseAddress.GetValue() + m_Stride * static_cast<u64>(static_cast<s64>(slot)) + offset,
        m_BaseAddress.GetExtra());
    return true;
}

}  // namespace nn::vfx
