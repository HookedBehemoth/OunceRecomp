#include <new>

#include "agl/agl_DrawContext.h"

namespace agl {

GPUMemBlockBase* CreateGPUMemBlock(const GPUMemBlockDesc& desc, s32 copies) {
    void* pMemory = detail::AllocHeapMemory(desc.pHeap, sizeof(GPUMemBlockBase), alignof(GPUMemBlockBase));
    auto* pBlock = new (pMemory) GPUMemBlockBase(desc.pHeap != nullptr ? desc.pHeap : detail::GetThreadHeap());
    AllocGPUMemBlock(*pBlock, desc, copies);
    pBlock->SetKind(static_cast<u16>(desc.kind));
    return pBlock;
}

void UniformBlock::AllocateMemory(sead::Heap* pHeap, s32 copies, s32 elements) {
    GPUMemBlockDesc desc;
    desc.size = GetAlignedSize() * static_cast<u32>(elements * copies);
    desc.pHeap = pHeap;
    desc.kind = GetMemoryKind();
    desc.pName = GetTypeName();
    desc.alignment = GetAlignment();
    const GPUMemBlockBase* pBlock = CreateGPUMemBlock(desc, 1);

    BlockBufferDesc buffer;
    buffer.pPool = pBlock->GetMemoryPool();
    if (buffer.pPool != nullptr) {
        buffer.offset = pBlock->GetMemoryPoolOffset();
        buffer.poolSerial = buffer.pPool->GetSerial();
    }
    buffer.pMemBlock = pBlock;
    m_LayoutFlags |= LayoutFlag_OwnsMemory;
    SetBuffer(buffer, copies, elements);
}

void UniformBlock::SetBuffer(const BlockBufferDesc& desc, s32 copies, s32 elements) {
    m_Copies = static_cast<u8>(copies);
    m_ElementCount = static_cast<u16>(elements);
    m_MemoryPoolOffset = desc.offset;
    m_PoolSerial = desc.poolSerial;
    m_pMemoryPool = desc.pPool;
    m_pMemBlock = desc.pMemBlock;
    if (m_pLayout != nullptr) m_BufferSize = GetAlignedSize() * static_cast<u32>(elements * copies);

    if (m_pMemoryPool != nullptr) {
        if (m_LayoutFlags & LayoutFlag_HasBuffer) detail::FinalizeBuffer(m_Buffer, BufferOwner::UniformBlock);
        detail::InitializeBuffer(m_Buffer, BufferOwner::UniformBlock, *m_pMemoryPool, m_MemoryPoolOffset, m_BufferSize);
        m_BaseAddress = detail::GetBufferAddress(m_Buffer);
        m_LayoutFlags |= LayoutFlag_HasBuffer;
    }
    SetCurrentCopy(0);
}

}  // namespace agl
