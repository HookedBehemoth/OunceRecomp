// The resource system's units allocated for a load (f_801ae480): the manager's pool of units
// (UnitPool::Take, engine_Resource.cpp), taken back (f_801bc280), released (f_836e48f0, f_836e4a50),
// its load's priority raised (f_836e6350), a taker's heap given to it (f_836e4b00), its second job queued (f_836e4f20)
// and its pack's resource taken (f_80c7b180); a load's unit found in its table's tree or allocated (f_801bb8e0);
// the manager's load job (f_836db800, a member function of its group) and its unloads queued (f_801c0500); a unit's
// holders changed (f_801b50c0) and its release queued (f_801bc650); a thread's object of a table (f_801b3f60)
#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_Job.h"
#include "engine/engine_Resource.h"
#include "engine/engine_Waits.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_Thread.h"
#include "sead/sead_Hash.h"
#include "sead/sead_SafeString.h"

namespace engine::res {

namespace {

constexpr u8 kTakesUrgentPriority = 7;   // the main thread's jobs run first when a unit is short
constexpr u8 kUnloadPriority = 0xd;
/// A found unit's status (2..6) when it is taken back
constexpr HandleStatus kAllocates = HandleStatus::NoReason;   // TakeFoundUnit's: a unit is to be allocated
constexpr UnitStatus kTakenStatuses[5] = {UnitStatus::Read, UnitStatus::Made, UnitStatus::Made, UnitStatus::Ready, UnitStatus::Ready};

const engine::JobThread* GetCurrentThread() {
    return reinterpret_cast<const engine::JobThread*>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot));
}

/// The main thread's urgent queued jobs (priority 7 and above) waited for and run there, then a unit taken
ResourceUnit* TakeAfterUrgentJobs(ResourceMgr& mgr) {
    engine::JobQueue* pQueue = mgr.pMainThread->pQueue;
    pQueue->Lock();
    sead::OffsetList<engine::Job>& queued = pQueue->queued;
    // (each job's next read before it runs, which takes it off)
    for (engine::Job* pJob : queued.robust()) {
        if (pJob->priority < kTakesUrgentPriority) break;
        engine::WaitJob(*pJob);
        engine::RunJobOnThread(*pJob, *mgr.pMainThread);
    }
    ResourceUnit* pUnit = mgr.units.Take();
    pQueue->Unlock();
    return pUnit;
}

