// The resource system's units allocated for a load (f_801ae480): the manager's pool of units
// (UnitPool::Take, engine_Resource.cpp), taken back (f_801bc280), released (f_836e48f0, f_836e4a50),
// its load's priority raised (f_836e6350), a taker's heap given to it (f_836e4b00), its second job queued (f_836e4f20)
// and its pack's resource taken (f_80c7b180); work/handover/asset-loading.md
#include <atomic>
#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_Job.h"
#include "engine/engine_Resource.h"
#include "engine/engine_Waits.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_Thread.h"
#include "sead/sead_Hash.h"
#include "sead/sead_SafeString.h"

namespace engine::res {

namespace {

constexpr usize kMaxStringLength = 0x400000;   // the engine's bound on a string
constexpr u8 kTakesUrgentPriority = 7;   // the main thread's jobs run first when a unit is short

const engine::JobThread* GetCurrentThread() {
    return reinterpret_cast<const engine::JobThread*>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot));
}

u8 LoadByte(const u8& value) { return std::atomic_ref<u8>(const_cast<u8&>(value)).load(std::memory_order_relaxed); }

/// The string's length; 0 for a null one or one past the bound
usize GetBoundedLength(const char* pString) {
    if (pString == nullptr) return 0;
    usize length = 0;
    while (pString[length] != '\0') {
        if (length == kMaxStringLength) return 0;
        ++length;
    }
    return length;
}

/// The main thread's urgent queued jobs (priority 7 and above) waited for and run there, then a unit taken
ResourceUnit* TakeAfterUrgentJobs(ResourceMgr& mgr) {
    engine::JobQueue* pQueue = mgr.pMainThread->pQueue;
    pQueue->Lock();
    sead::OffsetList<engine::Job>& queued = pQueue->queued;
    if (queued.head.next != &queued.head) {
        sead::ListNode* pNode = queued.head.next;
        engine::Job* pJob = queued.itemOf(pNode);
        do {
            if (pJob->priority < kTakesUrgentPriority) break;
            pNode = pNode->next;
            engine::WaitJob(*pJob);
            engine::RunJobOnThread(*pJob, *mgr.pMainThread);
            pJob = queued.itemOf(pNode);
        } while (pNode != &queued.head);
    }
    ResourceUnit* pUnit = mgr.units.Take();
    pQueue->Unlock();
    return pUnit;
}

/// The "ClearCaches" job's tag
struct ClearCachesTag {
    const void* pVirtuals;
    s32 unk08;
    const char* pName;   // +0x10
};

/// The shared load argument a unit's pack is taken with
SharedLoadArg MakePackArg(const Handle* pPack) {
    SharedLoadArg arg;
    arg.pVirtuals = s_SharedLoadArgVirtuals;
    arg.kind = LoadArg::Kind_Shared;
    arg.priority = 2;
    arg.unk0a = 1;
    arg.pOwnerName = "ResourceUnit";
    arg.pShared = pPack;
    arg.pHeap = nullptr;
    return arg;
}

}  // namespace

// ---- the manager's units ----

ResourceUnit* ResourceMgr::AllocateUnit(const UnitAllocArg& arg) {
    ResourceUnit* pUnit = units.Take();
    if (pUnit == nullptr) {
        pUnit = TakeAfterUrgentJobs(*this);
        if (pUnit == nullptr) {
            // the caches cleared (waited for), then the pool again
            ClearCachesTag tag = {s_ClearCachesTagVirtuals, 100, engine::pEmptyString};
            engine::JobArg clear;
            clear.pVirtuals = engine::s_JobArgVirtuals;
            clear.signals = 1;
            clear.isWaited = 1;
            clear.unk0a = 0;
            clear.priority = 0xc;
            clear.pThread = pLoadThread;
            clear.pQueue = nullptr;
            clear.pGroup = clearCachesGroup;
            clear.tag = reinterpret_cast<u64>(&tag);
            clear.pRunListener = nullptr;
            clear.pDoneListener = nullptr;
            clear.pName = "ClearCaches";
            engine::QueueJob(*pClearCachesJob, clear);
            pUnit = units.Take();
            if (pUnit == nullptr) pUnit = TakeAfterUrgentJobs(*this);
        }
    }
    pUnit->Fill(*arg.pDesc);
    return pUnit;
}

