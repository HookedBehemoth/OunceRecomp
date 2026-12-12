// Buffers and memory pools: made, mapped and ended through nn::gfx::ResourceBackend.

#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/util/util_MinMax.h"
#include "nvn/nvn_Enum.h"

namespace nn::gfx {
namespace {

// NVN's questions to a device
enum DeviceInfo : u32 {
    DeviceInfo_UniformBufferAlignment = 4,
    DeviceInfo_IndirectDrawAlignment = 10,
    DeviceInfo_CounterAlignment = 13,
    DeviceInfo_QueryAlignment = 0x35,
    DeviceInfo_ConditionalRenderAlignment = 0x6f,
    DeviceInfo_TransformFeedbackAlignment = 0x71,
    DeviceInfo_TransformFeedbackControlAlignment = 0x72,
    DeviceInfo_TransformFeedbackStrideAlignment = 0x73,
    DeviceInfo_ShaderBufferAlignment = 0x7c,
};

u32 GetInteger(const Device* pDevice, DeviceInfo info) {
    return GetResourceBackend().GetDeviceInteger(pDevice, info);
}

}  // namespace

u32 GetBufferAlignment(const Device* pDevice, u32 usage) {
    u32 alignment = 8;
    const auto require = [&](u32 value) { alignment = nn::util::Max(alignment, value); };
    const auto requireInfo = [&](DeviceInfo info) { require(GetInteger(pDevice, info)); };
    if (usage & BufferUsage_Constant) requireInfo(DeviceInfo_UniformBufferAlignment);
    if (usage & BufferUsage_Query) {
        requireInfo(DeviceInfo_CounterAlignment);
        requireInfo(DeviceInfo_QueryAlignment);
    }
    if (usage & BufferUsage_Indirect) requireInfo(DeviceInfo_IndirectDrawAlignment);
    if (usage & BufferUsage_UnorderedAccess) require(0x20);
    if (usage & BufferUsage_TextureOrImage) require(0x200);
    if (usage & BufferUsage_ShaderCode) requireInfo(DeviceInfo_ShaderBufferAlignment);
    if (usage & BufferUsage_ConditionalRender) requireInfo(DeviceInfo_ConditionalRenderAlignment);
    if (usage & BufferUsage_TransformFeedback) {
        require(0x10);
        requireInfo(DeviceInfo_TransformFeedbackStrideAlignment);
        requireInfo(DeviceInfo_TransformFeedbackControlAlignment);
        requireInfo(DeviceInfo_TransformFeedbackAlignment);
    }
    return alignment;
}

void Buffer::Init(const Device* pDevice, const BufferInfoData& info, const MemoryPool* pMemoryPool, s64 poolOffset) {
    void* pPool = pMemoryPool->GetHandle();
    m_pHandle = m_Buffer;
    GetResourceBackend().BufferInit(m_pHandle, pDevice, pPool, poolOffset, info.size);
    const bool isCpuCached = (GetResourceBackend().MemoryPoolGetFlags(pPool) & nvn::MemoryPoolFlags_CpuCached) != 0;
    m_Flags = static_cast<u8>((m_Flags & ~3u) | (isCpuCached ? Flag_CpuCached : 0));
    m_IsInitialized = 1;
}

void Buffer::Finalize() {
    GetResourceBackend().BufferFinalize(m_pHandle);
    m_pHandle = nullptr;
    m_IsInitialized = 0;
}

u64 Buffer::GetGpuAddress() const { return GetResourceBackend().BufferGetAddress(m_pHandle); }

void Buffer::GetGpuAddress(GpuAddress* pOut) const { *pOut = GpuAddress(GetResourceBackend().BufferGetAddress(m_pHandle), 0); }

u32 Buffer::GetBufferAlignment(const Device* pDevice, const BufferInfoData& info) {
    return nn::gfx::GetBufferAlignment(pDevice, info.gpuAccessFlags);
}

void* Buffer::Map() const { return GetResourceBackend().BufferMap(m_pHandle); }

void Buffer::FlushMappedRange(isize offset, usize size) const {
    if (IsCpuCached()) GetResourceBackend().BufferFlushMappedRange(m_pHandle, offset, size);
}

void Buffer::InvalidateMappedRange(isize offset, usize size) const {
    if (IsCpuCached()) GetResourceBackend().BufferInvalidateMappedRange(m_pHandle, offset, size);
}

void MemoryPool::Init(const Device* pDevice, const MemoryPoolInfoData& info) {
    constexpr u32 NotNvnFlag = 0x10000;
    m_pHandle = m_Pool;
    m_pMemory = info.pMemory;
    GetResourceBackend().MemoryPoolInit(m_pHandle, pDevice, info.flags & ~NotNvnFlag, info.pMemory,
                                        info.largeSize != 0 ? info.largeSize : info.size);
    m_Flags &= static_cast<u8>(~Flag_Attached);
    m_IsInitialized = 1;
}

void MemoryPool::Finalize() {
    GetResourceBackend().MemoryPoolFinalize(m_pHandle);
    m_pMemory = nullptr;
    m_IsInitialized = 0;
}

// gfx_memory_pool_set_debug_label
void MemoryPool::SetDebugLabel(const Device* /*pDevice*/, const char* pLabel) {
    GetResourceBackend().MemoryPoolSetDebugLabel(m_pHandle, pLabel);
}

// gfx_memory_pool_attach
void MemoryPool::Attach(void* pNvnPool, void* pMemory) {
    m_pHandle = pNvnPool;
    m_pMemory = pMemory;
    m_IsInitialized = 1;
    m_Flags |= Flag_Attached;
}

}  // namespace nn::gfx
