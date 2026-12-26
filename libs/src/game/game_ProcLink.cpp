#include "game/game_ProcLink.h"

#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Thread.h"

namespace game {

namespace {

/// The holder's lock, which the proc threads do not take
class HolderLock {
public:
    explicit HolderLock(ProcLinkHolder* pHolder) : m_pMutex(IsProcThread() ? nullptr : &pHolder->mutex) {
        if (m_pMutex != nullptr) nn::os::LockMutex(m_pMutex);
    }
    ~HolderLock() {
        if (m_pMutex != nullptr) nn::os::UnlockMutex(m_pMutex);
    }
    HolderLock(const HolderLock&) = delete;
    HolderLock& operator=(const HolderLock&) = delete;

private:
    nn::os::MutexType* m_pMutex;
};

bool IsProcReady(const Proc* pProc) { return pProc->state > 1; }

/// One more or one less of each use's count: from 0 to 0x1fe and round again (0x1ff: not counted)
void CountProcUses(u64& counts, u16 uses, bool isMore) {
    constexpr s32 UseCount = 7;
    constexpr s32 CountBits = 9;
    constexpr u64 CountMask = (1u << CountBits) - 1;
    constexpr u64 CountMax = CountMask - 1;
    nn::os::AtomicRef<u64> ref(counts);
    u64 old = ref.load(nn::os::MemoryOrder_Relaxed);
    u64 next = old;
    do {
        next = old;
        for (s32 i = 0; i < UseCount; ++i) {
            const u64 count = old >> (i * CountBits) & CountMask;
            if ((uses >> i & 1) == 0 || count == CountMask) continue;
            const u64 changed = isMore ? (count == CountMax ? 0 : count + 1) : (count == 0 ? CountMax : count - 1);
            next = (next & ~(CountMask << (i * CountBits))) | changed << (i * CountBits);
        }
        if (next == old) return;
    } while (!ref.compare_exchange_weak(old, next));
}

/// Where the proc is kept whose job the calling thread runs; null: no job thread
Proc** GetJobProcSlot(const gsys::ThreadSystem& system) {
    gsys::JobThreadIds* pJobs = system.pJobThreads;
    if (pJobs == nullptr) return nullptr;
    const auto* pThread =
        reinterpret_cast<const gsys::ThreadObject*>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot));
    if (pThread == nullptr) return nullptr;
    for (s32 core = 0; core < 6; ++core) {
        if (pJobs->coreThreadIds[core] == pThread->id) return &pJobs->pCoreProcs[core];
    }
    return pJobs->extraThreadId == pThread->id ? &pJobs->pExtraProc : nullptr;
}
void SetJobProc(Proc* pProc) {
    if (Proc** ppProc = GetJobProcSlot(*gsys::s_pThreadSystem)) *ppProc = pProc;
}
/// The proc whose job the calling thread runs, or null
Proc* GetJobProc(const gsys::ThreadSystem& system) {
    Proc** ppProc = GetJobProcSlot(system);
    return ppProc != nullptr ? *ppProc : nullptr;
}

/// Whether the target comes before the proc in the procs' orders (isBefore), or after it, at any distance
bool IsProcOrderedOneWay(const gsys::ThreadSystem& system, const Proc& proc, const Proc* pTarget, bool isBefore) {
    for (u32 i = 0; i < proc.orders.count; ++i) {
        const gsys::ProcOrder& order = system.procOrders.get(proc.orders.Get(i));
        if ((isBefore ? order.pSecond : order.pFirst) != &proc) continue;
        const Proc* pOther = isBefore ? order.pFirst : order.pSecond;
        if (pOther == nullptr) continue;
        if (pOther == pTarget || IsProcOrderedOneWay(system, *pOther, pTarget, isBefore)) return true;
    }
    return false;
}

bool IsProcOrdered(gsys::ThreadSystem& system, const Proc& proc, const Proc* pTarget) {
    const bool isLocked = !IsProcThread();
    if (isLocked) nn::os::LockMutex(&system.procOrderMutex);
    const bool isOrdered = IsProcOrderedOneWay(system, proc, pTarget, true) || IsProcOrderedOneWay(system, proc, pTarget, false);
    if (isLocked) nn::os::UnlockMutex(&system.procOrderMutex);
    return isOrdered;
}

}  // namespace

bool IsProcAlive(const Proc* pProc) {
    return static_cast<u32>(pProc->state - 7) >= 5;
}

