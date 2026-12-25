// Buffers and memory pools: the renderer's (vk/vk_Buffer.h, vk/vk_MemoryPool.h).

#include "engine/engine_System.h"
#include "host/host_Log.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_Device.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/os/os_Atomic.h"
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

void Buffer::Init(const Device*, const BufferInfoData& info, const MemoryPool* pMemoryPool, s64 poolOffset) {
    vk::MemoryPool* pPool = pMemoryPool->GetHandle();
    m_pHandle = &m_Buffer;
    m_Buffer.Initialize(pPool, poolOffset, info.size);
    const bool isCpuCached =
        NN_UTIL_HAS_ANY(MemoryPool::GetFlags(pPool), nvn::MemoryPoolFlags::CpuCached);
    m_Flags = static_cast<u8>((m_Flags & ~3u) | (isCpuCached ? Flag_CpuCached : 0));
    m_IsInitialized = 1;
}

void Buffer::Finalize() {
    Finalize(m_pHandle);
    m_pHandle = nullptr;
    m_IsInitialized = 0;
}

u64 Buffer::GetGpuAddress() const { return GetAddress(m_pHandle); }

void Buffer::GetGpuAddress(GpuAddress* pOut) const { *pOut = GpuAddress(GetAddress(m_pHandle), 0); }

u32 Buffer::GetBufferAlignment(const Device* pDevice, const BufferInfoData& info) {
    return nn::gfx::GetBufferAlignment(pDevice, info.gpuAccessFlags);
}

void* Buffer::Map() const { return Map(m_pHandle); }

void Buffer::FlushMappedRange(isize offset, usize size) const {
    if (IsCpuCached()) m_pHandle->Flush(offset, size);
}

void Buffer::InvalidateMappedRange(isize offset, usize size) const {
    if (IsCpuCached()) m_pHandle->Invalidate(offset, size);
}

namespace {

/// Whether there is a pool to ask
bool IsThere(const vk::MemoryPool* pPool, const char* pWhat) {
    if (pPool != nullptr) return true;
    constexpr s32 kLogged = 4;
    static nn::os::Atomic<s32> s_Count{0};
    if (s_Count.fetch_add(1) < kLogged) host::Log("gfx: %s of no memory pool", pWhat);
    return false;
}

}  // namespace

// gfx_memory_pool_init
void MemoryPool::Init(const Device*, const MemoryPoolInfoData& info, const PoolMaker& maker) {
    constexpr u32 NotNvnFlag = 0x10000;
    m_pHandle = &m_Pool;
    m_pMemory = info.pMemory;
    m_Pool.Initialize(static_cast<u8*>(info.pMemory), info.largeSize != 0 ? info.largeSize : info.size,
                      static_cast<nvn::MemoryPoolFlags>(info.flags & ~NotNvnFlag), maker);
    m_Flags = m_Flags & ~MemoryPoolFlag::Attached;
    m_IsInitialized = 1;
}

// gfx_memory_pool_map
void* MemoryPool::Map() const {
    if (!IsThere(m_pHandle, "the CPU's address")) return nullptr;
    if (!m_pHandle->IsInitialized()) host::Fatal("gfx: the CPU's address of memory pool %p, which has ended", static_cast<const void*>(m_pHandle));
    if (m_pHandle->IsVirtual()) host::Fatal("gfx: the CPU's address of memory pool %p, which is virtual", static_cast<const void*>(m_pHandle));
    return m_pHandle->GetCpuAddress();
}

void MemoryPool::Finalize() {
    Finalize(m_pHandle);
    m_pMemory = nullptr;
    m_IsInitialized = 0;
}

// gfx_memory_pool_set_debug_label
void MemoryPool::SetDebugLabel(const Device*, const char*) {}   // (f_812be270 labels it for a debugger: the renderer names a pool by its maker)

void MemoryPool::Finalize(vk::MemoryPool* pPool) {
    if (IsThere(pPool, "the end")) pPool->Finalize();
}

nvn::MemoryPoolFlags MemoryPool::GetFlags(const vk::MemoryPool* pPool) {
    return IsThere(pPool, "the flags") ? pPool->GetFlags() : nvn::MemoryPoolFlags::None;
}

u64 MemoryPool::GetGpuAddress(const vk::MemoryPool* pPool) { return IsThere(pPool, "the GPU address") ? pPool->GetGpuAddress() : 0; }

void MemoryPool::FlushMappedRange(const vk::MemoryPool* pPool, s64 offset, u64 size) {
    if (IsThere(pPool, "a flush")) pPool->Flush(offset, size);
}

void MemoryPool::InvalidateMappedRange(const vk::MemoryPool* pPool, s64 offset, u64 size) {
    if (IsThere(pPool, "an invalidation")) pPool->Invalidate(offset, size);
}

// gfx_memory_pool_attach
void MemoryPool::Attach(vk::MemoryPool* pNativePool, void* pMemory) {
    m_pHandle = pNativePool;
    m_pMemory = pMemory;
    m_IsInitialized = 1;
    m_Flags = m_Flags | MemoryPoolFlag::Attached;
}

}  // namespace nn::gfx
