#include "agl/agl_GPUMemBlock.h"

#include "agl/agl_DrawHolder.h"
#include "agl/agl_GraphicsSettings.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Resource.h"
#include "engine/engine_System.h"
#include "host/host_Log.h"
#include "nn/gfx/gfx_Enum.h"
#include "sead/sead_Heap.h"
#include "nn/util/util_BitUtil.h"

#include <cstring>

namespace agl {

namespace detail {

namespace {

/// The render manager's +0xc95 bit 5: a compressible pool is CPU-cached, else the CPU has no access

constexpr u32 kPhysicalPoolFlags = 0x18c;   // physical, compressible, no GPU access, CPU-cached

/// The attributes whose blocks a heap pool counts in units of 0x400 bytes, the others' in 0x100
constexpr u32 kLargeUnitAttributes = 0x8d;
constexpr u64 kSmallUnit = 0x100;
constexpr u64 kLargeUnit = 0x400;

/// A heap block's pool is sized and aligned in whole pages
constexpr u64 kPoolPage = 0x1000;

/// What a heap's pool is for, by what its block asked
nn::gfx::PoolRole HeapRoleOf(const MemoryPoolRequest& request) {
    return (request.nvnFlags & nn::util::ToUnderlying(MemoryPool::Flag::CpuStepped)) != 0 ? nn::gfx::PoolRole::HeapCpuStepped : nn::gfx::PoolRole::Heap;
}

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
        const u32 cpu = NN_UTIL_HAS_ANY(GetRenderManager().memoryFlags, ManagerMemoryFlag::CompressibleCpuCached) ? MemoryPoolProperty_CpuCached
                                                                                       : MemoryPoolProperty_CpuInvisible;
        flags = (flags & kGpuCaching) | cpu | MemoryPoolProperty_Compressible;
    }
    if ((attributes & nn::util::ToUnderlying(MemoryAttribute::CpuCached)) != 0) flags = (flags & 0xf8u) | MemoryPoolProperty_CpuCached;
    if ((attributes & nn::util::ToUnderlying(MemoryAttribute::Physical)) != 0) flags = kPhysicalPoolFlags;
    return flags;
}

void MemoryPool::Make(void* pStorage, u64 size, u32 builderFlags, u32 flags, const nn::gfx::PoolMaker& maker) {
    // (the low bits of agl's flag word are NVN's)
    m_NativePool.Initialize(static_cast<u8*>(pStorage), size, static_cast<nn::gfx::NvnMemoryPoolFlags>(builderFlags), maker);
    m_pCpuAddress = m_NativePool.GetCpuAddress();
    m_Flags = flags | nn::util::ToUnderlying(Flag::Initialized);
    m_Serial = __atomic_fetch_add(&s_pMemoryPoolHeapMgr->poolSerial, 1u, __ATOMIC_RELAXED);
}

// agl_memory_pool_init
void MemoryPool::Initialize(void* pStorage, u64 size, const MemoryPoolRequest& request, const nn::gfx::PoolMaker& maker) {
    const u32 flags = static_cast<u32>(request.nvnFlags);
    Make(pStorage, size, flags & 0x0fffffffu, flags, maker);
}

void MemoryPool::MakeVirtual(u64 size, u32 flags) {
    constexpr u32 kKeptFlags = 0x1f8;            // the GPU's, compressible, physical
    m_NativePool.InitializeVirtual(size, static_cast<nn::gfx::NvnMemoryPoolFlags>(flags & kKeptFlags) | nn::gfx::NvnMemoryPoolFlags::CpuNoAccess,
                                      {nn::gfx::PoolRole::Images, "agl::GPUMemBlockBase::CreateVirtualPool"});
    m_Flags = flags | nn::util::ToUnderlying(Flag::Initialized);
    m_Serial = __atomic_fetch_add(&s_pMemoryPoolHeapMgr->poolSerial, 1u, __ATOMIC_RELAXED);
}

vk::MemoryPool* GetNativePool(MemoryPool* pPool, u32 poolSerial) {
    if (pPool == nullptr) return nullptr;
    if (pPool->GetSerial() != poolSerial) {
        host::Fatal("agl: a place in memory pool %p of serial %u, which has ended; the object's serial is %u now", static_cast<void*>(pPool), poolSerial,
                    pPool->GetSerial());
    }
    return pPool->GetNativePool();
}

void MemoryPool::Finalize() {
    m_NativePool.Finalize();
    m_Serial = 0;
    m_Flags &= ~nn::util::ToUnderlying(Flag::Initialized);
}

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
    // (ours: such blocks get pools of their own, since the word is compared whole when a block looks for a pool with room)
    if ((attributes & nn::util::ToUnderlying(MemoryAttribute::CpuStepped)) != 0) request.nvnFlags |= nn::util::ToUnderlying(MemoryPool::Flag::CpuStepped);
    request.unit = (attributes & kLargeUnitAttributes) != 0 ? kLargeUnit : kSmallUnit;
    request.shares = NN_UTIL_HAS_ANY(ownerFlags, Flag::Shares);
    if (!NN_UTIL_HAS_ANY(ownerFlags, Flag::OwnPools)) {
        MemoryPoolHeapGroup* pGroup = LockGroup(pHeap);
        const u64 poolMinimum = minPoolSize != 0 ? minPoolSize : this->minPoolSize;
        const MemoryPoolCreateFlag createFlags =
            (poolFlags & ~PoolFlagsOfMgr) | (static_cast<MemoryPoolCreateFlag>(static_cast<u32>(flags) >> PoolFlagsShift) & PoolFlagsOfMgr);
        const u32 made = pGroup->CreateBlock(block, poolSize, poolAlignment, size, alignment, poolMinimum, request, pName,
                                             createFlags);
        pGroup->UnlockIfEnabled();
        return (made & 1) != 0;
    }
    // (the pool object right after the block's memory, in the same allocation)
    void* pMemory = pHeap->TryAlloc(poolSize | sizeof(MemoryPool), poolAlignment);
    if (pMemory == nullptr) return false;
    auto* pPool = reinterpret_cast<MemoryPool*>(static_cast<u8*>(pMemory) + poolSize);
    pPool->Reset();
    pPool->Initialize(pMemory, poolSize, request, {HeapRoleOf(request), "agl::detail::MemoryPoolHeapMgr::AllocBlock block"});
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
    m_MemoryPool.Initialize(pStorage, size, request, {HeapRoleOf(request), "agl::detail::MemoryPoolHeapGroup::CreateBlock"});
    // (Flag::SkipStorageCalls is set: gpu_pool_storage_attach, an empty function, is not called)
}

