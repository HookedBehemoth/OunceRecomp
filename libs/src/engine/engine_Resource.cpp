// The resource system's handles and the manager's units (engine::res::Handle::Load, engine::res::Handle::Finalize,
// f_801b4090, f_80387170, f_801adf90; the units' ring, free list and pool: f_801ae2a0, f_801aef70, the heap pool's free of
// f_836e4b00; the queries f_80383bc0, f_836d7aa0, f_80717dd0, f_801b13c0, f_80387ce0, f_81038b90; the wait f_8080c610);
// the manager's request (f_80383e80, f_836dc5b0); the resource made of the file (f_80387710) and its memory counted
// (f_801b6540, f_803875b0; the count ring drained: engine::res::DrainResourceCountRing, f_801adae0,
// engine::res::ResourceUnit::CountQueued; the ring's push f_801bd840; the free ring drained f_801b4630; the
// "ClearCaches" job f_836db580); a pool job's handle let go (engine::res::HandleJob::ReleaseHandle); the unit made once
// (f_836e50d0) and its second job (f_836e6ca0, f_836db430); the thread's pack (ThreadContextTable's search and
// f_801b2640; the ThreadLocalArchiveSetter scope f_8080bec0, f_8080bdf0)
#include "engine/engine_Resource.h"

#include <cstring>

#include "engine/engine_Calls.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Thread.h"
#include "sead/sead_SafeString.h"

namespace engine::res {

UnitRing::Cell& UnitRing::GetCell(u64 position) const {
    return pCells[capacity != 0 ? static_cast<s32>(static_cast<u32>(capacity - 1) & static_cast<u32>(position)) : 0];
}

bool UnitRing::Push(u64 value, bool failsWhenFull) {
    if (value == 0) return false;
    nn::os::AtomicRef<u64> position(tail);
    u64 index = position.load(nn::os::MemoryOrder_Relaxed);
    for (;;) {
        Cell& cell = GetCell(index);
        nn::os::AtomicRef<u64> sequence(cell.sequence);
        const u64 seen = sequence.load(nn::os::MemoryOrder_Acquire);
        if (seen == index) {
            if (!position.compare_exchange_strong(index, index + 1, nn::os::MemoryOrder_Relaxed)) continue;
            cell.value = value;
            sequence.store(index + 1, nn::os::MemoryOrder_Release);
            engine::WakeWaiters(sequence, cell.sequence);
            return true;
        }
        if (seen < index) {
            const u64 lap = static_cast<u64>(static_cast<s64>(capacity));
            if (failsWhenFull && index - nn::os::AtomicRef<u64>(head).load(nn::os::MemoryOrder_Relaxed) >= lap) return false;
            engine::WaitForChange(sequence, cell.sequence, seen);
        } else if ((seen & BusyBit) != 0) {
            engine::WaitForChange(sequence, cell.sequence, seen);
        }
        index = position.load(nn::os::MemoryOrder_Relaxed);
    }
}

s32 ResourceMgr::GetUnitIndex(const ResourceUnit* pUnit) const {
    const s64 offset = reinterpret_cast<s64>(pUnit) - reinterpret_cast<s64>(units.pUnits);
    if (offset < 0) return -1;
    const s64 end = reinterpret_cast<s64>(units.pUnits) + static_cast<s64>(units.count) * static_cast<s64>(sizeof(ResourceUnit));
    if (end <= reinterpret_cast<s64>(pUnit)) return -1;
    return static_cast<s32>(offset / static_cast<s64>(sizeof(ResourceUnit)));
}

void ResourceMgr::ReleaseUnit(Handle& handle) {
    ResourceUnit* pUnit = handle.pUnit;
    if (pUnit == nullptr) return;
    handle.pUnit = nullptr;
    ReleaseUnit(*pUnit);
}

void ResourceMgr::ReleaseUnit(ResourceUnit& unit) {
    if (nn::os::AtomicRef<s32>(unit.users).fetch_sub(1, nn::os::MemoryOrder_Relaxed) != 0) return;
    const s32 index = GetUnitIndex(&unit);
    if (index == -1) return;
    freeUnits.Push(static_cast<u64>(static_cast<s64>(index)) + 1);
}

void Handle::Unload() {
    if (!NN_UTIL_HAS_ANY(flags, HandleFlag::Requested)) return;
    flags = (flags & ~HandleFlag::StateMask) | HandleFlag::Released;
    if (ticket.pJob != nullptr) {
        ticket.Wait();
        if (pUnit == nullptr) {
            status = HandleStatus::NoUnit;
            return;
        }
    } else if (pUnit == nullptr) {
        return;
    }
    if (s_pResourceMgr != nullptr) s_pResourceMgr->ReleaseUnit(*this);
}

void Handle::Finalize() {
    Unload();
    if (ticket.pJob == nullptr) return;
    ticket.Wait();
    if (ticket.pQueue != nullptr) ticket.Release();
}

namespace {

uintptr_t GetCurrentThread() { return static_cast<uintptr_t>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot)); }

bool IsLoaderThread(const ResourceMgr* pMgr, uintptr_t thread) {
    return reinterpret_cast<uintptr_t>(pMgr->pLoaderThreadsBegin) <= thread &&
           thread <= reinterpret_cast<uintptr_t>(pMgr->pLoaderThreadsEnd);
}

s32 LoadWord(const s32& value) { return nn::os::AtomicRef<s32>(const_cast<s32&>(value)).load(nn::os::MemoryOrder_Relaxed); }

/// A unit's load state that may still be settling: false while it is busy
bool IsStateSettled(const engine::Job& job) {
    const engine::JobState value = job.LoadState();
    if (value <= engine::JobState::Done) return true;
    if (value != engine::JobState::Settling) return false;
    nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
    return true;
}

}  // namespace

