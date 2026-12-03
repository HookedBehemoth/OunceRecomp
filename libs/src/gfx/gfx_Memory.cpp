// Buffers and memory pools: made, mapped and ended with NVN.
#include <algorithm>

#include "nn/gfx/gfx_NvnBackend.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"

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

struct NvnBuilder {
    alignas(8) u8 data[0x40] = {};
};

u32 GetInteger(const Device* pDevice, DeviceInfo info) {
    s32 value = 0;
    nvn::GetProcs().DeviceGetInteger(GetNvnDevice(pDevice), info, &value);
    return static_cast<u32>(value);
}

}  // namespace

u32 GetBufferAlignment(const Device* pDevice, u32 usage) {
    u32 alignment = 8;
    const auto require = [&](u32 value) { alignment = std::max(alignment, value); };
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

void Buffer::Init(const Device* pDevice, u64 size, void* pPool, s64 poolOffset) {
    const nvn::Procs& nvn = nvn::GetProcs();
    NvnBuilder builder;
    nvn.BufferBuilderSetDefaults(builder.data);
    nvn.BufferBuilderSetDevice(builder.data, GetNvnDevice(pDevice));
    nvn.BufferBuilderSetStorage(builder.data, pPool, poolOffset, size);
    m_pHandle = m_Buffer;
    nvn.BufferInitialize(m_pHandle, builder.data);
    const bool isCpuCached = (nvn.MemoryPoolGetFlags(pPool) & nvn::MemoryPoolFlags_CpuCached) != 0;
    m_Flags = static_cast<u8>((m_Flags & ~3u) | (isCpuCached ? Flag_CpuCached : 0));
    m_IsInitialized = 1;
}

void Buffer::Finalize() {
    nvn::GetProcs().BufferFinalize(m_pHandle);
    m_pHandle = nullptr;
    m_IsInitialized = 0;
}

u64 Buffer::GetGpuAddress() const {
    return nvn::GetProcs().BufferGetAddress(m_pHandle);
}

void MemoryPool::Init(const Device* pDevice, const MemoryPoolInfoData& info) {
    constexpr u32 NotNvnFlag = 0x10000;
    const nvn::Procs& nvn = nvn::GetProcs();
    m_pHandle = m_Pool;
    m_pMemory = info.pMemory;
    NvnBuilder builder;
    nvn.MemoryPoolBuilderSetDefaults(builder.data);
    nvn.MemoryPoolBuilderSetDevice(builder.data, GetNvnDevice(pDevice));
    nvn.MemoryPoolBuilderSetFlags(builder.data, info.flags & ~NotNvnFlag);
    nvn.MemoryPoolBuilderSetStorage(builder.data, info.pMemory, info.largeSize != 0 ? info.largeSize : info.size);
    nvn.MemoryPoolInitialize(m_pHandle, builder.data);
    m_Flags &= static_cast<u8>(~Flag_1);
    m_IsInitialized = 1;
}

void MemoryPool::Finalize() {
    nvn::GetProcs().MemoryPoolFinalize(m_pHandle);
    m_pMemory = nullptr;
    m_IsInitialized = 0;
}

}  // namespace nn::gfx
