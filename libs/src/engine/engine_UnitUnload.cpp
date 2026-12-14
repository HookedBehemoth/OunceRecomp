// The resource system's units let go: a unit's resource unloaded (f_801bdae0) and a unit torn down once its release
// job ran (f_801b71b0), a unit off its tree when no one holds it (f_801b90b0), a cached unit discarded (f_836dca10) and
// a source's cache cleared (f_80fcabe0) or reclaimed for a size (f_836d5f30); a unit back in the manager's cache
// (f_801bd480) and a unit's allocator given back to its source (f_836d6160)

#include "engine/engine_Job.h"
#include "engine/engine_Resource.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_Heap.h"

namespace engine::res {

namespace {

constexpr s32 kHeapAlignment = 8;
constexpr u8 kCancelRunning = 2;   // CancelJob's answer for a job that runs (it was not taken off)

/// A resource that is set up once made (the factory's kind with UnitLoadFlag::SetUp)
bool IsSetUpKind(const ResourceUnit& unit) {
    return NN_UTIL_HAS_ANY(unit.unitFlags, UnitFlag::NeedsSetUp) && NN_UTIL_HAS_ANY(unit.loadFlags, UnitLoadFlag::SetUp);
}

/// The unit's number dropped from the manager's count ring
void CancelCount(const ResourceUnit& unit) {
    ResourceMgr* pMgr = s_pResourceMgr;
    pMgr->countUnits.Clear(static_cast<u64>(static_cast<s64>(pMgr->GetUnitIndex(&unit)) + 1));
}

/// A made resource taken back to made: a set-up one cleaned up first (its count dropped); false when the clean-up is
/// not done (status 5)
bool CleanUpResource(ResourceUnit& unit) {
    if (IsSetUpKind(unit)) {
        CancelCount(unit);
        unit.status = UnitStatus::CleaningUp;
        if (!static_cast<BinaryResource*>(unit.pResource)->CleanUp()) {
            unit.status = UnitStatus::CleanUpPending;
            return false;
        }
    }
    unit.finishers = 0;
    nn::os::ClearLightEvent(&unit.madeEvent);
    unit.status = UnitStatus::Made;
    return true;
}

/// The allocator marked disposing (it is the current heap meanwhile)
void MarkDisposing(sead::Heap* pAllocator) {
    nn::os::AtomicRef<HeapFlag>(reinterpret_cast<HeapHeader*>(pAllocator)->flags).fetch_or(HeapFlag::Disposing, nn::os::MemoryOrder_Relaxed);
}

/// A set-up kind's made resource finalized with the allocator the current heap
void FinalizeResource(ResourceUnit& unit) {
    if (unit.pResource == nullptr || !IsSetUpKind(unit)) return;
    {
        sead::ScopedCurrentHeapSetter setter(unit.pAllocator);
        MarkDisposing(unit.pAllocator);
        unit.status = UnitStatus::Finalizing;
        static_cast<BinaryResource*>(unit.pResource)->Finalize();
    }
    unit.finishers = 0;
    nn::os::ClearLightEvent(&unit.madeEvent);
}

/// The unit off the manager's cache
void LeaveCache(ResourceMgr& mgr, ResourceUnit& unit) {
    nn::os::LockMutex(&mgr.cacheMutex);
    if (unit.cacheNode.isLinked()) mgr.cache.erase(&unit);
    nn::os::UnlockMutex(&mgr.cacheMutex);
}

}  // namespace

void UnitRing::Clear(u64 value) {
    u64 position = nn::os::AtomicRef<u64>(head).load(nn::os::MemoryOrder_Relaxed);
    const u64 end = nn::os::AtomicRef<u64>(tail).load(nn::os::MemoryOrder_Relaxed);
    for (; position < end; ++position) {
        u64 expected = value;
        if (nn::os::AtomicRef<u64>(GetCell(position).value).compare_exchange_strong(expected, 0, nn::os::MemoryOrder_Relaxed)) return;
    }
}

// ---- a unit's resource let go ----

bool ResourceUnit::LeaveTreeIfUnheld() {
    pPath[pathCapacity - 1] = '\0';
    nn::os::LockMutex(&s_UnitTreeMutex);
    const s32 holding = holders + ((nn::util::ToUnderlying(holdFlags) >> 1) & 1);
    if (holding > 0) return false;   // the engine's: the trees' lock stays taken (it is recursive)
    LeaveTree();
    nn::os::UnlockMutex(&s_UnitTreeMutex);
    return true;
}

bool ResourceUnit::UnloadResource() {
    pPath[pathCapacity - 1] = '\0';
    if (isUnheld == 1) {
        isUnheld = 0;
        s_pResourceMgr->ReleaseUnit(*this);
    }
    if (holders + ((nn::util::ToUnderlying(holdFlags) >> 1) & 1) > 0 || status == UnitStatus::Unloaded) return false;
    engine::WaitJob(loadJob);
    pPackResource = nullptr;
    packHandle.Unload();
    if (loadJob.LoadState() != engine::JobState::Done) {
        if (secondJob.pQueue != nullptr && static_cast<u8>(CancelJob(secondJob.pQueue, &secondJob, false)) == kCancelRunning) {
            s_pResourceMgr->CacheUnit(*this);
            return false;
        }
        switch (status) {
        case UnitStatus::CleanUpPending:
        case UnitStatus::Ready:
        case UnitStatus::SetUpFailed:
            if (pResource == nullptr) {
                status = UnitStatus::Made;
                return false;
            }
            if (!CleanUpResource(*this)) return false;
            [[fallthrough]];
        case UnitStatus::Made:
        case UnitStatus::MakeFailed:
            FinalizeResource(*this);
            break;
        default:
            break;
        }
    }

    status = UnitStatus::Unloaded;
    if (pAllocator == nullptr) return true;
    CancelCount(*this);
    if (NN_UTIL_HAS_ANY(unitFlags, UnitFlag::CountedFirst)) {
        ResourceSource* pCounts = pSource;
        nn::os::AtomicRef<u64>(pCounts->countedSizes[0]).fetch_sub(GetMemorySize(), nn::os::MemoryOrder_Relaxed);
        unitFlags = unitFlags & ~UnitFlag::CountedFirst;
    }
    if (status == UnitStatus::Unloaded) {
        sead::ScopedCurrentHeapSetter setter(pAllocator);
        MarkDisposing(pAllocator);
        const UnitKind madeKind = kind;
        if (pResource != nullptr) pResource->Destroy();
        pResource = nullptr;
        if (madeKind == UnitKind::OwnHeapB && pOwnHeap != nullptr) pOwnHeap->Destroy();
        pOwnHeap = nullptr;
        kind = UnitKind::NoHeap;
    }
    ResourceSource* pHeapSource = pOwner;
    if (pHeapSource != nullptr && pAllocator != nullptr && pHeapSource->pHeap != nullptr &&
        pHeapSource->pHeap->IsInside(pAllocator)) {
        pHeapSource->ReleaseAllocator(&pAllocator, this);
    }
    pAllocator = nullptr;
    return true;
}

bool ResourceUnit::Teardown() {
    pPath[pathCapacity - 1] = '\0';
    if (isUnheld == 1) {
        isUnheld = 0;
        s_pResourceMgr->ReleaseUnit(*this);
    }
    UnitFlag flags = unitFlags;
    if (NN_UTIL_HAS_ANY(flags, UnitFlag::CountedSecond)) {
        ResourceSource* pCounts = pSource;
        nn::os::AtomicRef<u64>(pCounts->countedSizes[1]).fetch_sub(GetMemorySize(), nn::os::MemoryOrder_Relaxed);
        flags = unitFlags & ~UnitFlag::CountedSecond;
        unitFlags = flags;
    }

    // what is left: the status cleared (then marked released), only marked released, or neither
    enum class Settle { Clear, Release, Keep };
    Settle settle = Settle::Keep;
    if (NN_UTIL_HAS_ANY(flags, UnitFlag::KeptUnheld) && NN_UTIL_HAS_ANY(holdFlags, UnitHoldFlag::Kept) && NN_UTIL_HAS_ANY(cacheFlags, UnitCacheFlag::KeepsResource)) {
        // kept with no holder: its resource cleaned up, the unit stays loaded
        if (secondJob.pQueue != nullptr && static_cast<u8>(CancelJob(secondJob.pQueue, &secondJob, false)) == kCancelRunning) {
            cacheFlags = cacheFlags & ~UnitCacheFlag::KeepsResource;
            isReleased = 1;
            return false;
        }
        switch (status) {
        case UnitStatus::None:
            if (loadJob.LoadState() != engine::JobState::Done) break;
            cacheFlags = cacheFlags & ~UnitCacheFlag::KeepsResource;
            settle = Settle::Release;
            break;
        case UnitStatus::CleanUpPending:
            if (pResource == nullptr) {
                status = UnitStatus::Made;
                return false;
            }
            if (!CleanUpResource(*this)) return false;
            FinalizeResource(*this);
            status = UnitStatus::None;
            break;
        case UnitStatus::Failed:
            cacheFlags = cacheFlags & ~UnitCacheFlag::KeepsResource;
            settle = Settle::Clear;
            break;
        case UnitStatus::MakeFailed:
            cacheFlags = cacheFlags & ~UnitCacheFlag::KeepsResource;
            FinalizeResource(*this);
            settle = Settle::Clear;
            break;
        case UnitStatus::Ready:
            if (pResource == nullptr) {
                status = UnitStatus::Made;
                return false;
            }
            if (!CleanUpResource(*this)) return false;
            break;
        case UnitStatus::SetUpFailed:
            cacheFlags = cacheFlags & ~UnitCacheFlag::KeepsResource;
            if (pResource == nullptr) {
                status = UnitStatus::Made;
                return false;
            }
            if (!CleanUpResource(*this)) return false;
            FinalizeResource(*this);
            settle = Settle::Clear;
            break;
        default:
            break;
        }
    } else {
        engine::WaitJob(loadJob);
        pPackResource = nullptr;
        packHandle.Unload();
        if (loadJob.LoadState() == engine::JobState::Done) {
            settle = Settle::Clear;
        } else {
            if (secondJob.pQueue != nullptr && static_cast<u8>(CancelJob(secondJob.pQueue, &secondJob, false)) == kCancelRunning) {
                isReleased = 1;
                return false;
            }
            settle = Settle::Release;
            switch (status) {
            case UnitStatus::CleanUpPending:
            case UnitStatus::Ready:
            case UnitStatus::SetUpFailed:
                if (pResource == nullptr) {
                    status = UnitStatus::Made;
                    return false;
                }
                if (!CleanUpResource(*this)) return false;
                [[fallthrough]];
            case UnitStatus::Made:
            case UnitStatus::MakeFailed:
                FinalizeResource(*this);
                [[fallthrough]];
            case UnitStatus::Read:
            case UnitStatus::Failed:
                settle = Settle::Clear;
                break;
            default:
                break;
            }
        }
    }
    if (settle == Settle::Clear) status = UnitStatus::None;
    if (settle != Settle::Keep) isReleased = 1;

    if (!NN_UTIL_HAS_ANY(treeFlags, UnitTreeFlag::InTree)) {
        unitFlags = unitFlags | UnitFlag::Dropped;
        UnloadResource();
        return true;
    }
    isReleased = 1;
    if (!NN_UTIL_HAS_ANY(unitFlags, UnitFlag::KeptUnheld) || !NN_UTIL_HAS_ANY(holdFlags, UnitHoldFlag::Kept) || !NN_UTIL_HAS_ANY(cacheFlags, UnitCacheFlag::KeepsResource)) return true;
    ResourceSource* pHeapSource = pOwner;
    if (pHeapSource == nullptr || !pHeapSource->units.nodeOf(this)->isLinked()) return true;
    // the newest of its owner's cache
    nn::os::LockMutex(&pHeapSource->mutex);
    if (pHeapSource->unheld.nodeOf(this)->isLinked()) pHeapSource->unheld.erase(this);
    pHeapSource->unheld.pushBack(this);
    nn::os::UnlockMutex(&pHeapSource->mutex);
    return true;
}

// ---- the manager's cache ----

void ResourceMgr::DiscardUnit(ResourceUnit** ppUnit) {
    if (ppUnit == nullptr) return;
    ResourceUnit* pUnit = *ppUnit;
    if (pUnit == nullptr || pUnit->isReleased != 1 || pUnit->status == UnitStatus::Unloaded || pUnit->pTable == nullptr) return;
    if (pUnit->holders + ((nn::util::ToUnderlying(pUnit->holdFlags) >> 1) & 1) > 0) return;
    const UnitFlag flags = pUnit->unitFlags;
    if (NN_UTIL_HAS_ANY(flags, UnitFlag::Dropped)) return;
    pUnit->unitFlags = flags | UnitFlag::Dropped;
    (*ppUnit)->TakeBack();
    (*ppUnit)->LeaveTreeIfUnheld();
    (*ppUnit)->UnloadResource();
    pUnit = *ppUnit;
    if (pUnit != nullptr && pUnit->status == UnitStatus::Unloaded) {
        if (pUnit->pPackResource != nullptr) {
            pUnit->pPackResource = nullptr;
            pUnit->packHandle.Unload();
        }
        const s32 index = GetUnitIndex(pUnit);
        if (index >= 0) units.recycled.Push(static_cast<u32>(index + 1), true);
    }
    *ppUnit = nullptr;
}

void ResourceMgr::CacheUnit(ResourceUnit& unit) {
    nn::os::LockMutex(&cacheMutex);
    cache.pushBack(&unit);
    nn::os::UnlockMutex(&cacheMutex);
}

// ---- a source's cache ----

void ResourceSource::ReleaseAllocator(sead::Heap** ppAllocator, ResourceUnit* pUnit) {
    if (pHeap == nullptr) return;
    nn::os::LockMutex(&mutex);
    // the factory's kind (UnitDesc::heapKind) 1 or 2: the allocator is given back as it is, else as the paged heap it is
    bool isCast = true;
    if (pUnit != nullptr) {
        const u8 heapKind = pUnit->GetHeapKind();
        if (units.nodeOf(pUnit)->isLinked()) units.erase(pUnit);
        if (unheld.nodeOf(pUnit)->isLinked()) unheld.erase(pUnit);
        isCast = heapKind != 2 && heapKind != 1;
    }
    sead::Heap* pReleased = nullptr;
    if (isCast && *ppAllocator != nullptr) pReleased = CastSourcePagedHeap(*ppAllocator);
    if (pReleased == nullptr) pReleased = *ppAllocator;
    freeSize = pReleased->DestroyToParent(kHeapAlignment);
    *ppAllocator = nullptr;
    nn::os::UnlockMutex(&mutex);
}

namespace {

/// The source's flags after a clear of no count found the wanted free size
void MarkWanted(ResourceSource& source, bool isBelowHigh) {
    source.flags = (source.flags & ~ResourceSourceFlag::BelowHigh) | ResourceSourceFlag::HasWanted |
                   (isBelowHigh ? ResourceSourceFlag::BelowHigh : ResourceSourceFlag::None);
}

}  // namespace

s32 ResourceSource::ClearCache(s32 count) {
    const u64 wanted = wantedFree;
    if (count == 0 && wanted == 0) return 0;
    const u64 high = highFree;
    if (NN_UTIL_HAS_ANY(flags, ResourceSourceFlag::CastsHeap)) CastSourceHeap(pHeap);
    nn::os::LockMutex(&mutex);
    ResourceMgr* pMgr = s_pResourceMgr;
    bool isBelowHigh = true;
    s32 dropped = 0;

    if (count < 0) {
        // all of them: the ones still cached off their trees (the others off the cache), then each let go
        nn::os::LockMutex(&s_UnitTreeMutex);
        for (ResourceUnit* pUnit : unheld.robust()) {
            if (pUnit->isReleased == 1) {
                pUnit->LeaveTree();
            } else {
                unheld.erase(pUnit);
            }
        }
        nn::os::UnlockMutex(&s_UnitTreeMutex);
        for (ResourceUnit* pUnit = unheld.popFront(); pUnit != nullptr; pUnit = unheld.popFront()) {
            LeaveCache(*pMgr, *pUnit);
            freeSize = 0;
            pMgr->DiscardUnit(&pUnit);
            ++dropped;
        }
    } else {
        if (count == 0) {
            // the heap's free parts against the marks: done when one has the wanted size
            PagedHeap* pPaged = pHeap != nullptr ? CastSourcePagedHeap(pHeap) : nullptr;
            if (pPaged == nullptr) {
                const u64 free = pHeap->GetMaxAllocatableSize(kHeapAlignment);
                isBelowHigh = free < high;
                if (free >= wanted) {
                    MarkWanted(*this, isBelowHigh);
                    nn::os::UnlockMutex(&mutex);
                    return 0;
                }
            } else {
                HeapHeader* pLocked = reinterpret_cast<HeapHeader*>(pHeap);
                if (NN_UTIL_HAS_ANY(pLocked->flags, HeapFlag::Locked)) nn::os::LockMutex(&pLocked->mutex);
                if (pPaged->pages.empty()) {
                    isBelowHigh = high != 0;
                } else {
                    for (const PagedHeap::Page* pPage : pPaged->pages.reversed()) {
                        const u64 free = pPage->freeSize;
                        isBelowHigh = isBelowHigh && free < high;
                        if (free >= wanted) {
                            if (NN_UTIL_HAS_ANY(pLocked->flags, HeapFlag::Locked)) nn::os::UnlockMutex(&pLocked->mutex);
                            MarkWanted(*this, isBelowHigh);
                            nn::os::UnlockMutex(&mutex);
                            return 0;
                        }
                    }
                }
                if (NN_UTIL_HAS_ANY(pLocked->flags, HeapFlag::Locked)) nn::os::UnlockMutex(&pLocked->mutex);
            }
        }
        // the oldest first: count of them, or (0) until the heap has the wanted size
        for (ResourceUnit* pUnit = unheld.popFront(); pUnit != nullptr; pUnit = unheld.popFront()) {
            nn::os::LockMutex(&s_UnitTreeMutex);
            if ((pUnit->isReleased & 1) == 0) {
                nn::os::UnlockMutex(&s_UnitTreeMutex);
                continue;
            }
            pUnit->LeaveTree();
            nn::os::UnlockMutex(&s_UnitTreeMutex);
            LeaveCache(*pMgr, *pUnit);
            freeSize = 0;
            pMgr->DiscardUnit(&pUnit);
            ++dropped;
            if (count >= 1) {
                if (dropped < count) continue;
                nn::os::UnlockMutex(&mutex);
                return count;
            }
            isBelowHigh = isBelowHigh && freeSize <= high;
            if (freeSize > wanted) {
                MarkWanted(*this, isBelowHigh);
                nn::os::UnlockMutex(&mutex);
                return 0;
            }
        }
    }
    if (count == 0 && wanted != 0) {
        flags = (flags & ~(ResourceSourceFlag::HasWanted | ResourceSourceFlag::BelowHigh)) |
                (isBelowHigh ? ResourceSourceFlag::BelowHigh : ResourceSourceFlag::None);
    }
    nn::os::UnlockMutex(&mutex);
    return count == 0 ? 0 : dropped;
}

bool ResourceSource::Reclaim(u64 size) {
    if (NN_UTIL_HAS_ANY(flags, ResourceSourceFlag::CastsHeap)) CastSourceHeap(pHeap);
    ResourceMgr* pMgr = s_pResourceMgr;
    nn::os::LockMutex(&mutex);
    do {
        ResourceUnit* pUnit = unheld.popFront();
        for (; pUnit != nullptr; pUnit = unheld.popFront()) {
            nn::os::LockMutex(&s_UnitTreeMutex);
            if ((pUnit->isReleased & 1) != 0) break;
            nn::os::UnlockMutex(&s_UnitTreeMutex);
        }
        if (pUnit == nullptr) {
            nn::os::UnlockMutex(&mutex);
            return false;
        }
        pUnit->LeaveTree();
        nn::os::UnlockMutex(&s_UnitTreeMutex);
        LeaveCache(*pMgr, *pUnit);
        freeSize = 0;
        pMgr->DiscardUnit(&pUnit);
    } while (freeSize < size);
    nn::os::UnlockMutex(&mutex);
    return true;
}

}  // namespace engine::res