namespace {

constexpr u64 kTagStep = u64{1} << 32;
constexpr u64 kTagMask = 0xffffffff00000000;

}  // namespace

u64* IndexList::Pop() {
    nn::os::AtomicRef<u64> first(head);
    u64 seen = first.load(nn::os::MemoryOrder_Acquire);
    u64 next;
    do {
        if (static_cast<u32>(seen) == None) return nullptr;
        const s32 following = static_cast<s32>(pEntries[static_cast<u32>(seen)]);
        next = ((seen & kTagMask) + kTagStep) | static_cast<u64>(static_cast<s64>(following));
    } while (!first.compare_exchange_strong(seen, next, nn::os::MemoryOrder_AcqRel, nn::os::MemoryOrder_Acquire));
    u64* pEntry = pEntries + static_cast<u32>(seen);
    *pEntry = 0;
    return pEntry;
}

void IndexList::Push(u64* pEntry) {
    nn::os::AtomicRef<u64> first(head);
    u64 seen = first.load(nn::os::MemoryOrder_Acquire);
    u64 next;
    do {
        *reinterpret_cast<u32*>(pEntry) = static_cast<u32>(seen);
        const s64 index = (reinterpret_cast<s64>(pEntry) - reinterpret_cast<s64>(pEntries)) >> 3;
        next = ((seen & kTagMask) + kTagStep) | static_cast<u64>(index);
    } while (!first.compare_exchange_strong(seen, next, nn::os::MemoryOrder_AcqRel, nn::os::MemoryOrder_Acquire));
}

u64 UnitRing::Pop(s32* pRemaining, bool stopsWhenEmpty) {
    nn::os::AtomicRef<u64> position(head);
    u64 index = position.load(nn::os::MemoryOrder_Relaxed);
    for (;;) {
        Cell& cell = GetCell(index);
        nn::os::AtomicRef<u64> sequence(cell.sequence);
        const u64 seen = sequence.load(nn::os::MemoryOrder_Acquire);
        if (seen == index + 1) {
            if (!position.compare_exchange_strong(index, index + 1, nn::os::MemoryOrder_Relaxed)) continue;
            // the cell held while its value is taken
            u64 held = sequence.fetch_or(BusyBit, nn::os::MemoryOrder_Acquire);
            while ((held & BusyBit) != 0) {
                held = sequence.load(nn::os::MemoryOrder_Relaxed);
                while ((held & BusyBit) != 0) {
                    engine::WaitForChange(sequence, cell.sequence, held);
                    held = sequence.load(nn::os::MemoryOrder_Relaxed);
                }
                held = sequence.fetch_or(BusyBit, nn::os::MemoryOrder_Acquire);
            }
            const u64 value = nn::os::AtomicRef<u64>(cell.value).exchange(0, nn::os::MemoryOrder_Relaxed);
            sequence.store(index + static_cast<u64>(static_cast<s64>(capacity)), nn::os::MemoryOrder_Release);
            engine::WakeWaiters(sequence, cell.sequence);
            if (value == 0) continue;
            if (pRemaining != nullptr) *pRemaining = static_cast<s32>(nn::os::AtomicRef<u64>(tail).load(nn::os::MemoryOrder_Relaxed) - index);
            return value;
        }
        if (seen < index + 1) {
            if (stopsWhenEmpty && nn::os::AtomicRef<u64>(tail).load(nn::os::MemoryOrder_Relaxed) == index) {
                if (pRemaining != nullptr) *pRemaining = 0;
                return 0;
            }
            engine::WaitForChange(sequence, cell.sequence, seen);
        } else if ((seen & BusyBit) != 0) {
            engine::WaitForChange(sequence, cell.sequence, seen);
        }
        index = position.load(nn::os::MemoryOrder_Relaxed);
    }
}

namespace {

/// The unit of an entry taken off the pool's list; null for one outside the list
ResourceUnit* GetPoolUnit(const UnitPool& pool, const u64* pEntry) {
    const s64 offset = reinterpret_cast<s64>(pEntry) - reinterpret_cast<s64>(pool.freeList.pEntries);
    if (offset < 0) return nullptr;
    if (reinterpret_cast<s64>(pool.freeList.pEntries) + static_cast<s64>(pool.capacity) * 8 <= reinterpret_cast<s64>(pEntry)) {
        return nullptr;
    }
    const s32 index = static_cast<s32>(offset / 8);
    if (index < 0) return nullptr;
    const u32 unit = static_cast<u32>(pool.count) > static_cast<u32>(index) ? static_cast<u32>(index) & 0x7fffffff : 0;
    if (pool.pUnits == nullptr) return nullptr;
    return pool.pUnits + unit;
}

}  // namespace

ResourceUnit* UnitPool::Take() {
    if (u64* pEntry = freeList.Pop(); pEntry != nullptr) {
        if (ResourceUnit* pUnit = GetPoolUnit(*this, pEntry); pUnit != nullptr) return pUnit;
    }
    // a released unit: once its release job ran, onto the free list
    if (static_cast<u32>(nn::os::AtomicRef<u64>(recycled.tail).load(nn::os::MemoryOrder_Relaxed)) !=
        static_cast<u32>(nn::os::AtomicRef<u64>(recycled.head).load(nn::os::MemoryOrder_Relaxed))) {
        const s32 index = static_cast<s32>(recycled.Pop(nullptr, true)) - 1;
        if (index >= 0) {
            ResourceUnit& unit = pUnits[static_cast<u32>(index) < static_cast<u32>(count) ? static_cast<u32>(index) : 0];
            const engine::JobState state = unit.releaseJob.LoadState();
            if (state > engine::JobState::Done) {
                if (state == engine::JobState::Settling) {
                    nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
                } else if (state != engine::JobState::Running || unit.releaseJob.pThread == nullptr ||
                           reinterpret_cast<uintptr_t>(unit.releaseJob.pThread) != GetCurrentThread()) {
                    nn::os::WaitLightEvent(&unit.releaseJob.doneEvent);
                }
            }
            freeList.Push(freeList.pEntries + static_cast<u32>(index));
        }
    }
    u64* pEntry = freeList.Pop();
    return pEntry != nullptr ? GetPoolUnit(*this, pEntry) : nullptr;
}