void ResourceUnit::Fill(const UnitDesc& desc) {
    const FileLoadArg& request = *desc.pRequest;
    const FileLoadSettings& settings = request.settings;
    flags0c = 0;
    status = 0;
    unk02 = 0;
    flags03 = 0;
    flags04 = 0;
    flags05 = 0;
    unk06 = 0;
    kind = 0;
    pSource = nullptr;
    pOwner = nullptr;
    priority = desc.priority;
    pPackResource = nullptr;
    unk28 = settings.unk40;
    pResource = nullptr;
    pTable = desc.pTable;
    pOwnHeap = settings.pHeap;
    pFactory = settings.pFactory;
    unk80 = settings.unk38;
    unk88 = desc.unk48;
    users = 0;
    unk98 = settings.unk24;
    holders = 0;
    finishers = 0;
    nn::os::ClearLightEvent(&madeEvent);
    if (pPath != desc.pPath) {
        const s64 length = static_cast<s64>(GetBoundedLength(desc.pPath));
        const s64 copied = pathCapacity - 1 <= length ? pathCapacity - 1 : length;
        std::memcpy(pPath, desc.pPath, static_cast<usize>(static_cast<s32>(copied)));
        pPath[static_cast<s32>(copied)] = '\0';
    }
    pAllocator = desc.pAllocator;
    if (settings.pPack != nullptr) {
        const SharedLoadArg packArg = MakePackArg(settings.pPack);
        const sead::SafeString path(s_EmptyPath);
        pPackResource = LoadPackResource(packHandle, path, &packArg, nullptr);
    }
    pPath[pathCapacity - 1] = '\0';
    treeNode.hash = sead::HashCRC32::calcStringHash(pPath);
    treeNode.pKey = pPath;
    unk08 = 0;

    const u32 marked = (unk80 != nullptr && IsUnk80Marked(unk80)) || settings.pPack != nullptr ? 0x20 : 0;
    const u8 splits = desc.unk06 == 1 ? desc.holds ^ 1 : 0;
    u32 flags = flags0c;
    flags = (flags & ~0x30u) | marked | (desc.unk48 != nullptr ? 0x10u : 0u);
    flags0c = flags;
    flags = (flags & ~0x20040u) | ((splits & 1) != 0 ? 0x20000u : 0u) | (static_cast<u32>(settings.unk1c) << 6);
    flags0c = flags;
    flags = (flags & ~Flag0c_CountLater) | (static_cast<u32>(settings.unk20 & 1) << 18);
    flags0c = flags;
    flags = (flags & ~Flag0c_Uncounted) | (desc.pAllocator != nullptr ? Flag0c_Uncounted : 0u);
    flags0c = flags;
    flags = (flags & ~Flag0c_Holds) | (static_cast<u32>(desc.holds & 1) << 19);
    flags = (flags & ~(1u << 21)) | (static_cast<u32>(desc.unk09 & 1) << 21);
    flags = (flags & ~Flag0c_SecondQueued) | (static_cast<u32>(desc.unk02 & 1) << 22);
    flags = (flags & ~Flag0c_NeedsSetUp) | (static_cast<u32>(desc.needsSetUp & 1) << 23);
    flags0c = flags;

    u8 flags4 = static_cast<u8>((flags04 & 0xfe) | desc.unk03);
    flags04 = flags4;
    switch (desc.unk0c) {
    case 0: flags4 &= 0xf1; break;
    case 1: flags4 = static_cast<u8>((flags4 & 0xf1) | 2); break;
    case 2: flags4 = static_cast<u8>((flags4 & 0xf1) | 4); break;
    case 3: flags4 = static_cast<u8>((flags4 & 0xf1) | 8); break;
    default: break;
    }
    flags4 = static_cast<u8>((flags4 & 0xdf) | (desc.unk0b == 1 ? 0x20 : 0));
    flags4 = static_cast<u8>((flags4 & 0xbf) | (desc.unk0b == 2 ? 0x40 : 0));
    flags04 = static_cast<u8>((flags4 & 0x7f) | (desc.settlesSecond << 7));
    isUnheld = desc.isUnheld;
    flags05 = static_cast<u8>((flags05 & 0xfe) | (splits & 1));
    unk06 = static_cast<u8>((unk06 & 0xfe) | (splits & 1));
    kind = pOwnHeap != nullptr ? Kind_OwnHeapA : Kind_NoHeap;
    s32 heapAlignment = desc.alignment;
    if (heapAlignment == 0 && pOwnHeap != nullptr) heapAlignment = GetHeapAlignment(pOwnHeap);
    alignment = heapAlignment;
    secondJobUsers = -static_cast<s32>(desc.isUnheld);
    if (desc.pHandle != nullptr) {
        desc.pHandle->pUnit = this;
        std::atomic_ref<s32>(holders).fetch_add(1, std::memory_order_relaxed);
        unk02 = 0;
    } else if (desc.isUnheld == 1) {
        flags05 |= Flag05_SelfHeld;
    }
    u8 scratch[0x48];   // (what the jobs are told with: a buffer of the caller's)
    PrepareUnitJob(loadJob, scratch);
    PrepareUnitJob(secondJob, scratch);
    if ((flags0c & Flag0c_Holds) != 0) {
        std::atomic_ref<s32>(holders).fetch_add(1, std::memory_order_relaxed);
        unk02 = 0;
    }
}

