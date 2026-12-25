// Buffers and memory pools: made, mapped and ended through nn::gfx::ResourceBackend.

#include "engine/engine_System.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/util/util_MinMax.h"
#include "nvn/nvn_Enum.h"

namespace nn::gfx {
namespace {

u32 GetInteger(const Device* pDevice, DeviceInfo info) {
    return GetResourceBackend().GetDeviceInteger(pDevice, static_cast<u32>(info));
}

}  // namespace

u32 GetBufferAlignment(const Device* pDevice, u32 usage) {
    u32 alignment = 8;
    const auto require = [&](u32 value) { alignment = nn::util::Max(alignment, value); };
    const auto requireInfo = [&](DeviceInfo info) { require(GetInteger(pDevice, info)); };
    if (usage & BufferUsage_Constant) requireInfo(DeviceInfo::UniformBufferAlignment);
    if (usage & BufferUsage_Indirect) {
        requireInfo(DeviceInfo::IndirectDrawAlignment);
        requireInfo(DeviceInfo::IndirectDispatchAlignment);
    }
    if (usage & BufferUsage_Query) requireInfo(DeviceInfo::CounterAlignment);
    if (usage & BufferUsage_UnorderedAccess) require(0x20);
    if (usage & BufferUsage_TextureOrImage) require(0x200);
    if (usage & BufferUsage_ShaderCode) requireInfo(DeviceInfo::ShaderBufferAlignment);
    if (usage & BufferUsage_ConditionalRender) requireInfo(DeviceInfo::ConditionalRenderAlignment);
    if (usage & BufferUsage_TransformFeedback) {
        require(0x10);
        requireInfo(DeviceInfo::TransformFeedbackStrideAlignment);
        requireInfo(DeviceInfo::TransformFeedbackControlAlignment);
        requireInfo(DeviceInfo::TransformFeedbackAlignment);
    }
    return alignment;
}

void Buffer::Init(const Device* pDevice, const BufferInfoData& info, const MemoryPool* pMemoryPool, s64 poolOffset) {
    NvnMemoryPoolObject* pPool = pMemoryPool->GetHandle();
    m_pHandle = &m_Buffer;
    GetResourceBackend().BufferInit(m_pHandle, pDevice, pPool, poolOffset, info.size);
    const bool isCpuCached =
        NN_UTIL_HAS_ANY(GetResourceBackend().MemoryPoolGetFlags(pPool), nvn::MemoryPoolFlags::CpuCached);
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

// gfx_memory_pool_builder_set_info
void SetUpMemoryPoolBuilder(NvnMemoryPoolBuilderObject* pBuilder, const MemoryPoolInfoData& info) {
    constexpr u32 NotNvnFlag = 0x10000;
    ResourceBackend& gfx = GetResourceBackend();
    gfx.MemoryPoolBuilderSetDefaults(pBuilder);
    // (nn::gfx's pool properties are NVN's flags, less the one NVN has not)
    gfx.MemoryPoolBuilderSetFlags(pBuilder, static_cast<nvn::MemoryPoolFlags>(info.flags & ~NotNvnFlag));
    gfx.MemoryPoolBuilderSetStorage(pBuilder, info.pMemory, info.largeSize != 0 ? info.largeSize : info.size);
}

// gfx_memory_pool_init
void MemoryPool::Init(const Device* pDevice, const MemoryPoolInfoData& info) {
    // (in-place files' GPU sections: data the CPU loads and then only reads)
    engine::BeginPoolRole(engine::PoolRole::GpuInput, "gfx_memory_pool_init");
    NvnMemoryPoolBuilderObject builder = {};
    m_pHandle = &m_Pool;
    m_pMemory = info.pMemory;
    ResourceBackend& gfx = GetResourceBackend();
    gfx.MemoryPoolBuilderSetDevice(&builder, pDevice->pNvnDevice);
    SetUpMemoryPoolBuilder(&builder, info);
    // (the result not looked at, as the game does not)
    gfx.MemoryPoolInitialize(m_pHandle, &builder);
    m_Flags = m_Flags & ~MemoryPoolFlag::Attached;
    m_IsInitialized = 1;
    engine::EndPoolRole();
}

// gfx_memory_pool_map
void* MemoryPool::Map() const { return GetResourceBackend().MemoryPoolMap(m_pHandle); }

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
void MemoryPool::Attach(NvnMemoryPoolObject* pNvnPool, void* pMemory) {
    m_pHandle = pNvnPool;
    m_pMemory = pMemory;
    m_IsInitialized = 1;
    m_Flags = m_Flags | MemoryPoolFlag::Attached;
}

}  // namespace nn::gfx