bool HeapPool::Free(UnitHeap* pObject) {
    if (freeList.pEntries == nullptr) return false;
    const s64 offset = reinterpret_cast<s64>(pObject) - reinterpret_cast<s64>(pObjects);
    if (offset < 0) return false;
    if (reinterpret_cast<s64>(pObjects) + static_cast<s64>(count) * static_cast<s64>(stride) <= reinterpret_cast<s64>(pObject)) {
        return false;
    }
    const s64 index = stride != 0 ? offset / stride : 0;
    if (static_cast<s32>(index) < 0) return false;
    pObject->Finalize();
    freeList.Push(freeList.pEntries + (static_cast<u64>(index) & 0x7fffffff));
    return true;
}

void* Handle::Load(const sead::SafeString& path, const LoadArg* pArg, HandleStatus* pStatus) {
    if (NN_UTIL_HAS_ANY(flags, HandleFlag::Requested)) {
        // (the game formats the previous and this file's paths here, for a message it does not show)
        if (pUnit != nullptr) pUnit->pPath[pUnit->pathCapacity - 1] = '\0';
        status = HandleStatus::Busy;
        if (pStatus != nullptr) *pStatus = HandleStatus::Busy;
    } else {
        flags = (flags & HandleFlag::KeptMask) | HandleFlag::Requested;
        status = HandleStatus::None;
        kind = pArg != nullptr ? pArg->kind : LoadArgKind::File;
        const SharedLoadArg* pSharedArg =
            pArg != nullptr && pArg->kind == LoadArgKind::Shared ? static_cast<const SharedLoadArg*>(pArg) : nullptr;
        ResourceUnit* pShared = pSharedArg != nullptr ? pSharedArg->pShared->pUnit : nullptr;
        if (pShared != nullptr) {
            pUnit = pShared;
            nn::os::AtomicRef<s32>(pShared->holders).fetch_add(1, nn::os::MemoryOrder_Relaxed);
            pShared->isReleased = 0;
            status = HandleStatus::Shared;
            Update(pSharedArg->pHeap);
        } else {
            s_pResourceMgr->RequestLoad(*this, path, pArg);
        }
        if (pStatus != nullptr) *pStatus = status;
    }
    return IsReady() ? pUnit->pResource : nullptr;
}

bool Handle::IsTicketPending() const {
    return ticket.pJob != nullptr && ticket.LoadState() == engine::JobTicketState::Pending;
}

bool Handle::IsUnitSettled() const {
    const ResourceMgr* pMgr = s_pResourceMgr;
    nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
    const uintptr_t thread = GetCurrentThread();
    const ResourceUnit* pLoadUnit = pUnit;
    const bool isLoader = IsLoaderThread(pMgr, thread);
    if (pLoadUnit == nullptr) return true;
    engine::JobState state = pLoadUnit->loadJob.LoadState();
    if (state > engine::JobState::Done) {
        if (state != engine::JobState::Settling) return false;
        nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
        if (isLoader) return true;
        state = pLoadUnit->loadJob.LoadState();
    }
    if (isLoader || state == engine::JobState::Done) return true;
    if (NN_UTIL_HAS_ANY(pLoadUnit->loadFlags, UnitLoadFlag::SecondState)) return IsStateSettled(pLoadUnit->secondJob);
    return pLoadUnit->LoadStatus() != UnitStatus::Reading;
}

bool Handle::IsLoadDone() const {
    if ((flags & (HandleFlag::Requested | HandleFlag::Done)) != HandleFlag::Requested) return false;
    if (IsTicketPending()) return false;
    return IsUnitSettled();
}

bool Handle::IsFailed() const {
    if (IsTicketPending()) return false;
    if (NN_UTIL_HAS_ANY(flags, HandleFlag::Requested) && !IsUnitSettled()) return false;
    bool isUnitFailed = false;
    if (NN_UTIL_HAS_ANY(flags, HandleFlag::Requested) && pUnit != nullptr) {
        isUnitFailed = IsFailedStatus(pUnit->LoadStatus());
    }
    return isUnitFailed || static_cast<u32>(nn::util::ToUnderlying(status) - 5) < 0xb;   // (NotFound..NoUnit)
}

bool Handle::IsReady() const {
    if (!NN_UTIL_HAS_ANY(flags, HandleFlag::Requested)) return false;
    if (IsTicketPending()) return false;
    if (!IsUnitSettled()) return false;
    if (!NN_UTIL_HAS_ANY(flags, HandleFlag::Done) || pUnit == nullptr) return false;
    return pUnit->IsResourceReady();
}

bool ResourceUnit::IsResourceReady() const {
    const UnitStatus unitStatus = LoadStatus();
    if (unitStatus == UnitStatus::Ready) return true;
    if (unitStatus != UnitStatus::Read || pResource == nullptr) return false;
    if (NN_UTIL_HAS_ANY(unitFlags, UnitFlag::NeedsSetUp)) return !NN_UTIL_HAS_ANY(loadFlags, UnitLoadFlag::SetUp);
    return true;
}

