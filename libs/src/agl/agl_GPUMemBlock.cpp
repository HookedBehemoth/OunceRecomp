#include "agl/agl_GPUMemBlock.h"

#include "agl/agl_DrawHolder.h"
#include "agl/agl_GraphicsSettings.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Resource.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "sead/sead_Heap.h"
#include "nn/util/util_BitUtil.h"

#include <cstring>

namespace agl {

namespace detail {

namespace {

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
    const GraphicsSettings& settings = GetGraphicsSettings();
    constexpr u32 kGpuCaching = MemoryPoolProperty_GpuUncached | MemoryPoolProperty_GpuCached;
    // (GPU-uncached when every attribute is one the settings name)
    u32 flags = (settings.gpuUncachedAttributes & attributes) != 0 ? MemoryPoolProperty_CpuCached | MemoryPoolProperty_GpuUncached
                                                                  : MemoryPoolProperty_CpuCached | MemoryPoolProperty_GpuCached;
    if ((attributes & ~settings.gpuUncachedAttributes) != 0) flags = MemoryPoolProperty_CpuCached | MemoryPoolProperty_GpuCached;
    if ((settings.cpuUncachedAttributes & attributes) != 0) flags = (flags & kGpuCaching) | MemoryPoolProperty_CpuUncached;
    if ((attributes & nn::util::ToUnderlying(MemoryAttribute::Compressible)) != 0) {
        const u32 cpu = (GetRenderManager().barrierExtent & kCompressibleCpuCached) != 0 ? MemoryPoolProperty_CpuCached
                                                                                       : MemoryPoolProperty_CpuInvisible;
        flags = (flags & kGpuCaching) | cpu | MemoryPoolProperty_Compressible;
    }
    if ((attributes & nn::util::ToUnderlying(MemoryAttribute::CpuCached)) != 0) flags = (flags & 0xf8u) | MemoryPoolProperty_CpuCached;
    if ((attributes & nn::util::ToUnderlying(MemoryAttribute::Physical)) != 0) flags = kPhysicalPoolFlags;
    return flags;
}

void MemoryPool::Make(void* pStorage, u64 size, u32 builderFlags, u32 flags) {
    NvnObjectStorage<NvnMemoryPoolBuilderObject, 0x100> builder = {};
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    // (the low bits of agl's flag word are NVN's)
    gfx.MemoryPoolBuilderSet(&builder.object, GetGraphicsDevice().pNvnDevice,
                             static_cast<nn::gfx::NvnMemoryPoolFlags>(builderFlags), pStorage, size);
    // (the result not looked at, as the game does not)
    gfx.MemoryPoolInitialize(&m_NvnMemoryPool, &builder.object);
    m_pCpuAddress = gfx.MemoryPoolMap(&m_NvnMemoryPool);
    m_Flags = flags | nn::util::ToUnderlying(Flag::Initialized);
    m_Serial = __atomic_fetch_add(&s_pMemoryPoolHeapMgr->poolSerial, 1u, __ATOMIC_RELAXED);
}

// f_834be840
void MemoryPool::Initialize(void* pStorage, u64 size, const MemoryPoolRequest& request) {
    const u32 flags = static_cast<u32>(request.nvnFlags);
    Make(pStorage, size, flags & 0x0fffffffu, flags);
}

void MemoryPool::MakeVirtual(u64 size, u32 flags, MemoryPool* pPhysical, u32 storageClass) {
    constexpr u32 kKeptFlags = 0x1f8;            // the GPU's, compressible, physical
    NvnObjectStorage<NvnMemoryPoolBuilderObject, 0x100> builder = {};
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    gfx.MemoryPoolBuilderSet(&builder.object, GetGraphicsDevice().pNvnDevice,
                             static_cast<nn::gfx::NvnMemoryPoolFlags>(flags & kKeptFlags) |
                                 nn::gfx::NvnMemoryPoolFlags::Virtual | nn::gfx::NvnMemoryPoolFlags::CpuNoAccess, nullptr,
                             size);
    gfx.MemoryPoolInitialize(&m_NvnMemoryPool, &builder.object);
    m_Flags = flags | nn::util::ToUnderlying(Flag::Initialized);
    m_Serial = __atomic_fetch_add(&s_pMemoryPoolHeapMgr->poolSerial, 1u, __ATOMIC_RELAXED);
    // (an NVNmappingRequest: the physical pool and offset, the virtual offset, the size, the storage class; its last
    // four bytes not written)
    struct MappingRequest {
        void* pPhysicalPool;
        s64 physicalOffset;
        s64 virtualOffset;
        u64 size;
        u32 storageClass;
    } request;
    request.pPhysicalPool = pPhysical;
    request.physicalOffset = 0;
    request.virtualOffset = 0;
    request.size = size;
    request.storageClass = storageClass & 0xffffu;
    gfx.MemoryPoolMapVirtual(&m_NvnMemoryPool, 1, &request);
}

void MemoryPool::Finalize() {
    nn::gfx::GetResourceBackend().MemoryPoolFinalize(&m_NvnMemoryPool);
    m_Serial = 0;
    m_Flags &= ~nn::util::ToUnderlying(Flag::Initialized);
}

// ubo_heap_block_alloc
bool MemoryPoolHeapMgr::AllocBlock(GPUMemBlockBase& block, sead::Heap* pHeap, u64 size, s32 alignment, u32 attributes,
                                   u64 minPoolSize, const char* pName, MemoryPoolCreateFlag poolFlags) {
    const u64 poolSize = nn::util::AlignUp(size, kPoolPage);
    // (the alignment's magnitude rounded up to pages in 32 bits, its sign kept)
    const u32 magnitude = alignment < 0 ? 0u - static_cast<u32>(alignment) : static_cast<u32>(alignment);
    const u32 pageMagnitude = (magnitude + static_cast<u32>(kPoolPage) - 1) & 0x7ffff000u;
    const s32 poolAlignment = static_cast<s32>(alignment < 0 ? 0u - pageMagnitude : pageMagnitude);
    const Flag ownerFlags = flags;
    MemoryPoolRequest request;
    request.nvnFlags = MemoryPoolFlagsOf(attributes);
    request.unit = (attributes & kLargeUnitAttributes) != 0 ? kLargeUnit : kSmallUnit;
    request.shares = NN_UTIL_HAS_ANY(ownerFlags, Flag::Shares);
    if (!NN_UTIL_HAS_ANY(ownerFlags, Flag::OwnPools)) {
        MemoryPoolHeapGroup* pGroup = LockGroup(pHeap);
        const u64 poolMinimum = minPoolSize != 0 ? minPoolSize : this->minPoolSize;
        const MemoryPoolCreateFlag createFlags =
            (poolFlags & ~PoolFlagsOfMgr) | (static_cast<MemoryPoolCreateFlag>(static_cast<u32>(flags) >> PoolFlagsShift) & PoolFlagsOfMgr);
        engine::BeginPoolRole(engine::PoolRole::Heap, "gpu_pool_create");
        const u32 made = pGroup->CreateBlock(block, poolSize, poolAlignment, size, alignment, poolMinimum, request, pName,
                                             createFlags);
        engine::EndPoolRole();
        using engine::res::HeapHeader;
        if NN_UTIL_HAS_ANY(static_cast<const HeapHeader*>(pGroup->GetHeap())->flags, engine::res::HeapFlag::Locked) {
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

void MemoryPoolHeap::LinkBlock(GPUMemBlockBase& block) { m_Blocks.pushBack(&block); }

void MemoryPoolHeap::Make(MemoryPoolHeapGroup* pGroup, void* pStorage, u64 size, u64 blockSize,
                          const MemoryPoolRequest& request) {
    constexpr Flag kSizedFlags = Flag::SkipStorageCalls | Flag::HasRoom;
    m_pGroup = pGroup;
    m_pStorage = pStorage;
    m_MemoryPool.Reset();
    m_MemoryPool.SetHeap(this);
    m_GroupNode = {};
    m_RoomNode = {};
    m_pVirtuals = engine::pPoolHeapVirtuals;
    // (the node offset -1 until the class's own is set)
    m_Blocks.init(-1);
    m_Size = size;
    m_Flags = blockSize == 0 ? kSizedFlags | Flag::NoBlockSize : kSizedFlags;
    // (the game's empty name, which the caller's replaces before anything reads it, is not stored)
    m_MemoryPool.Initialize(pStorage, size, request);
    // (Flag::SkipStorageCalls is set: gpu_pool_storage_attach, an empty function, is not called)
}

// gpu_pool_heap_finalize
void MemoryPoolHeap::Finalize() {
    auto* pHeap = static_cast<sead::Heap*>(m_pGroup->GetHeap());
    if (static_cast<s32>(m_Blocks.count) > 0) {
        for (GPUMemBlockBase* pBlock : m_Blocks) pBlock->Reset();
        m_Blocks.clear();
    }
    if (m_MemoryPool.IsInitialized()) m_MemoryPool.Finalize();
    if (m_pStorage == nullptr) return;
    // (gpu_pool_storage_detach, an empty function, only without Flag::SkipStorageCalls)
    pHeap->Free(m_pStorage);
    m_pStorage = nullptr;
}

nn::os::MutexType* MemoryPoolHeapGroup::LockIfEnabled() {
    using engine::res::HeapHeader;
    if (!NN_UTIL_HAS_ANY(static_cast<const HeapHeader*>(m_pHeap)->flags, engine::res::HeapFlag::Locked)) return nullptr;
    nn::os::LockMutex(&m_Mutex);
    return &m_Mutex;
}

void MemoryPoolHeapGroup::TrackPeak() {
    u64 used = 0;
    for (MemoryPoolHeap* pPool : m_Pools) {
        const u64 poolSize = pPool->m_Size;
        used = poolSize + used - pPool->GetFreeSize();
    }
    m_PeakUsed = used > m_PeakUsed ? used : m_PeakUsed;
}

// gpu_pool_create
u32 MemoryPoolHeapGroup::CreateBlock(GPUMemBlockBase& block, u64 poolSize, s32 poolAlignment, u64 size, s32 alignment,
                                     u64 minPoolSize, const MemoryPoolRequest& request, const char* pName, MemoryPoolCreateFlag flags) {
    // (the blocks' node in a GPUMemBlockBase)
    constexpr s32 kBlockNodeOffset = 0x20;
    constexpr u32 kFlagsCompared = 0x7fffffffu;
    // (a pool's block count is at most its least size in 64-byte blocks)
    constexpr u32 kMinimumBlockShift = 6;
    const u32 alignmentMagnitude = alignment < 0 ? 0u - static_cast<u32>(alignment) : static_cast<u32>(alignment);
    nn::os::MutexType* pLocked = LockIfEnabled();
    const bool shares = (m_SharesPools & 1) != 0 && request.shares && !NN_UTIL_HAS_ANY(flags, MemoryPoolCreateFlag::Private);
    if (shares && !m_PoolsWithRoom.empty()) {
        // the fullest pool of the request's flags the block fits in (the ranged class's functions inlined by the game)
        u64 fewestUnits = ~u64{0};
        MemoryPoolHeap* pBest = nullptr;
        for (MemoryPoolHeap* pPool : m_PoolsWithRoom) {
            if (((static_cast<u32>(request.nvnFlags) ^ pPool->m_MemoryPool.GetFlags()) & kFlagsCompared) != 0) continue;
            if (!pPool->CanAlloc(size, alignmentMagnitude)) continue;
            if (pPool->GetFreeUnits() >= fewestUnits) continue;
            fewestUnits = pPool->GetFreeUnits();
            pBest = pPool;
        }
        if (pBest != nullptr) {
            block.SetUp(pBest->Alloc(size, alignmentMagnitude), size, &pBest->m_MemoryPool);
            if (!NN_UTIL_HAS_ANY(pBest->m_Flags, MemoryPoolHeapFlag::HasRoom)) m_PoolsWithRoom.erase(pBest);
            if (NN_UTIL_HAS_ANY(flags, MemoryPoolCreateFlag::TrackPeak)) TrackPeak();
            if (pLocked != nullptr) nn::os::UnlockMutex(pLocked);
            return 1;
        }
    }

    auto* pHeap = static_cast<sead::Heap*>(m_pHeap);
    const u64 pageMinimum = nn::util::AlignUp(minPoolSize, kPoolPage);
    const u64 storageSize = poolSize > pageMinimum ? poolSize : pageMinimum;
    void* pStorage = pHeap->TryAlloc(storageSize, poolAlignment);
    if (pStorage == nullptr) {
        if (pLocked != nullptr) nn::os::UnlockMutex(pLocked);
        return 0;
    }
    u64 blockCount = 1;
    if (request.shares) {
        const u64 unit = size < request.unit ? size : request.unit;
        blockCount = (unit != 0 ? (storageSize - size) / unit : 0) + 1;
    }
    const u64 blockLimit = minPoolSize >> kMinimumBlockShift;
    if (!(blockCount < blockLimit)) blockCount = blockLimit;

    MemoryPoolHeap* pPool;
    if (blockCount == 1) {
        pPool = static_cast<MemoryPoolHeap*>(pHeap->TryAlloc(sizeof(MemoryPoolHeap), 8));
        if (pPool == nullptr) {
            pHeap->Free(pStorage);
            if (pLocked != nullptr) nn::os::UnlockMutex(pLocked);
            return 0;
        }
        pPool->Make(this, pStorage, storageSize, size, request);
        pPool->m_Blocks.offset = kBlockNodeOffset;
    } else if (!pHeap->IsFreeable()) {
        auto* pFixed = static_cast<MemoryPoolHeapFixed*>(pHeap->TryAlloc(sizeof(MemoryPoolHeapFixed), 8));
        if (pFixed == nullptr) {
            pHeap->Free(pStorage);
            if (pLocked != nullptr) nn::os::UnlockMutex(pLocked);
            return 0;
        }
        pFixed->Make(this, pStorage, storageSize, size, request);
        pFixed->m_Used = 0;
        pFixed->m_AllocCount = 0;
        pFixed->m_Blocks.offset = kBlockNodeOffset;
        pFixed->m_pVirtuals = engine::pPoolHeapFixedVirtuals;
        pPool = pFixed;
    } else {
        const u64 recordBytes = blockCount * PoolRangeHeap::RecordSize;
        auto* pRanged = static_cast<MemoryPoolHeapRanged*>(
            pHeap->TryAlloc(recordBytes + sizeof(MemoryPoolHeapRanged) + PoolRangeHeap::HeaderSize, 8));
        if (pRanged == nullptr) {
            pHeap->Free(pStorage);
            if (pLocked != nullptr) nn::os::UnlockMutex(pLocked);
            return 0;
        }
        pRanged->Make(this, pStorage, storageSize, size, request);
        pRanged->m_MaxAllocatable = 0;
        pRanged->m_FreeUnits = 0;
        pRanged->m_Blocks.offset = kBlockNodeOffset;
        pRanged->m_pVirtuals = engine::pPoolHeapRangedVirtuals;
        pRanged->m_Alignment = -1;
        const char* pRangeName = engine::pPoolRangeHeapName;
        void* pPlace = pRanged + 1;
        ConstructPoolRangeHeap(&pRangeName, pPlace, recordBytes + PoolRangeHeap::HeaderSize, PoolRangeHeap::Start,
                               storageSize, false, m_pHeap);
        auto* pRanges = static_cast<PoolRangeHeap*>(pPlace);
        pRanged->m_pRanges = pRanges;
        constexpr s32 kFirstAlignment = 8;
        pRanged->m_Alignment = kFirstAlignment;
        const u32 maxAllocatable = static_cast<u32>(pRanges->GetMaxAllocatableSize(kFirstAlignment));
        pRanged->m_MaxAllocatable = maxAllocatable;
        const u32 records = pRanges->GetRecordCount();
        pRanged->m_FreeUnits = records != 0 ? maxAllocatable / records : 0;
        pPool = pRanged;
    }
    if (!shares) pPool->m_Flags = pPool->m_Flags | MemoryPoolHeapFlag::NotShared;
    pPool->m_pName = pName;
    block.SetUp(pPool->Alloc(size, alignmentMagnitude), size, &pPool->m_MemoryPool);
    // (the group's lock taken again for its lists)
    nn::os::MutexType* pListLock = LockIfEnabled();
    m_Pools.pushBack(pPool);
    if (NN_UTIL_HAS_ANY(pPool->m_Flags, MemoryPoolHeapFlag::HasRoom)) m_PoolsWithRoom.pushBack(pPool);
    if (pListLock != nullptr) nn::os::UnlockMutex(pListLock);
    if (NN_UTIL_HAS_ANY(flags, MemoryPoolCreateFlag::TrackPeak)) TrackPeak();
    if (pLocked != nullptr) nn::os::UnlockMutex(pLocked);
    return 1;
}

}  // namespace detail

// f_834bbc80
void GPUMemBlockBase::SetUp(void* pMemory, u64 size, detail::MemoryPool* pMemoryPool) {
    m_Size = size;
    m_pMemory = pMemory;
    m_pMemoryPool = pMemoryPool;
    if (pMemoryPool == nullptr) return;
    m_Flags = m_Flags | Flag::HasPool;
    const detail::MemoryPoolHeap* pOwner = pMemoryPool->GetHeap();
    const s64 offset = pOwner != nullptr ? static_cast<u8*>(pMemory) - static_cast<const u8*>(pOwner->GetStorage()) : 0;
    nn::gfx::GetResourceBackend().MemoryPoolFlushMappedRange(pMemoryPool->GetNvnMemoryPool(), offset, size);
    // (the heap read again from the block's pool, as the game reads it)
    detail::MemoryPoolHeap* pHeap = m_pMemoryPool->GetHeap();
    if (pHeap != nullptr) pHeap->LinkBlock(*this);
}

// gpu_mem_block_clear
void GPUMemBlockBase::Reset() {
    FreeOwnPool();
    Clear();
}

// dta_virtual_pool_create
void GPUMemBlockBase::CreateVirtualPool(u64 size, void* pHeap, u32 attributes, const GPUMemAddress& physical,
                                        u32 storageClass) {
    if (size == 0) return;
    m_Size = size;
    m_pMemory = physical.pBlock->GetMemory();
    auto* pPool = static_cast<detail::MemoryPool*>(detail::AllocHeapMemory(pHeap, sizeof(detail::MemoryPool), 8));
    pPool->Reset();
    m_pMemoryPool = pPool;
    const u32 flags = detail::MemoryPoolFlagsOf(attributes);
    engine::BeginPoolRole(engine::PoolRole::Images, "dta_virtual_pool_create");
    pPool->MakeVirtual(size, flags, physical.pBlock->GetMemoryPool(), storageClass);
    engine::EndPoolRole();
    m_Flags = m_Flags | Flag::OwnsPool;
}

// agl_res_memory_pool_create
void ResourceHeapMemory::CreatePool() {
    constexpr u32 kPoolAttributes = nn::util::ToUnderlying(detail::MemoryAttribute::CpuCached);
    if (NN_UTIL_HAS_ANY(flags, Flag::PoolMade)) return;
    std::memset(poolPlace, 0, sizeof(poolPlace));
    // (never bound: the host reads it alone)
    engine::BeginPoolRole(engine::PoolRole::Host, "agl_res_memory_pool_create");
    block.CreateOwnPool(size, reinterpret_cast<void*>(start), poolPlace, kPoolAttributes);
    engine::EndPoolRole();
    // the nn::gfx view of the agl pool (agl_memory_pool_bind_context, inlined)
    if (gfxPool.IsInitialized()) gfxPool.ClearInitialized();
    detail::MemoryPool* pPool = block.GetMemoryPool();
    void* pBase = pPool != nullptr && pPool->GetHeap() != nullptr ? pPool->GetHeap()->GetStorage() : block.GetMemory();
    gfxPool.Attach(pPool->GetNvnMemoryPool(), pBase);
    // (bit 1 of the flags: the block's Flag::HasPool, inverted)
    flags = static_cast<Flag>((((nn::util::ToUnderlying(block.GetFlags()) >> 2) & nn::util::ToUnderlying(Flag::NoPool)) | (nn::util::ToUnderlying(flags) & ~nn::util::ToUnderlying(Flag::NoPool))) ^ nn::util::ToUnderlying(Flag::NoPool));
    // (its answer dropped)
    nn::gfx::GetResourceBackend().MemoryPoolGetBufferAddress(block.GetMemoryPool()->GetNvnMemoryPool());
    flags = flags | Flag::PoolMade;
}

void GPUMemBlockBase::DeleteOwnPool() {
    detail::MemoryPool* pPool = m_pMemoryPool;
    if (pPool->IsInitialized()) {
        pPool->Finalize();
        // (the pool read again from the block)
        pPool = m_pMemoryPool;
        if (pPool == nullptr) return;
    }
    DeleteObject(pPool, sizeof(detail::MemoryPool));
}

// f_80f6cbb0
void GPUMemBlockBase::FreeOwnPool() {
    if (!NN_UTIL_HAS_ANY(m_Flags, Flag::OwnsPool)) return;
    DeleteOwnPool();
    m_pMemoryPool = nullptr;
    m_Flags = m_Flags & ~Flag::OwnsPool;
}

// ubo_object_block_alloc
bool GPUMemBlockBase::Allocate(const GPUMemBlockDesc& desc, s64 copies) {
    FreeOwnPool();
    Clear();
    if (desc.size == 0) return true;
    auto* pHeap = desc.pHeap != nullptr ? static_cast<sead::Heap*>(desc.pHeap) : sead::GetCurrentHeap();
    const detail::MemoryPoolCreateFlag poolFlags =
        static_cast<detail::MemoryPoolCreateFlag>(static_cast<u32>(desc.poolFlags) & nn::util::ToUnderlying(detail::MemoryPoolCreateFlag::Private));
    if (!detail::s_pMemoryPoolHeapMgr->AllocBlock(*this, pHeap, desc.size * static_cast<u64>(copies),
                                                  static_cast<s32>(desc.alignment), desc.kind,
                                                  desc.minPoolSize, desc.pName, poolFlags)) {
        return false;
    }
    m_Kind = static_cast<u16>(desc.kind);
    return true;
}

// gpu_mem_block_free
void GPUMemBlockBase::Free() {
    if (NN_UTIL_HAS_ANY(m_Flags, Flag::MemoryNotOwned)) {
        Reset();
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
        if (!NN_UTIL_HAS_ANY(m_Flags, Flag::PoolInPlace | Flag::OwnsPool) && m_pMemory != nullptr) DeleteObject(m_pMemory, 1);
    }
    FreeOwnPool();
    Clear();
}

// gfx_memory_pool_finalize_b
void GPUMemBlockBase::Release() {
    if (m_pMemory != nullptr || m_pListNext != nullptr || m_pListPrev != nullptr) Free();
}

// agl_memory_pool_destruct, gpu_mem_block_destruct, occlusion_query_memory_destruct
void GPUMemBlockBase::Destruct() {
    *reinterpret_cast<const void**>(this) = engine::pGPUMemBlockVirtuals;
    Release();
    FreeOwnPool();
}

// gpu_mem_block_delete
void GameGPUMemBlock::Delete() {
    *reinterpret_cast<const void**>(this) = engine::pGPUMemBlockVirtuals;
    Release();
    if (NN_UTIL_HAS_ANY(GetFlags(), Flag::OwnsPool)) DeleteOwnPool();
    DeleteObject(this, sizeof(GPUMemBlockBase));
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
    m_Flags = m_Flags & ~(Flag::PoolInPlace | Flag::MemoryNotOwned | Flag::HasPool);
    if (size != 0) {
        m_pMemory = pMemory;
        m_Size = size;
        // (the pool object at the place's next multiple of 8)
        auto* pPool = reinterpret_cast<detail::MemoryPool*>(nn::util::AlignUp(reinterpret_cast<uintptr_t>(pPoolPlace), 8));
        pPool->Reset();
        m_pMemoryPool = pPool;
        const u32 flags = detail::MemoryPoolFlagsOf(attributes);
        pPool->Make(m_pMemory, size, flags, flags);
        m_Flags = m_Flags | Flag::PoolInPlace | Flag::HasPool;
    }
    engine::EndPoolRole();
}

}  // namespace agl