// ---- a unit's release, priority, heap and second job ----

bool ResourceUnit::TakeBack() {
    pPath[pathCapacity - 1] = '\0';
    ResourceMgr* pMgr = s_pResourceMgr;
    const ResourceUnit* pUnits = pMgr->units.pUnits;
    const s64 offset = reinterpret_cast<s64>(this) - reinterpret_cast<s64>(pUnits);
    if (offset < 0 || reinterpret_cast<s64>(pUnits) + static_cast<s64>(pMgr->units.count) * static_cast<s64>(sizeof(ResourceUnit)) <=
                          reinterpret_cast<s64>(this)) {
        nn::os::LockMutex(&pMgr->takenMutex);
    } else {
        const s32 index = static_cast<s32>(offset / static_cast<s64>(sizeof(ResourceUnit)));
        nn::os::LockMutex(&pMgr->takenMutex);
        if (pMgr->takenCount > static_cast<u32>(index)) pMgr->pTakenBits[index >> 5] |= 1u << (index & 0x1f);
    }
    nn::os::UnlockMutex(&pMgr->takenMutex);
    engine::WaitJob(releaseJob);
    return true;
}

void ResourceUnit::LeaveTree() {
    UnitTable* pOwnTable = pTable;
    if (pOwnTable == nullptr) return;
    nn::os::LockMutex(&s_UnitTreeMutex);
    if ((flags03 & Flag03_InTree) != 0) {
        if (treeNode.pTree == &pOwnTable->tree) {
            UnitTree* pTree = &pOwnTable->tree;
            EraseUnitNode(&pOwnTable->tree.pRoot, &treeNode, &pTree);
        }
        flags03 &= static_cast<u8>(~Flag03_InTree);
    }
    nn::os::UnlockMutex(&s_UnitTreeMutex);
}

void ResourceUnit::Release() {
    if (holders + ((flags05 >> 1) & 1) > 0) return;
    nn::os::WaitLightEvent(&releaseJob.doneEvent);
    ResourceMgr* pMgr = s_pResourceMgr;
    nn::os::LockMutex(&pMgr->cacheMutex);
    if (cacheNode.isLinked()) pMgr->cache.erase(this);
    nn::os::UnlockMutex(&pMgr->cacheMutex);
    nn::os::LockMutex(&s_UnitTreeMutex);
    LeaveTree();
    nn::os::UnlockMutex(&s_UnitTreeMutex);
    flags05 &= static_cast<u8>(~Flag05_Unk0);
    const engine::JobDoneMessage message = {engine::s_JobDoneMessageVirtuals, 0, &releaseJob, nullptr};
    engine::JobDoneResult result{};
    QueueRelease(result, message);
}

void ResourceUnit::QueueRelease(engine::JobDoneResult& result, const engine::JobDoneMessage& message) {
    ResourceMgr* pMgr = s_pResourceMgr;
    LoadJobArg arg;
    arg.pVirtuals = s_LoadJobArgVirtuals;
    arg.signals = 1;
    arg.isWaited = 0;
    arg.unk0a = 0;
    arg.priority = 0xd;
    arg.pThread = pMgr->pLoadThread;
    arg.pQueue = nullptr;
    arg.pGroup = pMgr->releaseGroup;
    arg.tag = reinterpret_cast<u64>(this);
    arg.pRunListener = nullptr;
    arg.pDoneListener = pMgr->releaseDoneListener;
    arg.pName = "ClearCache";
    arg.pHandle = nullptr;
    arg.pLabel = engine::pEmptyString;
    arg.pRequest = nullptr;
    arg.isOwned = false;
    engine::QueueJob(*message.pJob, arg);
    result.isResubmitted = 1;
}