void Handle::ReportStatus() {
    const char* pPath = "***";
    if (pUnit != nullptr) {
        pUnit->pPath[pUnit->pathCapacity - 1] = '\0';
        pPath = pUnit->pPath;
    }
    switch (status) {
    case HandleStatus::Loaded:
    case HandleStatus::Shared:
    case HandleStatus::FirstHolder:
    case HandleStatus::Queued:
    case HandleStatus::Busy: return;
    case HandleStatus::NoMemory: break;
    default: s_pResourceListener->OnStatus(status, &pPath, 0); return;
    }
    ResourceSource* pSource = pUnit != nullptr ? pUnit->pSource : nullptr;
    if (pSource == nullptr || !NN_UTIL_HAS_ANY(pSource->flags, ResourceSourceFlag::Quiet)) {
        s_pResourceListener->OnStatus(HandleStatus::NoMemory, &pPath, 0);
        if (pUnit == nullptr || (pSource = pUnit->pSource) == nullptr) return;
    }
    if (NN_UTIL_HAS_ANY(pSource->flags, ResourceSourceFlag::CountsKind)) {
        const char* pName = pSource->GetHeapInfo()->pName;
        const bool isAudio = std::strncmp(pName, "Audio", 5) == 0 || std::strncmp(pName, "Sound", 5) == 0;
        s_pResourceMgr->failedKinds |= isAudio ? FailedKind::Audio : FailedKind::Other;
    }
    s32 expected = 0;
    nn::os::AtomicRef<s32>(pSource->hasFailed).compare_exchange_strong(expected, 1, nn::os::MemoryOrder_Relaxed);
}

void Handle::TakeFailure() {
    if (pUnit != nullptr) {
        if (IsFailedStatus(pUnit->status)) {
            const UnitFlag why = pUnit->unitFlags;
            if (NN_UTIL_HAS_ANY(why, UnitFlag::NotFound)) status = HandleStatus::NotFound;
            else if (NN_UTIL_HAS_ANY(why, UnitFlag::UnkReason9)) status = HandleStatus::UnkReason9;
            else if (NN_UTIL_HAS_ANY(why, UnitFlag::UnkReason10)) status = HandleStatus::UnitFailed;
            else if (NN_UTIL_HAS_ANY(why, UnitFlag::UnkReason11)) status = HandleStatus::UnkReason11;
            else if (NN_UTIL_HAS_ANY(why, UnitFlag::UnkReason12)) status = HandleStatus::UnkReason12;
            else if (NN_UTIL_HAS_ANY(why, UnitFlag::NoOwnHeap)) status = HandleStatus::NoOwnHeap;
            else if (NN_UTIL_HAS_ANY(why, UnitFlag::UnkReason14)) status = HandleStatus::UnkReason14;
            else if (NN_UTIL_HAS_ANY(why, UnitFlag::NoAllocator)) status = HandleStatus::NoMemory;
            else if (NN_UTIL_HAS_ANY(why, UnitFlag::UnkReason15)) status = HandleStatus::UnkReason15;
            else status = HandleStatus::NoReason;
        }
    }
    if (kind != LoadArgKind::Shared) ReportStatus();
    Unload();
}

bool Handle::Update(UnitHeap* pHeap) {
    if (NN_UTIL_HAS_ANY(flags, HandleFlag::Done)) return true;
    if ((flags & (HandleFlag::Requested | HandleFlag::Released)) != HandleFlag::Requested) return false;
    if (IsTicketPending()) return false;
    if (!IsUnitSettled()) return false;
    nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
    bool isEnded = false;
    if (ticket.LoadState() == engine::JobTicketState::Failed ||
        (pUnit != nullptr && pUnit->loadJob.LoadState() == engine::JobState::Done)) {
        status = HandleStatus::NoUnit;
        isEnded = true;
    } else if (static_cast<u32>(nn::util::ToUnderlying(status) - 5) < 9 || status == HandleStatus::NoUnit) {   // (NotFound..UnkReason14)
        isEnded = true;
    } else {
        if (status == HandleStatus::None || pUnit == nullptr) return false;
        switch (pUnit->LoadStatus()) {
        case UnitStatus::None:
        case UnitStatus::Reading: return false;
        case UnitStatus::Read:
        case UnitStatus::Making:
        case UnitStatus::Made:
        case UnitStatus::SettingUp: FinishUnit(pHeap); break;
        case UnitStatus::Failed: TakeFailure(); break;
        case UnitStatus::MakeFailed:
        case UnitStatus::SetUpFailed:
            status = HandleStatus::UnitFailed;
            isEnded = true;
            break;
        case UnitStatus::Ready:
            if (status == HandleStatus::Queued) status = HandleStatus::Loaded;
            if (kind != LoadArgKind::Shared) ReportStatus();
            break;
        default: break;
        }
    }
    if (isEnded) {
        if (kind != LoadArgKind::Shared) ReportStatus();
        Unload();
    }
    flags = flags | HandleFlag::Done;
    return true;
}

bool Handle::WaitLoad() {
    if (IsTicketPending()) ticket.WaitDone();
    nn::os::AtomicThreadFence(nn::os::MemoryOrder_Acquire);
    ResourceUnit* pLoadUnit = pUnit;
    if (pLoadUnit == nullptr) return true;
    pLoadUnit->pPath[pLoadUnit->pathCapacity - 1] = '\0';
    const ResourceMgr* pMgr = s_pResourceMgr;
    const uintptr_t thread = GetCurrentThread();
    nn::os::WaitLightEvent(&pLoadUnit->loadJob.doneEvent);
    if (IsLoaderThread(pMgr, thread)) {
        engine::WaitJob(pLoadUnit->secondJob);
    } else {
        nn::os::WaitLightEvent(&pLoadUnit->secondJob.doneEvent);
    }
    return true;
}

FileLoadArg::FileLoadArg() : pOwnerName(engine::pEmptyString), pLabel(engine::pEmptyString) {
    pVirtuals = s_FileLoadArgVirtuals;
}