bool IsProcThread() {
    const gsys::ThreadSystem& system = *gsys::s_pThreadSystem;
    const auto* pThread =
        reinterpret_cast<const gsys::ThreadObject*>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot));
    if (pThread == nullptr || pThread->kind != gsys::ThreadObject::Kind_Unk10) return false;
    const u32 id = pThread->id;
    s32 index = system.procThreadStart;
    for (u32 left = system.procThreadCount; left != 0; --left, ++index) {
        const s32 wrap = index < system.procThreadCapacity ? 0 : system.procThreadCapacity;
        if (system.pProcThreadIds[index - wrap] == id) return true;
    }
    if (id == system.mainThreadId) return true;
    const gsys::JobThreadIds* pJobs = system.pJobThreads;
    if (pJobs == nullptr) return false;
    for (const u32 jobId : pJobs->coreThreadIds) {
        if (jobId == id) return true;
    }
    return pJobs->extraThreadId == id;
}

bool IsProcOpen(const Proc& proc) {
    gsys::ThreadSystem& system = *gsys::s_pThreadSystem;
    const gsys::ProcStep step = system.procStep;
    if (step.kind != gsys::ProcStepKind::Group || step.phase == gsys::ProcStep::None || step.group == gsys::ProcStep::None) return true;
    const Proc* const pUser = GetJobProc(system);
    if (pUser == nullptr) return false;
    return pUser == &proc || proc.GetJob(step.phase, step.group) == nullptr ||
           IsProcOrdered(system, *pUser, &proc);
}

Proc* GetOrderedAfter(const Proc& proc, u32 i) {
    const gsys::ProcOrder& order = gsys::s_pThreadSystem->procOrders.get(proc.orders.Get(i));
    return order.pFirst == &proc ? order.pSecond : nullptr;
}

ProcJobScope::ProcJobScope(Proc& proc) { SetJobProc(&proc); }
ProcJobScope::~ProcJobScope() { SetJobProc(nullptr); }

bool ProcLinkHolder::EndUse(s32 use) {
    const u64 mask = u64{0x1ff} << (use * 9);
    nn::os::AtomicRef<u64> counts(useCounts);
    u64 old = counts.load(nn::os::MemoryOrder_Relaxed);
    do {
        if ((old & mask) == mask) return true;
        if ((old & mask) != 0) return false;
    } while (!counts.compare_exchange_weak(old, old | mask));
    return true;
}

ProcStateLock::ProcStateLock() : m_IsTaken(!IsProcThread()) {
    if (m_IsTaken) nn::os::LockMutex(&gsys::s_pThreadSystem->procStateMutex);
}
ProcStateLock::~ProcStateLock() {
    if (m_IsTaken) nn::os::UnlockMutex(&gsys::s_pThreadSystem->procStateMutex);
}

void QueueProcState(Proc& proc) {
    gsys::ThreadSystem& system = *gsys::s_pThreadSystem;
    nn::os::LockMutex(&system.procStateMutex);
    const s32 list = system.procStateList;
    const bool isQueued = NN_UTIL_HAS_ALL(proc.queueFlags, ProcQueueFlag::Queued);
    const bool isSecond = NN_UTIL_HAS_ALL(proc.queueFlags, ProcQueueFlag::Second);
    if (system.pStateProc != &proc && !(isQueued && isSecond == (list != 0))) {
        if (isQueued) {
            system.procStateLists[isSecond ? 1 : 0].erase(&proc);
        } else if (isSecond) {
            system.procStateLists[2].erase(&proc);
        }
        system.procStateLists[static_cast<u32>(list) < 2 ? list : 0].pushBack(&proc);
        proc.queueFlags = (proc.queueFlags & ~ProcQueueFlag::Second) | ProcQueueFlag::Queued |
                          (list != 0 ? ProcQueueFlag::Second : ProcQueueFlag::None);
    }
    nn::os::UnlockMutex(&system.procStateMutex);
}

bool ProcLink::IsAliveUnlocked() const {
    if (!IsSet() || pHolder->id != id) return false;
    return pHolder->pProc != nullptr && IsProcAlive(pHolder->pProc);
}

bool ProcLink::IsAlive() const {
    if (!IsSet()) return false;
    const HolderLock lock(pHolder);
    return IsAliveUnlocked();
}

void ProcLink::Touch() const { const HolderLock lock(pHolder); }

bool ProcLink::SetProc(Proc* pNew, u16 newUses) {
    if (pNew != nullptr && id == pNew->id && pHolder == pNew->pHolder && uses == newUses && (unk15 & 1) == 0) return IsAlive();
    if (IsSet()) Release();
    if (pNew == nullptr) return false;
    ProcLinkHolder* const pNewHolder = nn::os::AtomicRef<ProcLinkHolder*>(pNew->pHolder).load(nn::os::MemoryOrder_Acquire);
    if (pNewHolder == nullptr || !IsProcAlive(pNew)) return false;
    pHolder = pNewHolder;
    unk15 = 0;
    id = pNew->id;
    if (newUses != 0) {
        CountProcUses(pNewHolder->useCounts, newUses, true);
        uses = newUses;
    }
    return true;
}