/// The shared load argument a unit's pack is taken with
SharedLoadArg MakePackArg(const Handle* pPack) {
    SharedLoadArg arg;
    arg.pVirtuals = s_SharedLoadArgVirtuals;
    arg.kind = LoadArgKind::Shared;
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
            clear.pairsThread = 0;
            clear.priority = 0xc;
            clear.pThread = pLoadThread;
            clear.pQueue = nullptr;
            clear.pGroup = &clearCachesGroup;
            clear.tag = reinterpret_cast<u64>(&tag);
            clear.pRunListener = nullptr;
            clear.pDoneListener = nullptr;
            clear.pName = engine::pClearCachesJobName;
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
    unitFlags = UnitFlag::None;
    status = UnitStatus::None;
    isReleased = 0;
    treeFlags = UnitTreeFlag::None;
    loadFlags = UnitLoadFlag::None;
    holdFlags = UnitHoldFlag::None;
    cacheFlags = UnitCacheFlag::None;
    kind = UnitKind::None;
    pSource = nullptr;
    pOwner = nullptr;
    priority = desc.priority;
    pPackResource = nullptr;
    pRequestedSource = settings.pSource;
    pResource = nullptr;
    pTable = desc.pTable;
    pOwnHeap = settings.pHeap;
    pFactory = settings.pFactory;
    pDevice = settings.pDevice;
    fileSize = desc.fileSize;
    users = 0;
    sizeExtra = settings.sizeExtra;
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

    const UnitFlag marked =
        (pDevice != nullptr && IsMarkedDevice(pDevice)) || settings.pPack != nullptr ? UnitFlag::Probed : UnitFlag::None;
    const u8 splits = desc.isKept == 1 ? desc.holds ^ 1 : 0;
    const auto bit = [](u32 value, s32 shift) { return static_cast<UnitFlag>(value << shift); };
    UnitFlag flags = unitFlags;
    flags = (flags & ~(UnitFlag::SizeGiven | UnitFlag::Probed)) | marked |
            (desc.fileSize != 0 ? UnitFlag::SizeGiven : UnitFlag::None);
    unitFlags = flags;
    flags = (flags & ~(UnitFlag::KeptUnheld | UnitFlag::Unk6)) |
            ((splits & 1) != 0 ? UnitFlag::KeptUnheld : UnitFlag::None) | bit(settings.unk1c, 6);
    unitFlags = flags;
    flags = (flags & ~UnitFlag::CountLater) | bit(settings.countsLater & 1, 18);
    unitFlags = flags;
    flags = (flags & ~UnitFlag::Uncounted) | (desc.pAllocator != nullptr ? UnitFlag::Uncounted : UnitFlag::None);
    unitFlags = flags;
    flags = (flags & ~UnitFlag::Holds) | bit(desc.holds & 1, 19);
    flags = (flags & ~UnitFlag::PrefersAlt) | bit(desc.prefersAlt & 1, 21);
    flags = (flags & ~UnitFlag::SecondPairsThread) | bit(desc.secondPairsThread & 1, 22);
    flags = (flags & ~UnitFlag::NeedsSetUp) | bit(desc.needsSetUp & 1, 23);
    unitFlags = flags;

    const auto bit4 = [](u32 value, s32 shift) { return static_cast<UnitLoadFlag>(value << shift); };
    UnitLoadFlag flags4 = (loadFlags & ~UnitLoadFlag::Unlisted) | static_cast<UnitLoadFlag>(desc.isUnlisted);
    loadFlags = flags4;
    switch (desc.compression) {
    case 0: flags4 = flags4 & ~UnitLoadFlag::CompressionMask; break;
    case 1: flags4 = (flags4 & ~UnitLoadFlag::CompressionMask) | bit4(1, 1); break;
    case 2: flags4 = (flags4 & ~UnitLoadFlag::CompressionMask) | bit4(1, 2); break;
    case 3: flags4 = (flags4 & ~UnitLoadFlag::CompressionMask) | bit4(1, 3); break;
    default: break;
    }
    flags4 = (flags4 & ~UnitLoadFlag::HeapKindA) | (desc.heapKind == 1 ? UnitLoadFlag::HeapKindA : UnitLoadFlag::None);
    flags4 = (flags4 & ~UnitLoadFlag::HeapKindB) | (desc.heapKind == 2 ? UnitLoadFlag::HeapKindB : UnitLoadFlag::None);
    loadFlags = (flags4 & ~UnitLoadFlag::SecondState) | bit4(desc.settlesSecond, 7);
    isUnheld = desc.isUnheld;
    holdFlags = (holdFlags & ~UnitHoldFlag::Kept) | static_cast<UnitHoldFlag>(splits & 1);
    cacheFlags = (cacheFlags & ~UnitCacheFlag::KeepsResource) | static_cast<UnitCacheFlag>(splits & 1);
    kind = pOwnHeap != nullptr ? UnitKind::OwnHeapA : UnitKind::NoHeap;
    s32 heapAlignment = desc.alignment;
    if (heapAlignment == 0 && pOwnHeap != nullptr) heapAlignment = pOwnHeap->GetCopySize();
    alignment = heapAlignment;
    secondJobUsers = -static_cast<s32>(desc.isUnheld);
    if (desc.pHandle != nullptr) {
        desc.pHandle->pUnit = this;
        nn::os::AtomicRef<s32>(holders).fetch_add(1, nn::os::MemoryOrder_Relaxed);
        isReleased = 0;
    } else if (desc.isUnheld == 1) {
        holdFlags = holdFlags | UnitHoldFlag::SelfHeld;
    }
    u8 scratch[0x48];   // (what the jobs are told with: a buffer of the caller's)
    loadJob.Prepare(scratch);
    secondJob.Prepare(scratch);
    if (NN_UTIL_HAS_ANY(unitFlags, UnitFlag::Holds)) {
        nn::os::AtomicRef<s32>(holders).fetch_add(1, nn::os::MemoryOrder_Relaxed);
        isReleased = 0;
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
    if (NN_UTIL_HAS_ANY(treeFlags, UnitTreeFlag::InTree)) {
        if (treeNode.pTree == &pOwnTable->tree) {
            UnitTree* pTree = &pOwnTable->tree;
            EraseUnitNode(&pOwnTable->tree.pRoot, &treeNode, &pTree);
        }
        treeFlags = treeFlags & ~UnitTreeFlag::InTree;
    }
    nn::os::UnlockMutex(&s_UnitTreeMutex);
}

void ResourceUnit::Release() {
    if (holders + ((nn::util::ToUnderlying(holdFlags) >> 1) & 1) > 0) return;
    nn::os::WaitLightEvent(&releaseJob.doneEvent);
    ResourceMgr* pMgr = s_pResourceMgr;
    nn::os::LockMutex(&pMgr->cacheMutex);
    if (cacheNode.isLinked()) pMgr->cache.erase(this);
    nn::os::UnlockMutex(&pMgr->cacheMutex);
    nn::os::LockMutex(&s_UnitTreeMutex);
    LeaveTree();
    nn::os::UnlockMutex(&s_UnitTreeMutex);
    holdFlags = holdFlags & ~UnitHoldFlag::Kept;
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
    arg.pairsThread = 0;
    arg.priority = 0xd;
    arg.pThread = pMgr->pLoadThread;
    arg.pQueue = nullptr;
    arg.pGroup = &pMgr->releaseGroup;
    arg.tag = reinterpret_cast<u64>(this);
    arg.pRunListener = nullptr;
    arg.pDoneListener = &pMgr->releaseDoneListener;
    arg.pName = engine::pClearCacheJobName;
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
    const engine::JobState state = loadJob.LoadState();
    if (state <= engine::JobState::Done) return;
    if (state == engine::JobState::Settling) {
        nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
        return;
    }
    pQueue->Lock();
    engine::JobQueue* pJobQueue = loadJob.pQueue;
    u8 jobPriority = newPriority;
    if (pJobQueue == pLoadQueue) {
        // the load queue's levels: two a priority, the lower one for a unit without unitFlags bit 5
        const u8 lower = !NN_UTIL_HAS_ANY(unitFlags, UnitFlag::Probed) ? 1 : 0;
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

void ResourceUnit::TakeHeap(u8 newPriority, UnitHeap* pHeap, const Handle* pPack) {
    const s32 holderCount = holders;
    if (pHeap != nullptr && holderCount != 1) {
        s_pResourceMgr->pHeapPool->Free(pHeap);
        return;
    }
    if (holderCount != 1) return;
    if (pHeap == nullptr) {
        if (kind == UnitKind::MakesHeap) {
            nn::os::LockMutex(&s_UnitHeapMutex);
            if (kind == UnitKind::MakesHeap) kind = UnitKind::NoOwnHeap;
            nn::os::UnlockMutex(&s_UnitHeapMutex);
        }
    } else if ((nn::util::ToUnderlying(kind) | 2) == nn::util::ToUnderlying(UnitKind::MakesHeap)) {
        nn::os::LockMutex(&s_UnitHeapMutex);
        if (kind == UnitKind::MakesHeap) {
            pOwnHeap = pHeap->MakeCopy(pOwnHeap, static_cast<u64>(alignment));
            kind = pOwnHeap != nullptr ? UnitKind::OwnHeapB : UnitKind::NoOwnHeap;
            nn::os::UnlockMutex(&s_UnitHeapMutex);
            s_pResourceMgr->pHeapPool->Free(pHeap);
        } else if (kind == UnitKind::NoHeap) {
            pOwnHeap = pHeap;
            kind = UnitKind::OwnHeapA;
            nn::os::UnlockMutex(&s_UnitHeapMutex);
        } else {
            nn::os::UnlockMutex(&s_UnitHeapMutex);
            s_pResourceMgr->pHeapPool->Free(pHeap);
        }
    } else {
        s_pResourceMgr->pHeapPool->Free(pHeap);
    }
    if (NN_UTIL_HAS_ANY(loadFlags, UnitLoadFlag::SecondState)) SubmitSecondJob(newPriority, false, pPack);
}

void ResourceUnit::SubmitSecondJob(u8 newPriority, bool isLoaded, const Handle* pPack) {
    if (!NN_UTIL_HAS_ANY(loadFlags, UnitLoadFlag::SecondState)) return;
    ResourceMgr* pMgr = s_pResourceMgr;
    engine::JobQueue* pQueue = pMgr->pSecondQueue;
    pQueue->Lock();
    if (nn::os::AtomicRef<s32>(secondJobUsers).fetch_add(1, nn::os::MemoryOrder_Relaxed) == 0) {
        if (!isLoaded) nn::os::WaitLightEvent(&loadJob.doneEvent);
        const engine::JobState state = secondJob.LoadState();
        bool isFree = true;
        if (state > engine::JobState::Done) {
            if (state == engine::JobState::Settling) {
                nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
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
            arg.pairsThread = static_cast<u8>((nn::util::ToUnderlying(unitFlags) >> 22) & 1);
            arg.priority = newPriority;
            arg.pThread = nullptr;
            arg.pQueue = pQueue;
            arg.pGroup = &pMgr->secondJobGroup;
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

PackResource* LoadPackResource(Handle& handle, const sead::SafeString& path, const LoadArg* pArg, HandleStatus* pStatus) {
    Resource* pResource = static_cast<Resource*>(handle.Load(path, pArg, pStatus));
    return pResource != nullptr ? CastPackResource(pResource) : nullptr;
}

// ---- a load's unit found or allocated ----

namespace {

/// A unit found for the request (one lock of the trees' held; let go on return): its status, or -1 when a unit is to
/// be allocated (Unknown)
HandleStatus TakeFoundUnit(ResourceUnit& unit, UnitRequest& request) {
    const bool isReleased = NN_UTIL_HAS_ANY(unit.unitFlags, UnitFlag::ReadFailed);
    if (isReleased || (!NN_UTIL_HAS_ANY(unit.unitFlags, UnitFlag::Dropped) && unit.status == UnitStatus::None)) {
        // a released (or never loaded) unit: let go once its release ran
        nn::os::UnlockMutex(&s_UnitTreeMutex);
        nn::os::WaitLightEvent(&unit.releaseJob.doneEvent);
        unit.LeaveTree();
        unit.Release();
        return kAllocates;
    }
    if (!NN_UTIL_HAS_ANY(unit.unitFlags, UnitFlag::Dropped)) {
        if (request.isOwned == 1) {
            // an owned load takes only a settled unit
            engine::JobState state = unit.loadJob.LoadState();
            if (state > engine::JobState::Done) {
                if (state != engine::JobState::Settling) {
                    nn::os::UnlockMutex(&s_UnitTreeMutex);
                    return HandleStatus::Busy;
                }
                nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
                state = unit.loadJob.LoadState();
            }
            if (state != engine::JobState::Done) {
                if (NN_UTIL_HAS_ANY(unit.loadFlags, UnitLoadFlag::SecondState)) {
                    const engine::JobState secondState = unit.secondJob.LoadState();
                    if (secondState > engine::JobState::Done) {
                        if (secondState != engine::JobState::Settling) {
                            nn::os::UnlockMutex(&s_UnitTreeMutex);
                            return HandleStatus::Busy;
                        }
                        nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
                    }
                } else if (unit.status == UnitStatus::Reading) {
                    nn::os::UnlockMutex(&s_UnitTreeMutex);
                    return HandleStatus::Busy;
                }
            }
        }
        const bool isTaken = unit.TakeBack();
        if (!unit.cacheNode.isLinked()) {
            if (!isTaken) {
                nn::os::UnlockMutex(&s_UnitTreeMutex);
                return kAllocates;
            }
            const u32 busy = static_cast<u32>(unit.status) - 2;
            if (busy < 5) unit.status = kTakenStatuses[busy];
            Handle* pHandle = request.pHandle;
            if (pHandle != nullptr) {
                ResourceMgr* pMgr = s_pResourceMgr;
                pHandle->pUnit = &unit;
                nn::os::AtomicRef<s32>(unit.holders).fetch_add(1, nn::os::MemoryOrder_Relaxed);
                unit.isReleased = 0;
                unit.RaisePriority(pMgr->pLoadThread->pQueue, pMgr->ppThreads[0]->pQueue, request.priority);
                const s32 holderCount = unit.holders + ((nn::util::ToUnderlying(unit.holdFlags) >> 1) & 1);
                nn::os::UnlockMutex(&s_UnitTreeMutex);
                if (holderCount < 1) return HandleStatus::Shared;
                unit.TakeHeap(request.priority, request.request.settings.pHeap, request.request.settings.pPack);
                return holderCount == 1 ? HandleStatus::FirstHolder : HandleStatus::Shared;
            }
            if (!NN_UTIL_HAS_ANY(unit.holdFlags, UnitHoldFlag::SelfHeld)) {
                unit.isReleased = 0;
                unit.holdFlags = unit.holdFlags | UnitHoldFlag::SelfHeld;
                s_pResourceMgr->ReleaseUnit(unit);
            }
            nn::os::UnlockMutex(&s_UnitTreeMutex);
            return HandleStatus::Busy;
        }
    }
    // dropped, or cached: off the tree, another is allocated
    unit.LeaveTree();
    nn::os::UnlockMutex(&s_UnitTreeMutex);
    return kAllocates;
}

}  // namespace

HandleStatus UnitTable::FindOrAllocate(UnitRequest& request) {
    FileLoadArg& arg = request.request;
    FileLoadSettings& settings = arg.settings;
    Handle* pHandle = request.pHandle;
    const char* pPath = arg.pLabel;
    const sead::SafeString label(arg.pLabel);

    nn::os::LockMutex(&s_UnitTreeMutex);
    const u32 hash = sead::HashCRC32::calcStringHash(pPath);
    nn::os::LockMutex(&s_UnitTreeMutex);
    UnitTreeNode* pNode = tree.Find(hash, pPath);
    if (pNode == nullptr) {
        nn::os::UnlockMutex(&s_UnitTreeMutex);
        nn::os::UnlockMutex(&s_UnitTreeMutex);
    } else {
        ResourceUnit* pFound = pNode->pUnit;
        nn::os::UnlockMutex(&s_UnitTreeMutex);
        if (pFound == nullptr) {
            nn::os::UnlockMutex(&s_UnitTreeMutex);
        } else {
            const HandleStatus status = TakeFoundUnit(*pFound, request);
            if (nn::util::ToUnderlying(status) >= 0) return status;
        }
    }

    if ((request.isOwned & 1) != 0) return HandleStatus::Busy;
    ResourceMgr* pMgr = s_pResourceMgr;
    if (settings.pPack != nullptr && settings.pPackSkip != nullptr && static_cast<const u8*>(settings.pPackSkip)[0x10] != 0) {
        PackSkip skip = {};
        CheckPackSkip(settings.pPackSkip, &skip, &label);
        if (skip.isSkipped == 1) settings.pPack = nullptr;
    }

    // the file in the pack: by its path in the pack, else by the label
    if ((settings.skipsPackCheck & 1) == 0 && settings.pPack != nullptr) {
        const Handle* pPack = settings.pPack;
        PackResource* pPackResource = static_cast<PackResource*>(pPack->pUnit->pResource);
        const char* pName = arg.pLabel;
        PathBuffer packPath;
        packPath.pString = packPath.buffer;
        packPath.length = 0;
        packPath.capacity = sizeof(packPath.buffer);
        packPath.buffer[0] = '\0';
        if (settings.isPackRelative == 1) {
            if (packPath.buffer != pName) {
                s32 length = static_cast<s32>(std::strlen(pName));
                if (length < 1) {
                    length = 0;
                } else {
                    if (length > static_cast<s32>(sizeof(packPath.buffer)) - 2) length = sizeof(packPath.buffer) - 1;
                    std::memcpy(packPath.buffer, pName, static_cast<usize>(length));
                    packPath.buffer[length] = '\0';
                }
                packPath.length = length;
            }
            sead::SafeString packName(engine::pEmptyString);
            GetPackExtension(&packName, pPack);
            MakePackPath(pMgr, &packPath, &packName);
            pName = packPath.pString;
        }
        const sead::SafeString name(pName);
        if (pPackResource->FindFile(name, nullptr) == nullptr && pPackResource->FindFile(label, nullptr) == nullptr) return HandleStatus::NotFound;
    }

    // the extension's entry
    s32 extensionValue = 0;
    if (settings.isPackRelative == 1) {
        const char* pLabel = arg.pLabel;
        s64 end = static_cast<s64>(GetBoundedLength(pLabel));
        const char* pExtension = s_EmptyPath;
        for (; end >= 1; --end) {
            if (pLabel[end - 1] != '.') continue;
            const s64 dot = end - 1;
            pExtension = engine::pEmptyString;
            if ((dot >> 22) == 0) {
                bool hasEnd = false;
                for (s64 i = 0; i != end; ++i) {
                    if (pLabel[i] == '\0') {
                        hasEnd = true;
                        break;
                    }
                }
                if (!hasEnd) pExtension = pLabel + dot + 1;
            }
            break;
        }
        sead::SafeString packName(engine::pEmptyString);
        if (settings.pPack != nullptr && !GetPackExtension(&packName, settings.pPack)) return HandleStatus::NotFound;
        const sead::SafeString extension(pExtension);
        const ExtensionEntry* pEntry = FindExtension(pMgr->pExtensions, &packName, &extension);
        if (pEntry != nullptr) extensionValue = pEntry->compression;
    }

    // the factory's settings
    u8 noSetUp;
    u8 secondPairsThread;
    u8 heapKind;
    s32 alignment;
    if (settings.pFactory == nullptr) {
        FactoryTable* pTable = pMgr->pFactories;
        const s32 version = nn::os::AtomicRef<s32>(pTable->pRegistry->version).load(nn::os::MemoryOrder_Acquire);
        if (version != pTable->version) {
            pTable->version = version;
            RebuildFactories(pTable);
        }
        const FactoryEntry* pEntry = FindFactory(s_pResourceMgr->pFactories, &label);
        settings.pFactory = pEntry->pFactory;
        if (settings.sizeExtra == 0) settings.sizeExtra = pEntry->sizeExtra;
        secondPairsThread = pEntry->secondPairsThread;
        noSetUp = pEntry->noSetUp;
        alignment = pEntry->alignment;
        heapKind = pEntry->heapKind;
    } else if (const ResourceFactory* pFactory = CastFactory(settings.pFactory); pFactory != nullptr) {
        if (settings.sizeExtra == 0) settings.sizeExtra = pFactory->sizeExtra;
        secondPairsThread = pFactory->secondPairsThread;
        noSetUp = pFactory->noSetUp;
        alignment = pFactory->alignment;
        heapKind = pFactory->heapKind;
    } else {
        noSetUp = 0;
        secondPairsThread = 0;
        if (settings.sizeExtra == 0) settings.sizeExtra = 8;
        heapKind = 2;
        alignment = 0;
    }
    if (alignment == 0) alignment = settings.pHeap != nullptr ? settings.pHeap->GetCopySize() : 0;

    u8 settlesSecond = 0;
    if (settings.usesSecondQueue == 1 && (noSetUp & 1) == 0 && s_pResourceMgr->pSecondQueue != nullptr) {
        settlesSecond = 1;
        if (pHandle != nullptr && alignment != 0) settlesSecond = settings.pHeap != nullptr;
    }

    UnitDesc desc = {};
    desc.needsSetUp = static_cast<u8>((noSetUp & 1) ^ 1);
    desc.settlesSecond = settlesSecond;
    desc.secondPairsThread = secondPairsThread & 1;
    desc.isKept = settings.isKept;
    desc.holds = settings.holds;
    desc.isUnheld = pHandle == nullptr;
    desc.prefersAlt = settings.prefersAlt;
    desc.priority = request.priority;
    desc.heapKind = heapKind;
    desc.compression = extensionValue;
    desc.alignment = alignment;
    desc.pHandle = pHandle;
    desc.pTable = this;
    desc.pRequest = &arg;
    desc.pSource = settings.pSource;
    desc.fileSize = settings.fileSize;
    desc.pPath = arg.pLabel;
    desc.pName = engine::pEmptyString;
    const UnitAllocArg allocArg = {&desc, settings.pSource};
    ResourceUnit* pUnit = s_pResourceMgr->AllocateUnit(allocArg);
    if (pUnit == nullptr) return HandleStatus::NoMemory;

    nn::os::LockMutex(&s_UnitTreeMutex);
    UnitTree* pTree = &tree;
    pUnit->treeNode.pTree = pTree;
    ++tree.count;
    InsertUnitNode(&tree.pRoot, &pUnit->treeNode, &pTree);
    tree.pRoot->parentAndBlack = 1;
    pUnit->treeFlags = pUnit->treeFlags | UnitTreeFlag::InTree;
    nn::os::UnlockMutex(&s_UnitTreeMutex);

    // the load job: two levels a priority, the lower one for a unit without unitFlags bit 5
    u8 jobPriority = 0xff;
    if (request.priority <= 4) {
        jobPriority = static_cast<u8>(request.priority * 2 + 1 + (!NN_UTIL_HAS_ANY(pUnit->unitFlags, UnitFlag::Probed) ? 1 : 0));
    }
    ResourceMgr* pOwner = s_pResourceMgr;
    pUnit->status = UnitStatus::Reading;
    engine::JobArg jobArg;
    jobArg.pVirtuals = engine::s_JobArgVirtuals;
    jobArg.signals = 1;
    jobArg.isWaited = 0;
    jobArg.pairsThread = 0;
    jobArg.priority = jobPriority;
    jobArg.pThread = pOwner->pLoadThread;
    jobArg.pQueue = nullptr;
    jobArg.pGroup = &pOwner->unitLoadGroup;
    jobArg.tag = reinterpret_cast<u64>(pUnit);
    jobArg.pRunListener = &pOwner->unitLoadRunListener;
    jobArg.pDoneListener = &pOwner->unitLoadDoneListener;
    pUnit->pPath[pUnit->pathCapacity - 1] = '\0';
    jobArg.pName = pUnit->pPath;
    engine::QueueJob(pUnit->loadJob, jobArg);
    pUnit->pPath[pUnit->pathCapacity - 1] = '\0';
    return HandleStatus::Queued;
}

// ---- the load job and the unloads (the manager's member functions) ----

bool ResourceMgr::RunLoadJob(engine::JobRunMessage::Info& info) {
    DrainFreeUnits();
    SubmitUnloads();
    UnitRequest& request = *reinterpret_cast<UnitRequest*>(info.tag);
    Handle* pHandle = request.pHandle;
    const s32 table = FindUnitTableIndex(&request.request.pLabel);
    UnitTable* pTable = ppUnitTables[static_cast<u32>(table) < static_cast<u32>(unitTableCount) ? table : 0];
    const HandleStatus answer = pTable->FindOrAllocate(request);
    if (pHandle != nullptr) pHandle->status = answer;
    // (2..4: the unit took the request's heap)
    if (static_cast<u32>(answer) < static_cast<u32>(HandleStatus::NotFound)) return true;
    UnitHeap* pHeap = request.request.settings.pHeap;
    if (pHeap == nullptr) return true;
    if (pHeapPool->Free(pHeap)) request.request.settings.pHeap = nullptr;
    return true;
}

void ResourceMgr::SubmitUnloads() {
    const u32 tail = static_cast<u32>(nn::os::AtomicRef<u64>(unloadUnits.tail).load(nn::os::MemoryOrder_Relaxed));
    const u32 head = static_cast<u32>(nn::os::AtomicRef<u64>(unloadUnits.head).load(nn::os::MemoryOrder_Relaxed));
    if (tail == head) return;
    engine::JobArg arg;
    arg.pVirtuals = engine::s_JobArgVirtuals;
    arg.signals = 1;
    arg.isWaited = 0;
    arg.pairsThread = 0;
    arg.priority = kUnloadPriority;
    arg.pThread = pLoadThread;
    arg.pQueue = nullptr;
    arg.pGroup = &unitUnloadGroup;
    arg.tag = 0;
    arg.pRunListener = nullptr;
    arg.pDoneListener = &unloadUnitDoneListener;
    arg.pName = engine::pUnloadJobName;
    // the units queued when it began, at most
    const s32 queued = static_cast<s32>(tail - head);
    for (s32 taken = 1; taken <= queued; ++taken) {
        const u32 number = static_cast<u32>(unloadUnits.Pop(nullptr, true));
        const s32 index = static_cast<s32>(number) - 1;
        if (index < 0) return;
        nn::os::LockMutex(&takenMutex);
        u32& bits = pTakenBits[static_cast<u32>(index) >> 5];
        const u32 bit = 1u << (static_cast<u32>(index) & 0x1f);
        if ((bits & bit) != 0) {
            // taken back meanwhile: its mark cleared, no release
            if (static_cast<u32>(index) < takenCount) bits &= ~bit;
            nn::os::UnlockMutex(&takenMutex);
            continue;
        }
        nn::os::UnlockMutex(&takenMutex);
        ResourceUnit& unit = units.pUnits[static_cast<u32>(index) < static_cast<u32>(units.count) ? static_cast<u32>(index) : 0];
        const engine::JobState state = unit.secondJob.LoadState();
        if (state > engine::JobState::Done) {
            if (state == engine::JobState::Settling) {
                nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
            } else if (!unit.secondJob.IsRunningHere()) {
                unloadUnits.Push(number, true);
                continue;
            }
        }
        arg.tag = reinterpret_cast<u64>(&unit);
        engine::QueueJob(unit.releaseJob, arg);
    }
}

// ---- the holders, the release's queue and the threads' objects ----

bool ChangeUnitHolders(ResourceUnit& unit, s32 count) {
    unit.pPath[unit.pathCapacity - 1] = '\0';
    nn::os::LockMutex(&s_UnitTreeMutex);
    const s32 before = nn::os::AtomicRef<s32>(unit.holders).fetch_add(count, nn::os::MemoryOrder_Relaxed);
    if (unit.holders == -1) {
        unit.holdFlags = unit.holdFlags & ~UnitHoldFlag::SelfHeld;
        unit.holders = 0;
    }
    if (before > 0 && NN_UTIL_HAS_ANY(unit.loadFlags, UnitLoadFlag::SecondState) && unit.holders == 0) {
        engine::JobQueue* pQueue = s_pResourceMgr->pSecondQueue;
        pQueue->Lock();
        const s32 users = nn::os::AtomicRef<s32>(unit.secondJobUsers).fetch_add(-1, nn::os::MemoryOrder_Relaxed);
        if (users == 1) {
            if (unit.secondJob.pQueue != nullptr) CancelJob(unit.secondJob.pQueue, &unit.secondJob, false);
        } else if (users < 0) {
            unit.secondJobUsers = -1;
        }
        pQueue->Unlock();
    }
    UnitFlag flags = unit.unitFlags;
    unit.isUnheld = 0;
    const UnitHoldFlag holdFlags = unit.holdFlags;
    const s32 selfHeld = (nn::util::ToUnderlying(holdFlags) >> 1) & 1;
    if (NN_UTIL_HAS_ANY(flags, UnitFlag::Holds) && unit.holders + selfHeld == 1 &&
        NN_UTIL_HAS_ANY(s_pResourceMgr->failedKinds, FailedKind::DropsHolder)) {
        flags = flags & ~UnitFlag::Holds;
        nn::os::AtomicRef<s32>(unit.holders).fetch_add(-1, nn::os::MemoryOrder_Relaxed);
        unit.unitFlags = flags;
    }
    if (unit.holders + selfHeld == 0) {
        const UnitStatus status = unit.status;
        const bool isKept = NN_UTIL_HAS_ANY(flags, UnitFlag::KeptUnheld) &&
                            NN_UTIL_HAS_ANY(holdFlags, UnitHoldFlag::Kept) && NN_UTIL_HAS_ANY(unit.cacheFlags, UnitCacheFlag::KeepsResource) &&
                            status != UnitStatus::SetUpFailed && status != UnitStatus::MakeFailed &&
                            status != UnitStatus::Failed;
        if (!isKept) {
            unit.LeaveTree();
            unit.holdFlags = unit.holdFlags & ~UnitHoldFlag::Kept;
        }
    }
    nn::os::UnlockMutex(&s_UnitTreeMutex);
    return true;
}

bool DrainResourceCountRing(engine::JobRunMessage::Info& info) { return s_pResourceMgr->DrainCountRing(info); }

bool PrepareResourceUnitLoad(engine::JobRunMessage::Info& info) { return s_pResourceMgr->PrepareUnitLoad(info); }

void QueueUnitRelease(ResourceMgr& mgr, ResourceUnit& unit) {
    mgr.SubmitUnloads();
    // the unit's index in the manager's units (-1: not one of them)
    const uptr first = reinterpret_cast<uptr>(mgr.units.pUnits);
    const uptr at = reinterpret_cast<uptr>(&unit);
    s32 index = -1;
    if (at >= first && at < first + static_cast<uptr>(static_cast<s64>(mgr.units.count) * sizeof(ResourceUnit))) {
        index = static_cast<s32>((at - first) / sizeof(ResourceUnit));
    }
    nn::os::LockMutex(&mgr.takenMutex);
    if (static_cast<u32>(index) < mgr.takenCount) {
        mgr.pTakenBits[index >> 5] &= ~(1u << (static_cast<u32>(index) & 0x1f));
    }
    nn::os::UnlockMutex(&mgr.takenMutex);
    if (index == -1) return;
    mgr.unloadUnits.Push(static_cast<u64>(static_cast<s64>(index) + 1), true);
}

void* GetThreadContext(ThreadContextTable* pTable) {
    void* pContext = pTable->Find();
    if (pContext != nullptr) return pContext;
    const uintptr_t thread = static_cast<uintptr_t>(nn::os::GetTlsValue(pTable->pRegistry->threadSlot));
    nn::os::LockMutex(&pTable->mutex);
    const ThreadContextNode* pNode = pTable->FindNode(thread);
    if (pNode != nullptr && pNode->pContext != nullptr) {
        pContext = pNode->pContext;
        nn::os::SetTlsValue(pTable->slot, reinterpret_cast<uintptr_t>(pContext));
    } else {
        pContext = MakeThreadContext(pTable, thread, true);
    }
    nn::os::UnlockMutex(&pTable->mutex);
    return pContext;
}

}  // namespace engine::res