void ResourceMgr::FillRequest(FileLoadArg& request, ResourceMgr** ppPackOwner, const sead::SafeString& path,
                              const LoadArg* pArg, bool checksLoaderThread) {
    bool isFile = true;
    if (pArg != nullptr) {
        if (pArg->kind == LoadArgKind::Owned) {
            const auto& owned = static_cast<const OwnedLoadArg&>(*pArg);
            isFile = false;
            request.settings.pHeap = owned.pHeap;
            request.pOwnerName = owned.pOwnerName;
            request.pLabel = owned.pLabel;
            request.priority = owned.priority;
        } else if (pArg->kind == LoadArgKind::File) {
            const auto& file = static_cast<const FileLoadArg&>(*pArg);
            request.kind = file.kind;
            request.priority = file.priority;
            request.unk0a = file.unk0a;
            request.pOwnerName = file.pOwnerName;
            request.settings = file.settings;
            request.pLabel = file.pLabel;
        } else {
            isFile = false;
        }
    }
    if (request.pLabel[0] == '\0') request.pLabel = path.cstr();

    if (isFile && request.settings.pDevice == nullptr && request.settings.pPack == nullptr) {
        const auto* pPack = static_cast<const Handle*>(GetThreadContext(*ppPackContexts));
        if (pPack == nullptr || !pPack->IsReady()) {
            pPack = nullptr;
            if (request.settings.pPack == nullptr) {
                // the manager's pack, while it has users: one more
                ResourceMgr* pMgr = s_pResourceMgr;
                nn::os::AtomicRef<s32> users(pMgr->packUsers);
                s32 seen = users.load(nn::os::MemoryOrder_Relaxed);
                while (seen != 0) {
                    if (!users.compare_exchange_strong(seen, seen + 1, nn::os::MemoryOrder_Relaxed)) continue;
                    if (seen >= 1) *ppPackOwner = pMgr;
                    break;
                }
                ResourceMgr* pOwner = *ppPackOwner;
                if (pOwner != nullptr && pOwner->packHandle.IsReady()) pPack = &pOwner->packHandle;
            }
        }
        if (pPack != nullptr) request.settings.pPack = pPack;
    }

    if (checksLoaderThread && IsLoaderThread(this, GetCurrentThread())) request.settings.usesSecondQueue = 0;
    bool isListed = false;
    if (checksListedThreads == 1) {
        nn::os::LockMutex(&listedThreadsMutex);
        if (pListedThreads != nullptr) {
            const uintptr_t thread = GetCurrentThread();
            const ThreadList& list = *pListedThreads;
            for (s32 i = 0; i < list.count; ++i) {
                if (reinterpret_cast<uintptr_t>(list.ppThreads[i]) == thread) {
                    isListed = true;
                    break;
                }
            }
        }
        nn::os::UnlockMutex(&listedThreadsMutex);
    }
    request.settings.holds = static_cast<u8>(request.settings.holds & (isListed ? 1 : 0));
}

HandleStatus ResourceMgr::RequestLoad(Handle& handle, const sead::SafeString& path, const LoadArg* pArg) {
    if (pArg != nullptr && pArg->kind == LoadArgKind::Shared) {
        handle.status = HandleStatus::Busy;
        handle.Update(static_cast<const SharedLoadArg*>(pArg)->pHeap);
        return HandleStatus::Busy;
    }

    ResourceMgr* pPackOwner = nullptr;
    FileLoadArg request;
    FillRequest(request, &pPackOwner, path, pArg, true);
    const auto* pPriority = static_cast<const PriorityContext*>(GetThreadContext(*ppPriorityContexts));
    const bool isRaised = pPriority != nullptr && pPriority->depth > 0;
    const auto* pHold = static_cast<const HoldContext*>(GetThreadContext(*ppHoldContexts));
    bool isHeld = false;
    bool isBlocked = false;
    if (pHold != nullptr && pHold->state == 1) {
        for (s32 i = 0; i < threadCount; ++i) {
            if (NN_UTIL_HAS_ANY(ppThreads[i]->flags, engine::JobThreadFlag::Paused)) {
                isBlocked = true;
                break;
            }
        }
        isHeld = true;
    }

    HandleStatus status = HandleStatus::Busy;
    if (isBlocked) {
        handle.status = HandleStatus::Busy;
        handle.Update(request.settings.pHeap);
    } else {
        LoadJobArg job;
        job.pVirtuals = s_LoadJobArgVirtuals;
        job.priority = isRaised || isHeld ? 4 : request.priority;
        job.pThread = pMainThread;
        job.pGroup = &loadJobGroup;
        job.pName = engine::pLoadForSyncJobName;
        job.pHandle = &handle;
        job.pLabel = request.pLabel;
        job.pRequest = &request;
        job.isOwned = pArg != nullptr && pArg->kind == LoadArgKind::Owned;
        engine::JobSubmit submit;
        submit.pJob = reinterpret_cast<uintptr_t>(pMainThread) == GetCurrentThread() ? pMainThreadJob : nullptr;
        submit.pArg = &job;
        submit.pTicket = &handle.ticket;
        engine::SubmitJob(pJobPool, submit);
        // (the game builds two empty 32-byte strings in their places here, for a message it does not make)
        handle.WaitLoad();
        if (!handle.Update(request.settings.pHeap) && (nn::util::ToUnderlying(handle.status) & ~1) == 2) {   // (Shared, FirstHolder)
            handle.Unload();
            handle.status = HandleStatus::Busy;
        }
        pListener->OnRequest(path, request);
        status = handle.status;
    }

    if (pPackOwner != nullptr && nn::os::AtomicRef<s32>(pPackOwner->packUsers).fetch_sub(1, nn::os::MemoryOrder_Relaxed) == 1) {
        pPackOwner->packHandle.Unload();
    }
    return status;
}

