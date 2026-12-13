#include "agl/agl_UniformRing.h"
#include "sead/sead_Heap.h"

#include <cstring>

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_BitUtil.h"

namespace agl {

namespace {

constexpr u64 kPieceAlignment = 0x100;


}  // namespace

UniformRing& GetUniformRing() { return *static_cast<UniformRing*>(hr_pUniformRing); }

UniformRing::Piece UniformRing::TakePiece(u64 size) {
    const u64 ringSize = memory.GetSize();
    nn::os::AtomicRef<u32> cursor(offset);
    u32 begin = cursor.load(nn::os::MemoryOrder_Acquire);
    Piece piece{};
    do {
        piece = {begin, static_cast<u32>(nn::util::AlignUp<u64>(begin + size, kPieceAlignment)), 0};
        if (nn::util::AlignUp<u64>(begin + size, kPieceAlignment) > ringSize) piece = {0, static_cast<u32>(nn::util::AlignUp<u64>(size, kPieceAlignment)), static_cast<u32>(ringSize) - begin};
    } while (!cursor.compare_exchange_weak(begin, piece.end));
    return piece;
}

UniformRing::Block& UniformRing::TakeBlock() {
    nn::os::AtomicRef<u32> cursor(blockCursor);
    u32 index = cursor.load(nn::os::MemoryOrder_Acquire);
    u32 next = 0;
    do {
        next = blockCount != 0 ? (index + 1) % blockCount : index + 1;
    } while (!cursor.compare_exchange_weak(index, next));
    return pBlocks[index < blockCount ? index : 0u];
}

void UniformRing::Allocate(UniformBlock*& pBlock, const void* pData, u64 size) {
    pBlock = &GetUniformRing().Allocate(pData, size);
}

UniformBlock& UniformRing::Allocate(const void* pData, u64 size) {
    const Piece piece = TakePiece(size);
    Block& taken = TakeBlock();

    GPUMemAddress address;
    address.pPool = memory.GetMemoryPool();
    address.pBlock = &memory;
    address.offset = piece.begin;
    if (address.pPool != nullptr) {
        address.offset += memory.GetMemoryPoolOffset();
        address.poolSerial = address.pPool->GetSerial();
        if (pData != nullptr) {
            constexpr u64 kWordMask = sizeof(u32) - 1;   // (whole words)
            std::memcpy(static_cast<u8*>(address.pPool->GetCpuAddress()) + address.offset, pData, size & ~kWordMask);
        }
    }
    taken.block.PlaceInRing(address, piece.end - piece.begin);
    taken.begin = piece.begin;
    taken.end = piece.end;
    nn::os::AtomicRef<s32>(allocationCount).fetch_add(1);
    nn::os::AtomicRef<s32>(allocatedSize).fetch_add(static_cast<s32>(piece.end - piece.begin + piece.skipped));
    return taken.block;
}

void UniformBlock::PlaceInRing(const GPUMemAddress& address, u32 size) {
    m_pMemoryPool = address.pPool;
    m_pMemBlock = address.pBlock;
    m_Size = size;
    m_BufferSize = size;
    m_Copies = 1;
    m_MemoryPoolOffset = address.offset;
    m_PoolSerial = address.poolSerial;
    m_ElementCount = 1;
    if (m_pLayout != nullptr) m_BufferSize = GetAlignedSize();

    detail::MemoryPool* pPool = m_pMemoryPool;
    if (pPool != nullptr) {
        nn::os::AtomicRef<s32> buffers(GetRenderManager().bufferObjectCount);
        if ((m_LayoutFlags & LayoutFlag_HasBuffer) != 0) {
            nn::gfx::Buffer::Finalize(&m_Buffer);
            buffers.fetch_sub(1);
        }
        nn::gfx::GetResourceBackend().BufferInit(&m_Buffer, GetGraphicsDevice().pGfxDevice, pPool->GetNvnMemoryPool(),
                                                 static_cast<s64>(m_MemoryPoolOffset), m_BufferSize);
        buffers.fetch_add(1);
        m_BaseAddress = nn::gfx::Buffer::GetAddress(&m_Buffer);
        m_LayoutFlags |= LayoutFlag_HasBuffer;
    }
    m_Copies &= 0xf;
    m_pCpuAddress = GetElementAddress(0, 0);

    detail::FlushCpuCache(pPool, m_MemoryPoolOffset, m_Size);
}

void DynamicUniformBlock::Init(sead::Heap* pHeap) {
    GPUMemBlockDesc desc;
    desc.size = Size;
    desc.pHeap = pHeap;
    desc.alignment = Alignment;
    desc.kind = MemoryKind;
    desc.pName = engine::pDynamicUniformBlockName;
    // (the thread's heap asked again when the memory failed, its answer unused, as the game's check does)
    if (!memory.Allocate(desc, 1) && pHeap == nullptr) sead::GetCurrentHeap();
    memory.SetKind(static_cast<u16>(MemoryKind));
    detail::MemoryPool* pPool = memory.GetMemoryPool();
    NvnObjectStorage<NvnBufferBuilderObject, 0x100> builder = {};
    nn::gfx::GetResourceBackend().BufferBuilderFill(&builder.object, GetGraphicsDevice().pNvnDevice, pPool->GetNvnMemoryPool(),
                                                    static_cast<s64>(memory.GetMemoryPoolOffset()), memory.GetSize());
    GetRenderManager().InitializeBuffer(&buffer, &builder.object, RenderManager::ObjectKind_Buffer);
    address = nn::gfx::Buffer::GetAddress(&buffer);
}

}  // namespace agl
