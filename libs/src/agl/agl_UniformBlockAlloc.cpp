#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_GameLayer.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_Buffer.h"
#include "sead/sead_Heap.h"

namespace agl {

namespace {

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
    m_Flags = Flag::None;
}

GameGPUMemBlock* GameGPUMemBlock::New(void* pHeap) {
    constexpr s32 kObjectAlignment = 8;
    auto* pBlock = static_cast<GameGPUMemBlock*>(detail::AllocHeapMemory(pHeap, sizeof(GameGPUMemBlock), kObjectAlignment));
    pBlock->Construct(engine::pGpuMemBlockVirtuals, pHeap != nullptr ? pHeap : sead::GetCurrentHeap());
    return pBlock;
}

void GPUMemAddress::FlushCpuCache(u64) const {}        // (f_80c4e1d0 flushes the CPU's cache; the CPU and the GPU have one copy)
void GPUMemAddress::InvalidateCpuCache(u64) const {}   // (f_80c4df00 drops it: the same)

GPUMemAddress::GPUMemAddress(const GPUMemBlockBase& block) : pPool(block.GetMemoryPool()), pBlock(&block) {
    if (pPool == nullptr) return;
    offset = block.GetMemoryPoolOffset();
    poolSerial = pPool->GetSerial();
}

void AllocGPUMemBlockOfKind(GPUMemBlockBase& block, const GPUMemBlockDesc& desc, s32 copies) {
    block.Allocate(desc, copies);
    block.SetKind(static_cast<u16>(desc.kind));
}

GPUMemAddress NewGPUMemBlock(const GPUMemBlockDesc& desc) {
    GameGPUMemBlock& block = *GameGPUMemBlock::New(desc.pHeap);
    AllocGPUMemBlockOfKind(block, desc, 1);
    return GPUMemAddress(block);
}

GPUMemAddress NewTextureBlock(const GPUMemBlockDesc& desc) {
    GameGPUMemBlock& block = *GameGPUMemBlock::New(desc.pHeap);
    if (!block.Allocate(desc, 1)) {
        block.Delete();
        return GPUMemAddress();
    }
    // (a request of size 0 gets no pool: the block goes, its place still names it, as the game leaves it)
    const GPUMemAddress place(block);
    if (place.pPool == nullptr) block.Delete();
    return place;
}

void UniformBlock::AllocateMemory(sead::Heap* pHeap, s32 copies, s32 elements) {
    AllocateMemoryOfKind(AskMemoryKind(), pHeap, copies, elements);
}

void UniformBlock::AllocateMemoryOfKind(u32 kind, sead::Heap* pHeap, s32 copies, s32 elements) {
    GPUMemBlockDesc desc;
    const u32 elementSize = GetAlignedSize();
    desc.size = static_cast<u64>(static_cast<s64>(static_cast<s32>(elementSize + static_cast<u32>(elements * copies - 1) * elementSize)));
    desc.pHeap = pHeap;
    desc.alignment = AskAlignment();
    desc.kind = kind;
    desc.pName = AskTypeName();
    const GPUMemAddress memory = NewGPUMemBlock(desc);
    m_LayoutFlags |= LayoutFlag_OwnsMemory;
    SetBuffer(memory, copies, elements);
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
        GetRenderManager().FinalizeBuffer(&m_Buffer, RenderManager::ObjectKind_Buffer);
        m_LayoutFlags &= static_cast<u8>(~LayoutFlag_HasBuffer);
    }
    m_pCpuAddress = nullptr;
    m_Size = 0;
    m_BufferSize = 0;
    if ((m_LayoutFlags & LayoutFlag_OwnsLayout) != 0) {
        // (the members' table is given back with the size of one member, as the game sizes it)
        const UniformBlockMember* pMembers = m_pLayout->pMembers;
        if (pMembers != nullptr) {
            engine::heap_delete(const_cast<UniformBlockMember*>(pMembers), sizeof(UniformBlockMember));
            if (m_pLayout != nullptr) engine::heap_delete(const_cast<UniformBlockLayout*>(m_pLayout), sizeof(UniformBlockLayout));
        } else {
            engine::heap_delete(const_cast<UniformBlockLayout*>(m_pLayout), sizeof(UniformBlockLayout));
        }
        m_LayoutFlags &= static_cast<u8>(~LayoutFlag_OwnsLayout);
    }
    m_pLayout = nullptr;
    if ((m_LayoutFlags & LayoutFlag_OwnsMemory) != 0) {
        // (the place +0x20..+0x40 is a GPUMemAddress: its block ended and given back, its offset, pool and block
        // cleared, as agl::ReleaseGpuMemory does it inlined)
        if (m_pMemoryPool != nullptr) ReleaseGpuMemory(&m_MemoryPoolOffset);
        m_LayoutFlags &= static_cast<u8>(~LayoutFlag_OwnsMemory);
    }
}

void UniformBlock::MakeBuffer() {
    RenderManager& manager = GetRenderManager();
    if ((m_LayoutFlags & LayoutFlag_HasBuffer) != 0) manager.FinalizeBuffer(&m_Buffer, RenderManager::ObjectKind_Buffer);
    manager.InitializeBuffer(&m_Buffer, detail::GetNativePool(m_pMemoryPool, m_PoolSerial), static_cast<s64>(m_MemoryPoolOffset), m_BufferSize, RenderManager::ObjectKind_Buffer);
    m_BaseAddress = nn::gfx::Buffer::GetAddress(&m_Buffer);
    m_LayoutFlags |= LayoutFlag_HasBuffer;
}

void UniformBlock::BindStageOfGame(NvnCommandBufferObject* pNvnCommands, nn::gfx::ProgramStage stage, s32 slot, u64 address, u64 size) const {
    // (the game writes the command itself where g_84ca2dd8 is set, and the start check stops a game that sets it)
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    cmd.BindUniformBuffer(stage, slot, address, size);
}

void ShaderStorageBlock::BindStageOfGame(NvnCommandBufferObject* pNvnCommands, nn::gfx::ProgramStage stage, s32 slot, u64 address, u64 size) const {
    nn::gfx::CommandBuffer cmd(pNvnCommands);
    cmd.BindStorageBuffer(stage, slot, address, size);
}

void ShaderStorageBlock::RecordBarrier(DrawHolder& holder, const BarrierOption& option) const {
    if (IsGpuWritten()) nn::gfx::CommandBuffer(holder.pCommands).Barrier(GetBarrierBits(option));
}

void ShaderStorageBlock::RecordFlushForRead(DrawHolder& holder) const {
    const BarrierOption option{0, BarrierFlag_Indirect};
    CallBarrier(holder, option);
}

}  // namespace agl