void HandleJob::ReleaseHandle() {
    if (!NN_UTIL_HAS_ANY(handle.flags, HandleFlag::Requested)) return;
    handle.flags = (handle.flags & ~HandleFlag::StateMask) | HandleFlag::Released;
    if (handle.ticket.pJob != nullptr) {
        handle.ticket.Wait();
        if (handle.pUnit == nullptr) {
            handle.status = HandleStatus::NoUnit;
            return;
        }
    } else if (handle.pUnit == nullptr) {
        return;
    }
    ResourceUnit* pUnit = handle.pUnit;
    ResourceMgr* pMgr = s_pResourceMgr;
    const uintptr_t thread = GetCurrentThread();
    handle.pUnit = nullptr;
    if (reinterpret_cast<uintptr_t>(pMgr->pMainThread) != thread) {
        LoadJobArg job;
        job.pVirtuals = s_LoadJobArgVirtuals;
        job.priority = 5;
        job.pThread = pMgr->pMainThread;
        job.pGroup = &pMgr->unloadGroup;
        job.tag = reinterpret_cast<u64>(pUnit);
        job.pDoneListener = &pMgr->unloadDoneListener;
        job.pName = engine::pUnloadForSyncJobName;
        job.pLabel = engine::pEmptyString;
        engine::JobSubmit submit;
        submit.pArg = &job;
        engine::SubmitJob(pMgr->pJobPool, submit);
        return;
    }
    ChangeUnitHolders(*pUnit, -1);
    if (pUnit->holders + (NN_UTIL_HAS_ANY(pUnit->holdFlags, UnitHoldFlag::SelfHeld) ? 1 : 0) > 0) return;
    pUnit->pPath[pUnit->pathCapacity - 1] = '\0';
    QueueUnitRelease(*s_pResourceMgr, *pUnit);
}

u64 PagedHeap::GetBlockSize(uintptr_t address) {
    constexpr uintptr_t PageMask = 0xffff;
    nn::os::MutexType* pLock = NN_UTIL_HAS_ANY(flags, HeapFlag::Locked) ? &mutex : nullptr;
    if (pLock != nullptr) nn::os::LockMutex(pLock);
    u64 size;
    const uintptr_t offset = address & PageMask;
    if (offset != 0) {
        const u32 cell = static_cast<u32>(offset >> 12);   // 1..15: the first cell is the page's table
        const u8 cells = *reinterpret_cast<const u8*>(((address & ~PageMask) | (offset >> 13)) + 0x14);
        const u32 count = (cells >> ((cell & 1) * 4)) & 0xf;
        size = count + cell < 0x11 && count != 0 ? u64{count} << 12 : 0;
    } else {
        const Block* const* ppBlock = &pBlocks;
        for (;;) {
            const Block* pBlock = *ppBlock;
            if (pBlock->address > address) {
                ppBlock = &pBlock->pLeft;
            } else if (pBlock->address == address) {
                size = pBlock->size;
                break;
            } else {
                ppBlock = &pBlock->pRight;
            }
        }
    }
    if (pLock != nullptr) nn::os::UnlockMutex(pLock);
    return size;
}

u64 ResourceUnit::GetMemorySize() const {
    if (pAllocator == nullptr) return 0;
    const ResourceSource* pMemoryOwner = pOwner;
    if (pMemoryOwner == nullptr || !NN_UTIL_HAS_ANY(pMemoryOwner->flags, ResourceSourceFlag::PagedHeap)) return pAllocator->GetSize();
    PagedHeap* pHeap = CastPagedHeap(pMemoryOwner->pHeap);
    return pHeap->GetBlockSize(reinterpret_cast<uintptr_t>(pAllocator));
}

void ResourceUnit::CountMemory() {
    ResourceSource* pCounts = pSource;
    UnitFlag flags = unitFlags;
    if (!NN_UTIL_HAS_ANY(flags, UnitFlag::CountedFirst)) {
        const u64 size = GetMemorySize();
        nn::os::AtomicRef<u64>(pCounts->countedSizes[0]).fetch_add(size, nn::os::MemoryOrder_Relaxed);
        flags = unitFlags | UnitFlag::CountedFirst;
        unitFlags = flags;
    }
    if (NN_UTIL_HAS_ANY(flags, UnitFlag::CountedSecond) || (isReleased & 1) != 0) return;
    const u64 size = GetMemorySize();
    nn::os::AtomicRef<u64>(pCounts->countedSizes[1]).fetch_add(size, nn::os::MemoryOrder_Relaxed);
    unitFlags = unitFlags | UnitFlag::CountedSecond;
}

void ResourceMgr::QueueCount(ResourceUnit& unit) {
    const s32 index = GetUnitIndex(&unit);
    if (index == -1) return;
    countUnits.Push(static_cast<u64>(static_cast<s64>(index)) + 1);
}

namespace {

constexpr u32 kMaxNameSteps = 0x400001;   // the engine's bound on a name's walk

/// Whether the source is of the name: any for an empty name or a source without a heap; else its heap's name's
/// bytes up to the bound
bool IsSourceNamed(const ResourceSource& source, const char* pName) {
    if (pName[0] == '\0' || source.pHeap == nullptr) return true;
    const char* pOwn = source.GetHeapInfo()->pName;
    if (pOwn == pName) return true;
    for (u32 left = kMaxNameSteps;; ++pOwn, ++pName) {
        if (*pOwn != *pName) return false;
        if (*pOwn == '\0') return true;
        if (--left == 0) return false;
    }
}

/// The caches of the manager's sources of the tag's name (the quiet ones, or the others) cleared until one lets a unit
/// go; whether one did
bool ClearSourceCaches(ResourceMgr& mgr, const ClearCachesTag& tag, bool isQuiet) {
    for (ResourceSource* pSource : mgr.sources) {
        if ((NN_UTIL_HAS_ANY(pSource->flags, ResourceSourceFlag::Quiet)) != isQuiet) continue;
        if (!IsSourceNamed(*pSource, tag.pName)) continue;
        if (pSource->ClearCache(tag.count) > 0) return true;
    }
    return false;
}

}  // namespace