void MemoryPoolHeap::Finalize() {
    sead::Heap* pHeap = m_pGroup->GetHeap();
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

s32 MemoryPoolHeapMgr::FindGroup(const sead::Heap* pHeap) const {
    s32 first = 0;
    s32 end = groups.size();
    while (first < end) {
        const s32 middle = (first + end) / 2;
        const sead::Heap* const pFound = groups[middle]->GetHeap();
        if (pFound == pHeap) return middle;
        if (pFound < pHeap) {
            first = middle + 1;
        } else {
            end = middle;
        }
    }
    return -1;
}

void MemoryPoolHeapMgr::EraseGroup(s32 index) {
    const s32 after = groups.mPtrNum - (index + 1);
    if (after > 0) std::memmove(&groups.mPtrs[index], &groups.mPtrs[index + 1], static_cast<usize>(after) * sizeof(*groups.mPtrs));
    --groups.mPtrNum;
}

// agl::detail::MemoryPoolHeapMgr::LockGroup (it ends a log filter's text first, with a log flag that nothing sets)
MemoryPoolHeapGroup* MemoryPoolHeapMgr::LockGroup(sead::Heap* pHeap) {
    nn::os::LockMutex(&mutex);
    const s32 index = FindGroup(pHeap);
    MemoryPoolHeapGroup* pGroup = index >= 0 ? groups[index] : nullptr;
    if (pGroup == nullptr) {
        // (as the game, without a look at whether it got memory)
        pGroup = static_cast<MemoryPoolHeapGroup*>(AllocHeapMemory(pHeap, sizeof(MemoryPoolHeapGroup), 8));
        pGroup->Construct(pHeap);
        if (groups.pushBack(pGroup)) {
            // to its place: the others are in order
            for (s32 i = groups.size() - 1; i > 0 && groups[i]->GetHeap() < groups[i - 1]->GetHeap(); --i) {
                MemoryPoolHeapGroup* const pLater = groups[i - 1];
                groups[i - 1] = groups[i];
                groups[i] = pLater;
            }
        }
        pGroup->SetListed(true);
    }
    pGroup->LockIfEnabled();
    nn::os::UnlockMutex(&mutex);
    return pGroup;
}

bool MemoryPoolHeapMgr::RemoveEmptyGroup(sead::Heap* pHeap) {
    nn::os::LockMutex(&mutex);
    const s32 index = FindGroup(pHeap);
    MemoryPoolHeapGroup* pGroup = index >= 0 ? groups[index] : nullptr;
    bool isRemoved = false;
    if (pGroup != nullptr) {
        pGroup->LockIfEnabled();
        if (pGroup->IsEmpty()) {
            // (its mutex ends locked, as the game has it: who else asks for the group waits at the owner's)
            EraseGroup(index);
            pGroup->SetListed(false);
            pGroup->Destruct();
            pHeap->Free(pGroup);
            isRemoved = true;
        } else {
            pGroup->UnlockIfEnabled();
        }
    }
    nn::os::UnlockMutex(&mutex);
    return isRemoved;
}

// f_834bd600
void MemoryPoolHeapMgr::RemoveGroup(const MemoryPoolHeapGroup& group) {
    nn::os::LockMutex(&mutex);
    const s32 index = FindGroup(group.GetHeap());
    if (index >= 0) EraseGroup(index);
    nn::os::UnlockMutex(&mutex);
}

void MemoryPoolHeapGroup::Construct(sead::Heap* pHeap) {
    std::memset(static_cast<void*>(this), 0, sizeof(*this));
    sead::ConstructDisposer(reinterpret_cast<sead::IDisposer*>(this), pHeap, sead::DisposerNullHeap::HoldingHeap);
    m_pVirtuals = engine::pPoolHeapGroupVirtuals;
    m_Flags = Flag::SharesPools;
    m_Pools.init(NN_OFFSETOF(MemoryPoolHeap, m_GroupNode));
    m_PoolsWithRoom.init(NN_OFFSETOF(MemoryPoolHeap, m_RoomNode));
    nn::os::InitializeMutex(&m_Mutex, true, 0);
}

void MemoryPoolHeapGroup::Destruct() {
    m_pVirtuals = engine::pPoolHeapGroupVirtuals;
    while (MemoryPoolHeap* pPool = m_Pools.popBack()) {
        pPool->Finalize();
        pPool->Destruct();
    }
    if (NN_UTIL_HAS_ANY(m_Flags, Flag::Listed)) s_pMemoryPoolHeapMgr->RemoveGroup(*this);
    nn::os::FinalizeMutex(&m_Mutex);
    DestroyDisposer(this);
}

bool MemoryPoolHeapGroup::FreeBlock(GPUMemBlockBase& block) {
    MemoryPoolHeap* pPool = block.GetMemoryPool() != nullptr ? block.GetMemoryPool()->GetHeap() : nullptr;
    nn::os::MutexType* pLocked = LockIfEnabled();
    bool isGroupEmpty = false;
    if (pPool->FreeBlock(block)) {
        m_Pools.erase(pPool);
        if (pPool->m_RoomNode.isLinked()) m_PoolsWithRoom.erase(pPool);
        pPool->Finalize();
        pPool->Destruct();
        m_pHeap->Free(pPool);
        isGroupEmpty = m_Pools.empty();
    } else if (NN_UTIL_HAS_ANY(pPool->m_Flags, MemoryPoolHeapFlag::HasRoom) && !pPool->m_RoomNode.isLinked()) {
        m_PoolsWithRoom.pushBack(pPool);
    }
    if (pLocked != nullptr) nn::os::UnlockMutex(pLocked);
    return isGroupEmpty;
}

void MemoryPoolHeapGroup::UnlockIfEnabled() {
    using engine::res::HeapHeader;
    if (NN_UTIL_HAS_ANY(reinterpret_cast<const HeapHeader*>(m_pHeap)->flags, engine::res::HeapFlag::Locked)) nn::os::UnlockMutex(&m_Mutex);
}

nn::os::MutexType* MemoryPoolHeapGroup::LockIfEnabled() {
    using engine::res::HeapHeader;
    if (!NN_UTIL_HAS_ANY(reinterpret_cast<const HeapHeader*>(m_pHeap)->flags, engine::res::HeapFlag::Locked)) return nullptr;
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

u32 MemoryPoolHeapGroup::CreateBlock(GPUMemBlockBase& block, u64 poolSize, s32 poolAlignment, u64 size, s32 alignment,
                                     u64 minPoolSize, const MemoryPoolRequest& request, const char* pName, MemoryPoolCreateFlag flags) {
    // (the blocks' node in a GPUMemBlockBase)
    constexpr s32 kBlockNodeOffset = 0x20;
    constexpr u32 kFlagsCompared = 0x7fffffffu;
    // (a pool's block count is at most its least size in 64-byte blocks)
    constexpr u32 kMinimumBlockShift = 6;
    const u32 alignmentMagnitude = alignment < 0 ? 0u - static_cast<u32>(alignment) : static_cast<u32>(alignment);
    nn::os::MutexType* pLocked = LockIfEnabled();
    const bool shares = NN_UTIL_HAS_ANY(m_Flags, Flag::SharesPools) && request.shares && !NN_UTIL_HAS_ANY(flags, MemoryPoolCreateFlag::Private);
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

    sead::Heap* pHeap = m_pHeap;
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
    detail::MemoryPoolHeap* pHeap = m_pMemoryPool->GetHeap();
    if (pHeap != nullptr) pHeap->LinkBlock(*this);
}

void GPUMemBlockBase::Reset() {
    FreeOwnPool();
    Clear();
}

void GPUMemBlockBase::CreateVirtualPool(u64 size, void* pHeap, u32 attributes, const GPUMemAddress& physical,
                                        u32 /*storageClass*/) {
    if (size == 0) return;
    m_Size = size;
    m_pMemory = physical.pBlock->GetMemory();
    auto* pPool = static_cast<detail::MemoryPool*>(detail::AllocHeapMemory(pHeap, sizeof(detail::MemoryPool), 8));
    pPool->Reset();
    m_pMemoryPool = pPool;
    const u32 flags = detail::MemoryPoolFlagsOf(attributes);
    // (the game maps the physical pool's start into it, in the storage class: nothing reads through its addresses)
    pPool->MakeVirtual(size, flags);
    m_Flags = m_Flags | Flag::OwnsPool;
}

void GPUMemBlockBase::AttachPoolTo(nn::gfx::MemoryPool& view) const {
    if (view.IsInitialized()) view.ClearInitialized();
    detail::MemoryPool* pPool = m_pMemoryPool;
    void* pBase = pPool != nullptr && pPool->GetHeap() != nullptr ? pPool->GetHeap()->GetStorage() : m_pMemory;
    view.Attach(pPool->GetNativePool(), pBase);
}

void ResourceHeapMemory::CreatePool() {
    constexpr u32 kPoolAttributes = nn::util::ToUnderlying(detail::MemoryAttribute::CpuCached);
    if (NN_UTIL_HAS_ANY(flags, Flag::PoolMade)) return;
    std::memset(poolPlace, 0, sizeof(poolPlace));
    // (never bound: the host reads it alone)
    block.CreateOwnPool(size, reinterpret_cast<u8*>(start), poolPlace, kPoolAttributes, {nn::gfx::PoolRole::Host, "agl::ResourceHeapMemory::CreatePool"});
    block.AttachPoolTo(gfxPool);
    // (bit 1 of the flags: the block's Flag::HasPool, inverted)
    flags = static_cast<Flag>((((nn::util::ToUnderlying(block.GetFlags()) >> 2) & nn::util::ToUnderlying(Flag::NoPool)) | (nn::util::ToUnderlying(flags) & ~nn::util::ToUnderlying(Flag::NoPool))) ^ nn::util::ToUnderlying(Flag::NoPool));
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
    engine::heap_delete(pPool, sizeof(detail::MemoryPool));
}

// f_80f6cbb0
void GPUMemBlockBase::FreeOwnPool() {
    if (!NN_UTIL_HAS_ANY(m_Flags, Flag::OwnsPool)) return;
    DeleteOwnPool();
    m_pMemoryPool = nullptr;
    m_Flags = m_Flags & ~Flag::OwnsPool;
}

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
        // (the callers go on without: what comes of it shows up far from here. A full heap may fail every frame)
        constexpr u32 kLogged = 4;
        static u32 s_Count = 0;
        if (nn::os::AtomicRef<u32>(s_Count).fetch_add(1, nn::os::MemoryOrder_Relaxed) >= kLogged) return false;
        host::Log("agl: no GPU memory for %s: %llu bytes, the heap %p has %llu free of %llu", desc.pName != nullptr ? desc.pName : "?",
                  static_cast<unsigned long long>(desc.size * static_cast<u64>(copies)), static_cast<void*>(pHeap),
                  static_cast<unsigned long long>(pHeap->GetFreeSize()), static_cast<unsigned long long>(pHeap->GetSize()));
        return false;
    }
    m_Kind = static_cast<u16>(desc.kind);
    return true;
}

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
        if (pGroup->FreeBlock(*this)) pMgr->RemoveEmptyGroup(pGroup->GetHeap());
    } else {
        // (a block with memory and no pool is not expected: the game reads the null pool's flags here)
        if (pPool->IsInitialized()) pPool->Finalize();
        if (!NN_UTIL_HAS_ANY(m_Flags, Flag::PoolInPlace | Flag::OwnsPool) && m_pMemory != nullptr) engine::heap_delete(m_pMemory, 1);
    }
    FreeOwnPool();
    Clear();
}

void GPUMemBlockBase::Release() {
    if (m_pMemory != nullptr || m_pListNext != nullptr || m_pListPrev != nullptr) Free();
}

void GPUMemBlockBase::Destruct() {
    *reinterpret_cast<const void**>(this) = engine::pGPUMemBlockVirtuals;
    Release();
    FreeOwnPool();
}

void GameGPUMemBlock::Delete() {
    *reinterpret_cast<const void**>(this) = engine::pGPUMemBlockVirtuals;
    Release();
    if (NN_UTIL_HAS_ANY(GetFlags(), Flag::OwnsPool)) DeleteOwnPool();
    engine::heap_delete(this, sizeof(GPUMemBlockBase));
}

void GPUMemBlockBase::CreateOwnPool(u64 size, u8* pMemory, u8* pPoolPlace, u32 attributes, const nn::gfx::PoolMaker& maker) {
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
        pPool->Make(m_pMemory, size, flags, flags, maker);
        m_Flags = m_Flags | Flag::PoolInPlace | Flag::HasPool;
    }
}

}  // namespace agl
