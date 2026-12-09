// agl::TextureDataMgr's making and ending: the instance in its holder (f_80d322a0, f_83536ec0, f_83536e30), its
// construction (f_80d32320), its heap (agl_texture_heap_create) and its shutdown (texdata_shutdown, f_83537220)
#include <new>
#include <vector>

#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureData.h"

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
// the Replace thread (sead::DelegateThread)
constexpr u64 ThreadSize = 0xe0;
constexpr u64 ThreadCallOffset = 0xd8;
constexpr s32 ThreadBlockType = 0;
constexpr s64 ThreadQuitMessage = 0x7fffffff;
constexpr s32 ThreadStackSize = 0x8000;
constexpr s32 ThreadQueueSize = 0x20;

void InitializeMutex(nn::os::MutexType& mutex) { nn::os::InitializeMutex(&mutex, true, 0); }

}  // namespace

TextureDataMgr::TextureDataMgr() {
    cache.init(NN_OFFSETOF(TextureData, cacheLink));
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
    if ((mgrFlags & Flag_Initialized) != 0) Shutdown();
    nn::os::FinalizeMutex(&updateMutex);
    nn::os::FinalizeMutex(&delayedFreeMutex);
    nn::os::FinalizeMutex(&mutex);
    DestroyPoolContext(pool);
}

void TextureDataMgr::InitializeHeap(const TextureDataMgrArg& arg) {
    const ScopedLock scopedLock(mutex);
    mgrFlags |= Flag_Initialized;
    const sead::SafeString heapName("agl::TextureDataMgr");
    pManagerHeap = CreateExpHeap(0, heapName, arg.pHeap, HeapAlignment, 1, false);

    // the pool: the texture heap's range (the engine's compaction area is not made)
    const u64 page = GetPoolPageSize();
    const u64 poolSize = page == 0 ? arg.heapSize : (arg.heapSize + page - 1) / page * page;
    void* pMemory = AllocateObject(poolSize, pManagerHeap, PoolMemoryAlignment);
    pPoolMemory = pMemory;
    pool.base = reinterpret_cast<u64>(pMemory);
    pool.end = pool.base + poolSize;
    BeginTexturePools();
    InitializePoolContext(pool, poolSize, pMemory);
    EndTexturePools();
    pHeap = new TextureHeap;
    pHeap->Initialize(pool.base, arg.heapSize, arg.textureCount);

    const sead::SafeString unitHeapName("agl::TextureDataMgr::Unit");
    pUnitHeap = CreateExpHeap(static_cast<u64>(arg.textureCount) * UnitSize, unitHeapName, pManagerHeap, HeapAlignment, 1, true);
    if (arg.textureCount > 0) {
        if (void* pNodes = TryAllocate(pManagerHeap, static_cast<u64>(arg.textureCount) * MapNodeSize, HeapAlignment)) {
            textures.freeNodes.setWork(pNodes, MapNodeSize, arg.textureCount);
            textures.capacity = arg.textureCount;
        }
    }

    if (arg.hasReplaceThread == 1) {
        replaceCall = {s_ThreadCallVirtuals, this, s_ReplaceThreadFunction, 0};
        void* pThread = AllocateObject(ThreadSize, pManagerHeap, HeapAlignment);
        const sead::SafeString threadName("agl::TextureDataMgr::Replace");
        ConstructThread(pThread, threadName, pManagerHeap, arg.replacePriority, ThreadBlockType, ThreadQuitMessage,
                        ThreadStackSize, ThreadQueueSize);
        auto* pBytes = static_cast<u8*>(pThread);
        *reinterpret_cast<const void**>(pBytes) = s_DelegateThreadVirtuals;
        *reinterpret_cast<ThreadCall**>(pBytes + ThreadCallOffset) = &replaceCall;
        pReplaceThread = pThread;
        SetThreadAffinity(pThread, arg.replaceAffinity);
        StartThread(pThread);
    }
    cacheThreshold = arg.cacheThreshold;
    cacheMinimum = arg.cacheMinimum != 0 ? arg.cacheMinimum : textures.capacity / CacheMinimumDivisor;
    AdjustHeap(pManagerHeap);
}

void TextureDataMgr::Shutdown() {
    const ScopedLock updateLock(updateMutex);
    const ScopedLock scopedLock(mutex);
    mgrFlags &= ~Flag_Initialized;
    if (pReplaceThread != nullptr) {
        DestroyThread(pReplaceThread);
        pReplaceThread = nullptr;
    }
    while (delayedFrees.size() != 0) {
        DelayedFree* pRecord = *delayedFrees.begin();
        delayedFrees.erase(pRecord);
        FreeToHeap(pUnitHeap, pRecord);
    }
    EvictAll();
    // every texture left
    if (textures.count != 0) {
        std::vector<TextureData*> left;
        std::vector<sead::TreeNode*> pending{textures.pRoot};
        while (!pending.empty()) {
            sead::TreeNode* pNode = pending.back();
            pending.pop_back();
            if (pNode == nullptr) continue;
            left.push_back(static_cast<decltype(textures)::Node*>(pNode)->value);
            pending.push_back(pNode->pLess);
            pending.push_back(pNode->pGreater);
        }
        for (TextureData* pData : left) {
            if (pData->cacheLink.isLinked()) cache.erase(pData);
            Evict(*pData);
        }
    }
    delete pHeap;
    pHeap = nullptr;
    if (pPoolMemory != nullptr) {
        FinalizePoolContext(pool);
        pPoolMemory = nullptr;
    }
    if (pUnitHeap != nullptr) {
        DestroyHeap(pUnitHeap);
        pUnitHeap = nullptr;
    }
    textures.pRoot = nullptr;
    textures.count = 0;
    textures.capacity = 0;
    textures.freeNodes.reset();
    if (pManagerHeap != nullptr) {
        DestroyHeap(pManagerHeap);
        pManagerHeap = nullptr;
    }
}

TextureDataMgr* CreateTextureDataMgr(sead::Heap* pHeap) {
    if (s_pTextureDataMgr != nullptr) return s_pTextureDataMgr;
    auto* pMemory = static_cast<u8*>(AllocateObject(InstanceSize, pHeap, HeapAlignment));
    void* pHolder = pMemory + HolderOffset;
    ConstructDisposer(pHolder, pHeap);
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

}  // namespace agl