bool ResourceMgr::DrainCountRing(engine::JobRunMessage::Info& info) {
    CountQueuedUnits();
    return reinterpret_cast<ResourceUnit*>(info.tag)->Teardown();
}

bool ResourceMgr::CountQueuedUnits() {
    for (;;) {
        const s32 index = static_cast<s32>(countUnits.Pop(nullptr, true)) - 1;
        if (index < 0) return true;
        const u32 unit = static_cast<u32>(index) < static_cast<u32>(units.count) ? static_cast<u32>(index) : 0;
        units.pUnits[unit].CountQueued();
    }
}

bool ResourceMgr::ClearCaches(engine::JobRunMessage::Info& info) {
    CountQueuedUnits();
    const ClearCachesTag& tag = *reinterpret_cast<const ClearCachesTag*>(info.tag);
    nn::os::LockMutex(&sourcesMutex);
    if (!ClearSourceCaches(*this, tag, true)) ClearSourceCaches(*this, tag, false);
    nn::os::UnlockMutex(&sourcesMutex);
    return true;
}

void ResourceMgr::DrainFreeUnits() {
    if (static_cast<u32>(nn::os::AtomicRef<u64>(freeUnits.tail).load(nn::os::MemoryOrder_Relaxed)) ==
        static_cast<u32>(nn::os::AtomicRef<u64>(freeUnits.head).load(nn::os::MemoryOrder_Relaxed))) {
        return;
    }
    nn::os::LockMutex(&s_UnitTreeMutex);
    for (;;) {
        const s32 index = static_cast<s32>(freeUnits.Pop(nullptr, true)) - 1;
        if (index < 0) break;
        ResourceUnit& unit = units.pUnits[static_cast<u32>(index) < static_cast<u32>(units.count) ? static_cast<u32>(index) : 0];
        ChangeUnitHolders(unit, nn::os::AtomicRef<s32>(unit.users).exchange(0, nn::os::MemoryOrder_Relaxed));
        if (unit.holders + ((nn::util::ToUnderlying(unit.holdFlags) >> 1) & 1) > 0) continue;
        unit.pPath[unit.pathCapacity - 1] = '\0';
        QueueUnitRelease(*s_pResourceMgr, unit);
    }
    nn::os::UnlockMutex(&s_UnitTreeMutex);
}

bool ResourceUnit::CountQueued() {
    if (pAllocator == nullptr) return true;
    pPath[pathCapacity - 1] = '\0';
    pAllocator->Adjust();
    unitFlags = unitFlags | UnitFlag::Counted;
    CountMemory();
    return true;
}

void ResourceUnit::CountOrQueue(UnitFlag flagsSeen) {
    if (NN_UTIL_HAS_ANY(flagsSeen, UnitFlag::Uncounted)) {
        unitFlags = flagsSeen | UnitFlag::Counted;
    } else if (!NN_UTIL_HAS_ANY(flagsSeen, UnitFlag::Counted) && NN_UTIL_HAS_ANY(flagsSeen, UnitFlag::CountLater)) {
        s_pResourceMgr->QueueCount(*this);
    } else {
        CountMemory();
    }
}

void ResourceUnit::DropHolder() {
    const UnitFlag flags = unitFlags;
    if (!NN_UTIL_HAS_ANY(flags, UnitFlag::Holds)) return;
    nn::os::AtomicRef<s32>(holders).fetch_sub(1, nn::os::MemoryOrder_Relaxed);
    unitFlags = flags & ~UnitFlag::Holds;
}

bool ResourceUnit::MakeResource(UnitHeap* pHeap) {
    if (pResource == nullptr) {
        status = UnitStatus::MakeFailed;
        nn::os::SignalLightEvent(&madeEvent);
        return false;
    }
    BinaryResource* pBinary = CastUnitResource(pResource);
    UnitFlag flags = unitFlags;
    if (pBinary == nullptr || !NN_UTIL_HAS_ANY(flags, UnitFlag::NeedsSetUp)) {
        nn::os::SignalLightEvent(&madeEvent);
        return true;
    }
    UnitHeap* pMakeHeap = kind == UnitKind::OwnHeapB || kind == UnitKind::OwnHeapA ? pOwnHeap : pHeap;
    if (status == UnitStatus::Read) {
        status = UnitStatus::Making;
        pBinary->pHeap = pMakeHeap;
        const bool isMade = pBinary->Create(pBinary->pData, pBinary->size, pAllocator);
        pBinary->pHeap = nullptr;
        flags = unitFlags;
        if (!isMade) {
            CountOrQueue(flags);
            DropHolder();
            status = UnitStatus::MakeFailed;
            nn::os::SignalLightEvent(&madeEvent);
            return false;
        }
    }
    status = UnitStatus::SettingUp;
    auto* pMade = static_cast<BinaryResource*>(pResource);
    bool isReady = pMade != nullptr;
    if (isReady) {
        if (NN_UTIL_HAS_ANY(flags, UnitFlag::NeedsSetUp) && NN_UTIL_HAS_ANY(loadFlags, UnitLoadFlag::SetUp)) {
            pMade->pHeap = pMakeHeap;
            isReady = pMade->SetUp();
            pMade->pHeap = nullptr;
            status = isReady ? UnitStatus::Ready : UnitStatus::SetUpFailed;
            flags = unitFlags;
        } else {
            status = UnitStatus::Ready;
        }
    }
    CountOrQueue(flags);
    if (!isReady) DropHolder();
    nn::os::SignalLightEvent(&madeEvent);
    return isReady;
}

