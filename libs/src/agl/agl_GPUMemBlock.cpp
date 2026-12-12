#include "agl/agl_GPUMemBlock.h"

#include "agl/agl_DrawHolder.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_ResourceBackend.h"

extern "C" void* hr_pRecordOptions;

namespace agl {

namespace detail {

namespace {

/// The graphics settings (hr_pRecordOptions): which block attributes take a pool the GPU does not cache,
/// and which one the CPU does not cache
struct PoolSettings {
    u8 reserved0[0xc];
    u32 cpuUncachedAttributes;   // +0x0c
    u32 gpuUncachedAttributes;   // +0x10
};

/// The render manager's +0xc95 bit 5: a compressible pool is CPU-cached, else the CPU has no access
constexpr u8 kCompressibleCpuCached = 1u << 5;

constexpr u32 kPhysicalPoolFlags = 0x18c;   // physical, compressible, no GPU access, CPU-cached

}  // namespace

u32 MemoryPoolFlagsOf(u32 attributes) {
    using namespace nn::gfx;
    const auto& settings = *static_cast<const PoolSettings*>(hr_pRecordOptions);
    constexpr u32 kGpuCaching = MemoryPoolProperty_GpuUncached | MemoryPoolProperty_GpuCached;
    // (GPU-uncached when every attribute is one the settings name)
    u32 flags = (settings.gpuUncachedAttributes & attributes) != 0 ? MemoryPoolProperty_CpuCached | MemoryPoolProperty_GpuUncached
                                                                  : MemoryPoolProperty_CpuCached | MemoryPoolProperty_GpuCached;
    if ((attributes & ~settings.gpuUncachedAttributes) != 0) flags = MemoryPoolProperty_CpuCached | MemoryPoolProperty_GpuCached;
    if ((settings.cpuUncachedAttributes & attributes) != 0) flags = (flags & kGpuCaching) | MemoryPoolProperty_CpuUncached;
    if ((attributes & MemoryAttribute_Compressible) != 0) {
        const u32 cpu = (GetRenderManager().barrierExtent & kCompressibleCpuCached) != 0 ? MemoryPoolProperty_CpuCached
                                                                                       : MemoryPoolProperty_CpuInvisible;
        flags = (flags & kGpuCaching) | cpu | MemoryPoolProperty_Compressible;
    }
    if ((attributes & MemoryAttribute_CpuCached) != 0) flags = (flags & 0xf8u) | MemoryPoolProperty_CpuCached;
    if ((attributes & MemoryAttribute_Physical) != 0) flags = kPhysicalPoolFlags;
    return flags;
}

void MemoryPool::Make(void* pStorage, u64 size, u32 builderFlags, u32 flags) {
    alignas(8) u8 builder[0x100] = {};   // (an NVNmemoryPoolBuilder)
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    gfx.MemoryPoolBuilderSet(builder, GetGraphicsDevice().pNvnDevice, builderFlags, pStorage, size);
    // (the result not looked at, as the game does not)
    gfx.MemoryPoolInitialize(m_NvnMemoryPool, builder);
    m_pCpuAddress = gfx.MemoryPoolMap(m_NvnMemoryPool);
    m_Flags = flags | Flag_Initialized;
    m_Serial = __atomic_fetch_add(&s_pMemoryPoolHeapMgr->poolSerial, 1u, __ATOMIC_RELAXED);
}

// f_834be840
void MemoryPool::Initialize(void* pStorage, u64 size, const MemoryPoolRequest& request) {
    const u32 flags = static_cast<u32>(request.nvnFlags);
    Make(pStorage, size, flags & 0x0fffffffu, flags);
}

void MemoryPool::Finalize() {
    nn::gfx::GetResourceBackend().MemoryPoolFinalize(m_NvnMemoryPool);
    m_Serial = 0;
    m_Flags &= ~Flag_Initialized;
}

void MemoryPoolHeap::LinkBlock(GPUMemBlockBase& block) {
    // (the node in the block at the list's node offset, at the list's head)
    auto* pNode = reinterpret_cast<void**>(reinterpret_cast<u8*>(&block) + static_cast<s32>(m_BlockNodeOffset));
    void** pNext = static_cast<void**>(m_pBlockListHead);
    m_pBlockListHead = pNode;
    pNode[0] = pNext;
    pNode[1] = &m_pBlockListHead;
    if (pNext != nullptr) pNext[1] = pNode;
    m_BlockCount++;
}

}  // namespace detail

// f_834bbc80
void GPUMemBlockBase::SetUp(void* pMemory, u64 size, detail::MemoryPool* pMemoryPool) {
    m_Size = size;
    m_pMemory = pMemory;
    m_pMemoryPool = pMemoryPool;
    if (pMemoryPool == nullptr) return;
    m_Flags |= Flag_HasPool;
    const detail::MemoryPoolHeap* pOwner = pMemoryPool->GetHeap();
    const s64 offset = pOwner != nullptr ? static_cast<u8*>(pMemory) - static_cast<const u8*>(pOwner->GetStorage()) : 0;
    nn::gfx::GetResourceBackend().MemoryPoolFlushMappedRange(pMemoryPool->GetNvnMemoryPool(), offset, size);
    // (the heap read again from the block's pool, as the game reads it)
    detail::MemoryPoolHeap* pHeap = m_pMemoryPool->GetHeap();
    if (pHeap != nullptr) pHeap->LinkBlock(*this);
}

// f_80f6cbb0
void GPUMemBlockBase::FreeOwnPool() {
    if ((m_Flags & Flag_OwnsPool) == 0) return;
    detail::MemoryPool* pPool = m_pMemoryPool;
    if (pPool->IsInitialized()) {
        pPool->Finalize();
        pPool = m_pMemoryPool;
        if (pPool != nullptr) DeleteObject(pPool, sizeof(detail::MemoryPool));
    } else {
        DeleteObject(pPool, sizeof(detail::MemoryPool));
    }
    m_pMemoryPool = nullptr;
    m_Flags &= static_cast<u8>(~Flag_OwnsPool);
}

// agl_memory_pool_create
void GPUMemBlockBase::CreateOwnPool(u64 size, void* pMemory, void* pPoolPlace, u32 attributes) {
    // (agl's pools are both the CPU's and the GPU's, unless the caller's role says otherwise)
    engine::BeginPoolRole(engine::PoolRole::Shared, "agl_memory_pool_create");
    FreeOwnPool();
    m_Size = 0;
    m_pMemory = nullptr;
    m_pMemoryPool = nullptr;
    m_Kind = 0;
    m_Flags &= static_cast<u8>(~(Flag_PoolInPlace | Flag_4 | Flag_HasPool));
    if (size != 0) {
        m_pMemory = pMemory;
        m_Size = size;
        // (the pool object at the place's next multiple of 8)
        auto* pPool = reinterpret_cast<detail::MemoryPool*>((reinterpret_cast<uintptr_t>(pPoolPlace) + 7) & ~uintptr_t(7));
        pPool->Reset();
        m_pMemoryPool = pPool;
        const u32 flags = detail::MemoryPoolFlagsOf(attributes);
        pPool->Make(m_pMemory, size, flags, flags);
        m_Flags |= Flag_PoolInPlace | Flag_HasPool;
    }
    engine::EndPoolRole();
}

}  // namespace agl
