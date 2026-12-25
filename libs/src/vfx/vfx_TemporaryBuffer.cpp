#include "nn/vfx/vfx_TemporaryBuffer.h"

#include "nn/util/util_BitUtil.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/util/util_Memory.h"

namespace nn::vfx {

void TemporaryBuffer::Init(const nn::gfx::Device* pDevice, void* pMemoryPool, u32 poolType, s64 poolOffset, u64 size,
                           s32 copyCount, u32 usage) {
    m_pMemoryPool = pMemoryPool;
    m_PoolOffset = poolOffset;
    m_PoolType = poolType;
    m_CopyCount = static_cast<u8>(copyCount);
    m_Usage = usage;
    m_Size = size;
    m_Stride = nn::util::AlignUp(size, nn::gfx::GetBufferAlignment(pDevice, usage));
    m_FlushSize = m_Stride * static_cast<u64>(static_cast<s64>(copyCount));
    m_Buffer.Init(pDevice, {.size = static_cast<u32>(m_FlushSize)}, static_cast<const nn::gfx::MemoryPool*>(pMemoryPool), poolOffset);
    m_IsValid = m_Buffer.IsInitialized();
    m_BaseAddress = nn::gfx::GpuAddress(m_Buffer.GetGpuAddress(), 0);
}

void TemporaryBuffer::Finalize() {
    if (m_Buffer.IsInitialized()) m_Buffer.Finalize();
    m_IsValid = 0;
    m_CopyCount = 0;
    m_BaseAddress = {};
    m_Usage = 0;
    m_Size = 0;
    m_pMemoryPool = nullptr;
    m_PoolOffset = 0;
}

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

u64 CalcPoolMemorySize(const nn::gfx::Device* pDevice, u32 poolProperty, u64 size, s32 copyCount, u32 gpuAccess) {
    const u64 bufferSize =
        static_cast<u64>(CalcGpuBufferSize(pDevice, static_cast<s64>(size), copyCount, gpuAccess));
    const u64 granularity = nn::gfx::MemoryPool::GetPoolMemorySizeGranularity(pDevice, poolProperty);
    return nn::util::AlignUp(bufferSize, granularity);
}

// vfx_memory_pool_init
void CoreMemoryPool::Init(const nn::gfx::Device* pDevice, u32 poolProperty, u8* pMemory, u64 size, const char* pName) {
    info.flags = poolProperty;
    info.size = static_cast<u32>(size);
    info.pMemory = pMemory;
    info.largeSize = size;
    pool.Init(pDevice, info, {nn::gfx::PoolRole::Shared, "vfx_memory_pool_init"});
    pool.SetDebugLabel(pDevice, pName);
}

void CoreRingBuffer::Init(const nn::gfx::Device* pDevice, u32 poolProperty, void* pMemory, u64 memorySize, u64 size,
                          s32 copyCount, u32 gpuAccess, std::string_view name) {
    memory.Init(pDevice, poolProperty, static_cast<u8*>(pMemory), memorySize, name.data());
    buffer.Init(pDevice, &memory.pool, poolProperty, 0, size, copyCount, gpuAccess);
}

void CoreRingBuffer::Finalize(const nn::gfx::Device*) {
    if (!buffer.IsValid()) return;
    buffer.Finalize();
    memory.pool.Finalize();
}

}  // namespace nn::vfx