bool ResourceUnit::Make(UnitHeap* pHeap) {
    pPath[pathCapacity - 1] = '\0';
    if (nn::os::AtomicRef<s32>(finishers).fetch_add(1, nn::os::MemoryOrder_Relaxed) > 0) {
        nn::os::WaitLightEvent(&madeEvent);
        const UnitStatus madeStatus = status;
        return madeStatus != UnitStatus::MakeFailed && madeStatus != UnitStatus::SetUpFailed;
    }
    return MakeResource(pHeap);
}

void Handle::FinishUnit(UnitHeap* pHeap) {
    ResourceUnit* pMadeUnit = pUnit;
    if (pMadeUnit == nullptr) {
        if (kind != LoadArgKind::Shared) ReportStatus();
        return;
    }
    if (!pMadeUnit->IsResourceReady()) {
        if (!pMadeUnit->Make(pHeap)) {
            status = HandleStatus::UnitFailed;
            if (kind != LoadArgKind::Shared) ReportStatus();
            Unload();
            return;
        }
    }
    if (status == HandleStatus::Queued) status = HandleStatus::Loaded;
    if (kind != LoadArgKind::Shared) ReportStatus();
}

// ---- the thread's pack ----

void* ThreadContextTable::Find() {
    void* pContext = reinterpret_cast<void*>(nn::os::GetTlsValue(slot));
    if (pContext != nullptr) return pContext;
    const uintptr_t thread = static_cast<uintptr_t>(nn::os::GetTlsValue(pRegistry->threadSlot));
    nn::os::LockMutex(&mutex);
    const ThreadContextNode* pNode = FindNode(thread);
    if (pNode != nullptr) {
        pContext = pNode->pContext;
        if (pContext != nullptr) nn::os::SetTlsValue(slot, reinterpret_cast<uintptr_t>(pContext));
    }
    nn::os::UnlockMutex(&mutex);
    return pContext;
}

const ThreadContextNode* ThreadContextTable::FindNode(uintptr_t thread) const {
    const ThreadContextNode* pNode = pRoot;
    while (pNode != nullptr) {
        if (pNode->thread > thread) {
            pNode = static_cast<const ThreadContextNode*>(pNode->pLess);
        } else if (pNode->thread < thread) {
            pNode = static_cast<const ThreadContextNode*>(pNode->pGreater);
        } else {
            return pNode;
        }
    }
    return nullptr;
}

void ReleaseThreadPack(ThreadContextTable* const* ppPacks) {
    auto* pPack = static_cast<Handle*>((*ppPacks)->Find());
    if (pPack != nullptr && pPack->IsReady()) pPack->Unload();
}

namespace {

/// The thread's pack's shared load argument (priority 1, no owner) of pShared, loaded into the thread's pack
void LoadThreadPack(Handle& pack, const Handle* pShared) {
    SharedLoadArg arg;
    arg.pVirtuals = s_SharedLoadArgVirtuals;
    arg.kind = LoadArgKind::Shared;
    arg.priority = 1;
    arg.unk0a = 1;
    arg.pOwnerName = engine::pEmptyString;
    arg.pShared = pShared;
    arg.pHeap = nullptr;
    const sead::SafeString path(engine::pEmptyString);
    pack.Load(path, &arg, nullptr);
}

}  // namespace

void ThreadPackScope::Enter(const Handle* pPack) {
    if (pMgr != nullptr) return;
    ResourceMgr* pResourceMgr = s_pResourceMgr;
    auto* pCurrent = static_cast<Handle*>(GetThreadContext(*pResourceMgr->ppPackContexts));
    if (pCurrent != nullptr && pCurrent->IsReady()) {
        SharedLoadArg arg;
        arg.pVirtuals = s_SharedLoadArgVirtuals;
        arg.kind = LoadArgKind::Shared;
        arg.priority = 2;
        arg.unk0a = 1;
        arg.pOwnerName = "ThreadLocalArchiveSetter";
        arg.pShared = pCurrent;
        arg.pHeap = nullptr;
        const sead::SafeString path(engine::pEmptyString);
        saved.Load(path, &arg, nullptr);
        ReleaseThreadPack(pResourceMgr->ppPackContexts);
    }
    auto* pPackNow = static_cast<Handle*>(GetThreadContext(*pResourceMgr->ppPackContexts));
    if (!pPackNow->IsReady()) LoadThreadPack(*pPackNow, pPack);
    pMgr = pResourceMgr;
}

void ThreadPackScope::Leave() {
    ResourceMgr* pResourceMgr = pMgr;
    if (pResourceMgr == nullptr) return;
    pMgr = nullptr;
    const HandleFlag savedFlags = saved.flags;
    ReleaseThreadPack(pResourceMgr->ppPackContexts);
    if (!NN_UTIL_HAS_ANY(savedFlags, HandleFlag::Requested)) return;
    auto* pPackNow = static_cast<Handle*>(GetThreadContext(*pResourceMgr->ppPackContexts));
    if (!pPackNow->IsReady()) LoadThreadPack(*pPackNow, &saved);
    saved.Unload();
}

// ---- the second job (an "ARes Compose" thread's) ----

bool ResourceUnit::RunSecondJob() {
    ThreadPackScope scope;
    if (pPackResource != nullptr) scope.Enter(&packHandle);
    Make(nullptr);
    if (pPackResource != nullptr) {
        pPackResource = nullptr;
        packHandle.Unload();
    }
    if (scope.pMgr != nullptr) scope.Leave();
    scope.saved.Finalize();
    return true;
}

bool RunSecondJobOfTag(engine::JobRunMessage::Info& info) { return reinterpret_cast<ResourceUnit*>(info.tag)->RunSecondJob(); }

}  // namespace engine::res
