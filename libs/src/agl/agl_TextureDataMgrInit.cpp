// agl::TextureDataMgr's making and ending: the instance in its holder (f_80d322a0, f_83536ec0, f_83536e30), its
// construction (f_80d32320), its heap, mover and threads (agl::TextureDataMgr::InitializeHeap) and its shutdown
// (agl::TextureDataMgr::Shutdown, f_83537220)
#include <new>

#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/util/util_BitUtil.h"

namespace agl {

using detail::ScopedLock;

namespace {

constexpr u64 InstanceSize = 0x450;              // the manager, then its holder (a sead::IDisposer)
constexpr u64 HolderOffset = sizeof(TextureDataMgr);
constexpr u64 MapNodeSize = 0x30;
constexpr u64 UnitSize = 0x3d8;                  // a texture's object and resource, for the unit heap's size
constexpr s32 HeapAlignment = 8;
constexpr s32 PoolMemoryAlignment = 0x10000;
constexpr s32 CacheMinimumDivisor = 8;
// the Compaction and Replace threads (sead::DelegateThreads)
// (the compaction's step as the thread and the shutdown ask for it: either direction, every block, the worker's mode 4)
constexpr u32 CompactionDirection = 3;
constexpr u32 CompactionSelection = 3;
constexpr u8 CompactionMode = 4;
constexpr u64 ThreadSize = 0xe0;
constexpr u64 ThreadCallOffset = 0xd8;
constexpr s32 ThreadBlockType = 0;
constexpr s64 ThreadQuitMessage = 0x7fffffff;
constexpr s32 ThreadStackSize = 0x8000;
constexpr s32 ThreadQueueSize = 0x20;

void InitializeMutex(nn::os::MutexType& mutex) { nn::os::InitializeMutex(&mutex, true, 0); }

}  // namespace

TextureDataMgr::TextureDataMgr() {
    cache.init(NN_OFFSETOF(TextureDataUnit, cacheLink));
    ConstructPoolContext(pool);
    replaceRequests.init(NN_OFFSETOF(ReplaceRequest, link));
    replacing.init(NN_OFFSETOF(ReplaceRequest, link));
    replaceRetired.init(NN_OFFSETOF(ReplaceRequest, link));
    delayedFrees.init(NN_OFFSETOF(DelayedFree, link));
    InitializeMutex(mutex);
    InitializeMutex(delayedFreeMutex);
    InitializeMutex(updateMutex);
}

TextureDataMgr::~TextureDataMgr() {
    if (NN_UTIL_HAS_ANY(mgrFlags, Flag::Initialized)) Shutdown();
    nn::os::FinalizeMutex(&updateMutex);
    nn::os::FinalizeMutex(&delayedFreeMutex);
    nn::os::FinalizeMutex(&mutex);
    DestroyPoolContext(pool);
}

void TextureDataMgr::Finalize() { this->~TextureDataMgr(); }

void TextureDataMgr::InitializeHeap(const TextureDataMgrArg& arg) {
    const ScopedLock scopedLock(mutex);
    mgrFlags = mgrFlags | Flag::Initialized;
    const sead::SafeString heapName("agl::TextureDataMgr::InitializeHeap");
    pManagerHeap = sead::CreateExpHeap(0, heapName, arg.pHeap, HeapAlignment, 1, false);

    // the heap's memory: the heap, the compaction's work area after it, then the heap's records
    const u64 recordAreaSize = CompactibleHeap::CalcRecordAreaSize(arg.textureCount, CompactibleHeap::Mode::Texture, true);
    auto* pMover = static_cast<HeapMover*>(engine::heap_alloc(sizeof(HeapMover), pManagerHeap, HeapAlignment));
    pMover->Construct(pManagerHeap, arg.compactionJobs);
    this->pMover = pMover;
    const u64 page = GetPoolPageSize();
    auto* pMemory = static_cast<u8*>(engine::heap_alloc(arg.heapSize + arg.compactionSize + recordAreaSize + page, pManagerHeap, PoolMemoryAlignment));
    pPoolMemory = pMemory;
    pool.base = reinterpret_cast<u64>(pMemory);
    const u64 used = arg.heapSize + arg.compactionSize;
    const u64 poolSize = nn::util::AlignUpToMultiple<u64>(used, page);
    pool.end = pool.base + poolSize;
    InitializePoolContext(pool, poolSize, pMemory, {nn::gfx::PoolRole::Images, "agl::TextureDataMgr::InitializeHeap"});   // (texture storage only)
    const char* const pHeapName = "aglTextureDataMgr::CompactibleHeap";
    auto* pPlace = reinterpret_cast<u8*>(nn::util::AlignUp(reinterpret_cast<u64>(pMemory) + poolSize, 8));
    pHeap = CompactibleHeap::Create(&pHeapName, pPlace, recordAreaSize, pool.base, arg.heapSize, CompactibleHeap::Mode::Texture, pMover,
                                    pool.IsGpuOnly());
    pMover->SetWork(pool.base + arg.heapSize, arg.compactionSize);

    const sead::SafeString unitHeapName("aglTextureDataMgr::Unit");
    pUnitHeap = sead::CreateExpHeap(static_cast<u64>(arg.textureCount) * UnitSize, unitHeapName, pManagerHeap, HeapAlignment, 1, true);
    if (arg.textureCount > 0) {
        if (void* pNodes = pManagerHeap->TryAlloc(static_cast<u64>(arg.textureCount) * MapNodeSize, HeapAlignment)) {
            textures.freeNodes.setWork(pNodes, MapNodeSize, arg.textureCount);
            textures.capacity = arg.textureCount;
        }
    }

    compactionCall = {s_ThreadCallVirtuals, this, GetCompactionThreadFunction(), 0};
    pCompactionThread = MakeThread("aglTextureDataMgr::Compaction", compactionCall, arg.compactionPriority, arg.compactionAffinity);
    if (arg.hasReplaceThread == 1) {
        replaceCall = {s_ThreadCallVirtuals, this, GetReplaceThreadFunction(), 0};
        pReplaceThread = MakeThread("aglTextureDataMgr::Replace", replaceCall, arg.replacePriority, arg.replaceAffinity);
    }
    cacheThreshold = arg.cacheThreshold;
    cacheMinimum = arg.cacheMinimum != 0 ? arg.cacheMinimum : textures.capacity / CacheMinimumDivisor;
    pManagerHeap->Adjust();
    // (the engine's heap view, made for arg.pDebugHeap, is not) DEVIATION(texture-debug-heap-view)
}

sead::Thread* TextureDataMgr::MakeThread(const char* pName, ThreadCall& call, s32 priority, const u32& affinity) {
    void* pThread = engine::heap_alloc(ThreadSize, pManagerHeap, HeapAlignment);
    const sead::SafeString threadName(pName);
    ConstructThread(pThread, threadName, pManagerHeap, priority, ThreadBlockType, ThreadQuitMessage, ThreadStackSize, ThreadQueueSize);
    auto* pBytes = static_cast<u8*>(pThread);
    *reinterpret_cast<const void**>(pBytes) = s_DelegateThreadVirtuals;
    *reinterpret_cast<ThreadCall**>(pBytes + ThreadCallOffset) = &call;
    SetThreadAffinity(pThread, affinity);
    auto* pStarted = static_cast<sead::Thread*>(pThread);
    pStarted->Start();
    return pStarted;
}

void TextureDataMgr::Shutdown() {
    const ScopedLock updateLock(updateMutex);
    const ScopedLock scopedLock(mutex);
    mgrFlags = mgrFlags & ~Flag::Initialized;
    if (pCompactionThread != nullptr) {
        pCompactionThread->QuitAndWait();
        pCompactionThread->Delete();
        pCompactionThread = nullptr;
    }
    if (pReplaceThread != nullptr) {
        pReplaceThread->QuitAndWait();
        pReplaceThread->Delete();
        pReplaceThread = nullptr;
    }
    while (delayedFrees.size() != 0) {
        DelayedFree* pRecord = delayedFrees.popFront();
        pUnitHeap->Free(pRecord);
    }
    EvictAll();
    // every texture left: on the cache list (empty now) in the tree's order, then each taken off its front and evicted
    if (textures.count != 0) {
        for (sead::TreeNode* pNode = textures.First(); pNode != nullptr; pNode = sead::TreeBase::Next(pNode))
            cache.pushBack(static_cast<decltype(textures)::Node*>(pNode)->value);
        while (cache.size() != 0) Evict(*cache.popFront());
    }
    if (pHeap != nullptr) {
        // the compaction run to its end
        HeapCompaction& compaction = *pHeap->GetCompaction();
        while (compaction.state != HeapCompaction::State::Idle) {
            HeapMover& mover = pHeap->GetMover();
            if (mover.movesReady == 1) mover.movesReady = 0;
            ++compaction.frames;
            pHeap->Compact(CompactionDirection, CompactionSelection, false, false, CompactionMode);
        }
        pHeap->Finalize();
        pHeap = nullptr;
        if (this->pMover != nullptr) {
            this->pMover->Destruct();
            engine::heap_delete(this->pMover, sizeof(HeapMover));
        }
        this->pMover = nullptr;
    }
    if (pPoolMemory != nullptr) {
        FinalizePoolContext(pool);
        engine::heap_delete(pPoolMemory, 1);
        pPoolMemory = nullptr;
    }
    if (pUnitHeap != nullptr) {
        pUnitHeap->Destroy();
        pUnitHeap = nullptr;
    }
    textures.pRoot = nullptr;
    textures.count = 0;
    textures.capacity = 0;
    textures.freeNodes.reset();
    if (pManagerHeap != nullptr) {
        pManagerHeap->Destroy();
        pManagerHeap = nullptr;
    }
}

TextureDataMgr* CreateTextureDataMgr(sead::Heap* pHeap) {
    if (s_pTextureDataMgr != nullptr) return s_pTextureDataMgr;
    auto* pMemory = static_cast<u8*>(engine::heap_alloc(InstanceSize, pHeap, HeapAlignment));
    void* pHolder = pMemory + HolderOffset;
    sead::ConstructDisposer(static_cast<sead::IDisposer*>(pHolder), pHeap, sead::DisposerNullHeap::CurrentHeap);
    *reinterpret_cast<const void**>(pHolder) = s_TextureDataMgrHolderVirtuals;
    s_pTextureDataMgrHolder = pHolder;
    auto* pMgr = new (pMemory) TextureDataMgr;
    s_pTextureDataMgr = pMgr;
    return pMgr;
}

void DestroyTextureDataMgrHolder(void* pHolder) {
    *reinterpret_cast<const void**>(pHolder) = s_TextureDataMgrHolderVirtuals;
    if (pHolder == s_pTextureDataMgrHolder) {
        s_pTextureDataMgrHolder = nullptr;
        s_pTextureDataMgr->~TextureDataMgr();
        s_pTextureDataMgr = nullptr;
    }
    DestroyDisposer(pHolder);
}

void DeleteTextureDataMgr() {
    void* pHolder = s_pTextureDataMgrHolder;
    if (pHolder == nullptr) return;
    s_pTextureDataMgrHolder = nullptr;
    DestroyDisposer(pHolder);
    // (its memory stays in its heap, which the graphics system destroys next)
    if (TextureDataMgr* pMgr = s_pTextureDataMgr) pMgr->~TextureDataMgr();
    s_pTextureDataMgr = nullptr;
}

void TextureDataMgr::OnCompactionMessage(sead::Thread* /*pThread*/, s64 message) {
    if (message != nn::util::ToUnderlying(ThreadMessage::Compaction) || __atomic_load_n(&compactionRequested, __ATOMIC_RELAXED) == 0) return;
    const bool ran = pHeap->Compact(CompactionDirection, CompactionSelection, false, false, CompactionMode);
    if (pHeap->GetCompaction()->state == HeapCompaction::State::Idle) __atomic_exchange_n(&compactionRequested, 0u, __ATOMIC_SEQ_CST);
    if (ran && NN_UTIL_HAS_ANY(mgrFlags, Flag::CheckTables)) pHeap->WalkTables();
}

}  // namespace agl