bool ProcLink::CopyFrom(const ProcLink& source, u16 newUses) {
    if (this == &source) return true;
    if (source.unk14 == 1 && (unk14 & 1) == 0) return false;
    if (id == source.id && pHolder == source.pHolder && unk15 == source.unk15 && uses == newUses) return true;
    if (IsSet()) Release();
    if (source.pHolder == nullptr) return false;
    const HolderLock lock(source.pHolder);
    return SetProc(source.IsAliveUnlocked() ? source.pHolder->pProc : nullptr, newUses);
}

void ProcLink::Release() {
    if ((unk15 & 1) != 0 || uses != 0) {
        if (pHolder == nullptr) {
            unk15 = 0;
            uses = 0;
        } else {
            const HolderLock lock(pHolder);
            const bool isAlive = IsAliveUnlocked();
            if ((unk15 & 1) != 0) {
                if (isAlive || (pHolder->unk58 == 1 && pHolder->id == id)) pHolder->unk4c = 0;
                unk15 = 0;
            }
            if (uses != 0) {
                if (isAlive) CountProcUses(pHolder->useCounts, uses, false);
                uses = 0;
            }
        }
    }
    id = NoId;
}

Proc* ProcLink::TakeProc(Proc* pUser, u8* pNeedsUseLock) {
    gsys::ThreadSystem& system = *gsys::s_pThreadSystem;
    const gsys::ProcStep step = system.procStep;
    if (step.kind != gsys::ProcStepKind::Group && step.kind != gsys::ProcStepKind::Single) {
        const HolderLock lock(pHolder);
        if (!IsAliveUnlocked() || !IsProcReady(pHolder->pProc)) return nullptr;
        *pNeedsUseLock = 1;
        return pHolder->pProc;
    }
    *pNeedsUseLock = 0;
    if (pUser == nullptr) pUser = GetJobProc(system);
    const HolderLock lock(pHolder);
    if (!IsAliveUnlocked()) return nullptr;
    Proc* const pProc = pHolder->pProc;
    if (pProc == pUser) return pProc;
    if (!IsProcReady(pProc)) return nullptr;
    const bool isGroup = step.kind == gsys::ProcStepKind::Group && step.phase != gsys::ProcStep::None && step.group != gsys::ProcStep::None;
    if (!isGroup || pProc->GetJob(step.phase, step.group) == nullptr) return pProc;
    return pUser != nullptr && IsProcOrdered(system, *pUser, pProc) ? pProc : nullptr;
}

Proc* ProcLink::TakeProcWithoutUse(Proc* pUser) {
    if (!IsSet()) return nullptr;
    const HolderLock lock(pHolder);
    u8 needsUseLock = 0;
    Proc* const pProc = TakeProc(pUser, &needsUseLock);
    return needsUseLock == 0 ? pProc : nullptr;
}

Proc* ProcLink::Acquire(nn::os::MutexType** ppUseLock) {
    *ppUseLock = nullptr;
    const bool isLocked = !IsProcThread();
    ProcLinkHolder* pLocked = pHolder;
    if (isLocked) nn::os::LockMutex(&pLocked->mutex);
    u8 needsUseLock = 0;
    Proc* pProc = TakeProc(nullptr, &needsUseLock);
    if (pProc != nullptr && (needsUseLock & 1) != 0) {
        if (isLocked) nn::os::UnlockMutex(&pLocked->mutex);
        ProcLinkHolder* pUser = pHolder;
        if (pUser == nullptr) return nullptr;
        nn::os::LockMutex(&pUser->useMutex);
        *ppUseLock = &pUser->useMutex;
        return pProc;
    }
    if (pHolder == nullptr) pProc = nullptr;
    if (isLocked) nn::os::UnlockMutex(&pLocked->mutex);
    return pProc;
}

ProcHandle::ProcHandle(const ProcLink& link, const void* pType) {
    if (!link.IsSet()) return;
    const HolderLock lock(link.pHolder);
    if (!link.IsAliveUnlocked()) return;
    Proc* const pLinked = link.pHolder->pProc->Cast(pType);
    if (pLinked == nullptr || pLinked->state < 2 || pLinked->state > 6) return;
    if (!IsProcThread()) {
        nn::os::AtomicRef<s32> count(pLinked->handleCount);
        s32 old = count.load(nn::os::MemoryOrder_Relaxed);
        do {
            if (old == Proc::NoHandles) return;
        } while (!count.compare_exchange_weak(old, old + 1));
        m_IsCounted = true;
    }
    m_pProc = pLinked;
}

ProcHandle::~ProcHandle() {
    if (m_IsCounted && m_pProc->handleCount > 0) nn::os::AtomicRef<s32>(m_pProc->handleCount).fetch_sub(1);
}

}  // namespace game
