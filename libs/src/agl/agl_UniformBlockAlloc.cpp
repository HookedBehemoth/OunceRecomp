#include <new>

#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_GameLayer.h"
#include "agl/agl_TextureData.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "sead/sead_Heap.h"

namespace agl {

namespace {

struct NvnBufferBuilder {
    alignas(8) u8 data[0x100] = {};
};

}  // namespace

void* detail::AllocHeapMemory(void* pHeap, u64 size, s32 alignment) {
    if (sead::s_pHeapMgr == nullptr) return sead::AlignedAlloc(alignment, size);
    sead::Heap* pAllocHeap = pHeap != nullptr ? static_cast<sead::Heap*>(pHeap) : sead::GetCurrentHeap();
    return pAllocHeap != nullptr ? pAllocHeap->TryAlloc(size, alignment) : nullptr;
}

void GPUMemBlockBase::Construct(const void* pVirtuals, void* pHeap) {
    *reinterpret_cast<const void**>(this) = pVirtuals;
    m_pMemory = nullptr;
    m_pMemoryPool = nullptr;
    m_pHeap = pHeap;
    m_pListNext = nullptr;
    m_pListPrev = nullptr;
    m_Size = 0;
    m_Kind = 0;
    m_Flags = 0;
}

GPUMemBlockBase* CreateGPUMemBlock(const GPUMemBlockDesc& desc, s32 copies) {
    void* pMemory = detail::AllocHeapMemory(desc.pHeap, sizeof(GPUMemBlockBase), alignof(GPUMemBlockBase));
    auto* pBlock = new (pMemory) GPUMemBlockBase(desc.pHeap != nullptr ? desc.pHeap : sead::GetCurrentHeap());
    AllocGPUMemBlock(*pBlock, desc, copies);
    pBlock->SetKind(static_cast<u16>(desc.kind));
    return pBlock;
}

GPUMemAddress NewGPUMemBlock(const GPUMemBlockDesc& desc) {
    const GPUMemBlockBase* pBlock = CreateGPUMemBlock(desc, 1);
    GPUMemAddress address;
    address.pPool = pBlock->GetMemoryPool();
    if (address.pPool != nullptr) {
        address.offset = pBlock->GetMemoryPoolOffset();
        address.poolSerial = address.pPool->GetSerial();
    }
    address.pBlock = pBlock;
    return address;
}

void UniformBlock::SetBuffer(const GPUMemAddress& desc, s32 copies, s32 elements) {
    m_Copies = static_cast<u8>(copies);
    m_ElementCount = static_cast<u16>(elements);
    m_MemoryPoolOffset = desc.offset;
    m_PoolSerial = desc.poolSerial;
    m_pMemoryPool = desc.pPool;
    m_pMemBlock = desc.pBlock;
    // (the last element added to the ones before it, as the game sums them)
    if (m_pLayout != nullptr) {
        const u32 elementSize = GetAlignedSize();
        m_BufferSize = GetAlignedSize() + elementSize * static_cast<u32>(elements * copies - 1);
    }
    if (m_pMemoryPool != nullptr) MakeBuffer();
    SetCurrentCopy(0);
}

void ShaderStorageBlock::SetStorage(const GPUMemAddress& address, u32 size) {
    m_Size = size;
    m_BufferSize = size;
    m_Copies = 1;
    m_ElementCount = 1;
    m_MemoryPoolOffset = address.offset;
    m_PoolSerial = address.poolSerial;
    m_pMemoryPool = address.pPool;
    m_pMemBlock = address.pBlock;
    if (m_pLayout != nullptr) m_BufferSize = GetAlignedSize();
    if (m_pMemoryPool != nullptr) MakeBuffer();
    SetCurrentCopy(0);
}

void UniformBlock::Finalize() {
    if ((m_LayoutFlags & LayoutFlag_HasBuffer) != 0) {
        GetRenderManager().FinalizeBuffer(m_Buffer, RenderManager::ObjectKind_Buffer);
        m_LayoutFlags &= static_cast<u8>(~LayoutFlag_HasBuffer);
    }
    m_pCpuAddress = nullptr;
    m_Size = 0;
    m_BufferSize = 0;
    if ((m_LayoutFlags & LayoutFlag_OwnsLayout) != 0) {
        // (the members' table is given back with the size of one member, as the game sizes it)
        const UniformBlockMember* pMembers = m_pLayout->pMembers;
        if (pMembers != nullptr) {
            DeleteObject(const_cast<UniformBlockMember*>(pMembers), sizeof(UniformBlockMember));
            if (m_pLayout != nullptr) DeleteObject(const_cast<UniformBlockLayout*>(m_pLayout), sizeof(UniformBlockLayout));
        } else {
            DeleteObject(const_cast<UniformBlockLayout*>(m_pLayout), sizeof(UniformBlockLayout));
        }
        m_LayoutFlags &= static_cast<u8>(~LayoutFlag_OwnsLayout);
    }
    m_pLayout = nullptr;
    if ((m_LayoutFlags & LayoutFlag_OwnsMemory) != 0) {
        // (the place +0x20..+0x40 is a GPUMemAddress: its block ended and given back, its offset, pool and block
        // cleared, as gpu_memory_release does it inlined)
        if (m_pMemoryPool != nullptr) ReleaseGpuMemory(&m_MemoryPoolOffset);
        m_LayoutFlags &= static_cast<u8>(~LayoutFlag_OwnsMemory);
    }
}

void UniformBlock::MakeBuffer() {
    RenderManager& manager = GetRenderManager();
    if ((m_LayoutFlags & LayoutFlag_HasBuffer) != 0) manager.FinalizeBuffer(m_Buffer, RenderManager::ObjectKind_Buffer);
    NvnBufferBuilder builder;
    nn::gfx::GetResourceBackend().BufferBuilderFill(builder.data, GetGraphicsDevice().pNvnDevice, m_pMemoryPool,
                                                    static_cast<s64>(m_MemoryPoolOffset), m_BufferSize);
    manager.InitializeBuffer(m_Buffer, builder.data, RenderManager::ObjectKind_Buffer);
    m_BaseAddress = nn::gfx::Buffer::GetAddress(m_Buffer);
    m_LayoutFlags |= LayoutFlag_HasBuffer;
}

void UniformBlock::BindStageOfGame(void* pNvnCommands, u32 nvnStage, s32 slot, u64 address, u64 size) const {
    static_cast<u8*>(pNvnCommands)[0x10] = 1;
    // (the game writes the command itself where g_84ca2dd8 is set, and the start check stops a game that sets it)
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    cmd.GetBackend()->BindUniformBuffer(pNvnCommands, nvnStage, slot, address, size);
}

void ShaderStorageBlock::BindStageOfGame(void* pNvnCommands, u32 nvnStage, s32 slot, u64 address, u64 size) const {
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    cmd.GetBackend()->BindStorageBuffer(pNvnCommands, nvnStage, slot, address, size);
}

void ShaderStorageBlock::RecordBarrier(DrawHolder& holder, const BarrierOption& option) const {
    if (IsGpuWritten()) nn::gfx::CommandBuffer(holder.pCommands).Barrier(GetBarrierBits(option));
}

void ShaderStorageBlock::RecordFlushForRead(DrawHolder& holder) const {
    const BarrierOption option{0, BarrierFlag_Indirect};
    CallBarrier(holder, option);
}

}  // namespace agl