void ResourceUnit::RaisePriority(engine::JobQueue* pLoadQueue, engine::JobQueue* pQueue, u8 newPriority) {
    if (newPriority <= priority) return;
    priority = newPriority;
    if (newPriority > 4) return;
    const u8 state = LoadByte(loadJob.state);
    if (state <= engine::Job::State_Done) return;
    if (state == engine::Job::State_Settling) {
        std::atomic_thread_fence(std::memory_order_acquire);
        return;
    }
    pQueue->Lock();
    engine::JobQueue* pJobQueue = loadJob.pQueue;
    u8 jobPriority = newPriority;
    if (pJobQueue == pLoadQueue) {
        // the load queue's levels: two a priority, the lower one for a unit without flags0c bit 5
        const u8 lower = (flags0c & 0x20) == 0 ? 1 : 0;
        if (newPriority < 3) {
            jobPriority = static_cast<u8>((newPriority == 1 ? 3 : 5) + lower);
        } else {
            jobPriority = static_cast<u8>((newPriority == 3 ? 7 : 9) + lower);
        }
    } else if (pJobQueue != pQueue) {
        pQueue->Unlock();
        return;
    }
    if (pJobQueue != nullptr) MoveJob(pJobQueue, &loadJob, jobPriority);
    pQueue->Unlock();
}

void ResourceUnit::TakeHeap(u8 newPriority, sead::Heap* pHeap, const Handle* pPack) {
    const s32 holderCount = holders;
    if (pHeap != nullptr && holderCount != 1) {
        s_pResourceMgr->pHeapPool->Free(pHeap);
        return;
    }
    if (holderCount != 1) return;
    if (pHeap == nullptr) {
        if (kind == Kind_MakesHeap) {
            nn::os::LockMutex(&s_UnitHeapMutex);
            if (kind == Kind_MakesHeap) kind = Kind_NoOwnHeap;
            nn::os::UnlockMutex(&s_UnitHeapMutex);
        }
    } else if ((kind | 2) == Kind_MakesHeap) {
        nn::os::LockMutex(&s_UnitHeapMutex);
        if (kind == Kind_MakesHeap) {
            pOwnHeap = MakeOwnHeap(pHeap, pOwnHeap, alignment);
            kind = pOwnHeap != nullptr ? Kind_OwnHeapB : Kind_NoOwnHeap;
            nn::os::UnlockMutex(&s_UnitHeapMutex);
            s_pResourceMgr->pHeapPool->Free(pHeap);
        } else if (kind == Kind_NoHeap) {
            pOwnHeap = pHeap;
            kind = Kind_OwnHeapA;
            nn::os::UnlockMutex(&s_UnitHeapMutex);
        } else {
            nn::os::UnlockMutex(&s_UnitHeapMutex);
            s_pResourceMgr->pHeapPool->Free(pHeap);
        }
    } else {
        s_pResourceMgr->pHeapPool->Free(pHeap);
    }
    if ((flags04 & Flag04_SecondState) != 0) SubmitSecondJob(newPriority, false, pPack);
}

void ResourceUnit::SubmitSecondJob(u8 newPriority, bool isLoaded, const Handle* pPack) {
    if ((flags04 & Flag04_SecondState) == 0) return;
    ResourceMgr* pMgr = s_pResourceMgr;
    engine::JobQueue* pQueue = pMgr->pSecondQueue;
    pQueue->Lock();
    if (std::atomic_ref<s32>(secondJobUsers).fetch_add(1, std::memory_order_relaxed) == 0) {
        if (!isLoaded) nn::os::WaitLightEvent(&loadJob.doneEvent);
        const u8 state = LoadByte(secondJob.state);
        bool isFree = true;
        if (state > engine::Job::State_Done) {
            if (state == engine::Job::State_Settling) {
                std::atomic_thread_fence(std::memory_order_acquire);
            } else {
                isFree = secondJob.IsRunningHere();
            }
        }
        if (isFree) {
            if (pPack != nullptr && pPackResource == nullptr) {
                const SharedLoadArg packArg = MakePackArg(pPack);
                const sead::SafeString path(engine::pEmptyString);
                pPackResource = LoadPackResource(packHandle, path, &packArg, nullptr);
            }
            engine::JobArg arg;
            arg.pVirtuals = engine::s_JobArgVirtuals;
            arg.signals = 1;
            arg.isWaited = 0;
            arg.unk0a = static_cast<u8>((flags0c >> 22) & 1);
            arg.priority = newPriority;
            arg.pThread = nullptr;
            arg.pQueue = pQueue;
            arg.pGroup = pMgr->secondJobGroup;
            arg.tag = reinterpret_cast<u64>(this);
            arg.pRunListener = nullptr;
            arg.pDoneListener = nullptr;
            pPath[pathCapacity - 1] = '\0';
            arg.pName = pPath;
            engine::QueueJob(secondJob, arg);
        }
    }
    pQueue->Unlock();
}

Resource* LoadPackResource(Handle& handle, const sead::SafeString& path, const LoadArg* pArg, s32* pStatus) {
    void* pResource = handle.Load(path, pArg, pStatus);
    return pResource != nullptr ? CastPackResource(pResource) : nullptr;
}

}  // namespace engine::res
