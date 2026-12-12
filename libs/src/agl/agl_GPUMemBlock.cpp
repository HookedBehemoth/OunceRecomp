#include "agl/agl_GPUMemBlock.h"

#include "agl/agl_DrawHolder.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Resource.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "sead/sead_Heap.h"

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

/// The attributes whose blocks a heap pool counts in units of 0x400 bytes, the others' in 0x100
constexpr u32 kLargeUnitAttributes = 0x8d;
constexpr u64 kSmallUnit = 0x100;
constexpr u64 kLargeUnit = 0x400;

/// A heap block's pool is sized and aligned in whole pages
constexpr u64 kPoolPage = 0x1000;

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

// ubo_heap_block_alloc
bool MemoryPoolHeapMgr::AllocBlock(GPUMemBlockBase& block, sead::Heap* pHeap, u64 size, s32 alignment, u32 attributes,
                                   void* pUnk18, const char* pName, u32 poolFlags) {
    const u64 poolSize = (size + kPoolPage - 1) & ~(kPoolPage - 1);
    // (the alignment's magnitude rounded up to pages in 32 bits, its sign kept)
    const u32 magnitude = alignment < 0 ? 0u - static_cast<u32>(alignment) : static_cast<u32>(alignment);
    const u32 pageMagnitude = (magnitude + static_cast<u32>(kPoolPage) - 1) & 0x7ffff000u;
    const s32 poolAlignment = static_cast<s32>(alignment < 0 ? 0u - pageMagnitude : pageMagnitude);
    const u8 ownerFlags = flags;
    MemoryPoolRequest request;
    request.nvnFlags = MemoryPoolFlagsOf(attributes);
    request.unit = (attributes & kLargeUnitAttributes) != 0 ? kLargeUnit : kSmallUnit;
    request.shares = (ownerFlags & Flag_Shares) != 0;
    if ((ownerFlags & Flag_OwnPools) == 0) {
        MemoryPoolHeapGroup* pGroup = LockGroup(pHeap);
        void* pOwner = pUnk18 != nullptr ? pUnk18 : pUnk38;
        const u32 createFlags = (poolFlags & ~PoolFlagsOfMgr) | ((static_cast<u32>(flags) >> PoolFlagsShift) & PoolFlagsOfMgr);
        engine::BeginPoolRole(engine::PoolRole::Heap, "gpu_pool_create");
        const u32 made = pGroup->CreateBlock(block, poolSize, poolAlignment, size, alignment, pOwner, request, pName,
                                             createFlags);
        engine::EndPoolRole();
        using engine::res::HeapHeader;
        if ((static_cast<const HeapHeader*>(pGroup->GetHeap())->flags & HeapHeader::Flag_Locked) != 0) {
            nn::os::UnlockMutex(pGroup->GetMutex());
        }
        return (made & 1) != 0;
    }
    // (the pool object right after the block's memory, in the same allocation)
    void* pMemory = pHeap->TryAlloc(poolSize | sizeof(MemoryPool), poolAlignment);
    if (pMemory == nullptr) return false;
    auto* pPool = reinterpret_cast<MemoryPool*>(static_cast<u8*>(pMemory) + poolSize);
    pPool->Reset();
    engine::BeginPoolRole(engine::PoolRole::Heap, "ubo_heap_block_alloc block");
    pPool->Initialize(pMemory, poolSize, request);
    engine::EndPoolRole();
    block.SetUp(pMemory, size, pPool);
    return true;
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

// ubo_object_block_alloc
bool GPUMemBlockBase::Allocate(const GPUMemBlockDesc& desc, s64 copies) {
    FreeOwnPool();
    Clear();
    if (desc.size == 0) return true;
    auto* pHeap = desc.pHeap != nullptr ? static_cast<sead::Heap*>(desc.pHeap) : sead::GetCurrentHeap();
    const u32 poolFlags = static_cast<u32>(desc.unk28) & 1u;
    if (!detail::s_pMemoryPoolHeapMgr->AllocBlock(*this, pHeap, desc.size * static_cast<u64>(copies),
                                                  static_cast<s32>(desc.alignment), desc.kind,
                                                  reinterpret_cast<void*>(desc.unk18), desc.pName, poolFlags)) {
        return false;
    }
    m_Kind = static_cast<u16>(desc.kind);
    return true;
}

// gpu_mem_block_free
void GPUMemBlockBase::Free() {
    if ((m_Flags & Flag_4) != 0) {
        FreeOwnPool();
        Clear();
        return;
    }
    if (m_pMemory == nullptr) return;
    detail::MemoryPool* pPool = m_pMemoryPool;
    if (pPool != nullptr && pPool->GetHeap() != nullptr) {
        detail::MemoryPoolHeapGroup* pGroup = pPool->GetHeap()->GetGroup();
        detail::MemoryPoolHeapMgr* pMgr = detail::s_pMemoryPoolHeapMgr;
        if ((pGroup->FreeBlock(*this) & 1) != 0) pMgr->RemoveEmptyGroup(pGroup->GetHeap());
    } else {
        // (a block with memory and no pool is not expected: the game reads the null pool's flags here)
        if (pPool->IsInitialized()) pPool->Finalize();
        if ((m_Flags & (Flag_PoolInPlace | Flag_OwnsPool)) == 0 && m_pMemory != nullptr) DeleteObject(m_pMemory, 1);
    }
    FreeOwnPool();
    Clear();
}

// gfx_memory_pool_finalize_b
void GPUMemBlockBase::Release() {
    if (m_pMemory != nullptr || m_pListNext != nullptr || m_pListPrev != nullptr) Free();
}

// agl_memory_pool_destruct
void GPUMemBlockBase::Destruct() {
    *reinterpret_cast<const void**>(this) = engine::pGPUMemBlockVirtuals;
    Release();
    FreeOwnPool();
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
