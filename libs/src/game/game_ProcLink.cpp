#include "game/game_ProcLink.h"

#include "engine/engine_Virtual.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Thread.h"

namespace game {

bool IsProcAlive(const void* pProc) {
    const s32 state = *reinterpret_cast<const s32*>(static_cast<const u8*>(pProc) + 0x2c);
    return static_cast<u32>(state - 7) >= 5;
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

bool ProcLink::IsAliveUnlocked() const {
    if (!IsSet() || pHolder->id != id) return false;
    return pHolder->pProc != nullptr && IsProcAlive(pHolder->pProc);
}

bool ProcLink::IsAlive() const {
    if (!IsSet()) return false;
    if (IsProcThread()) return IsAliveUnlocked();
    ProcLinkHolder* pLocked = pHolder;
    nn::os::LockMutex(&pLocked->mutex);
    const bool isAlive = IsAliveUnlocked();
    nn::os::UnlockMutex(&pLocked->mutex);
    return isAlive;
}

void ProcLink::Touch() const {
    if (IsProcThread()) return;
    ProcLinkHolder* pLocked = pHolder;
    nn::os::LockMutex(&pLocked->mutex);
    nn::os::UnlockMutex(&pLocked->mutex);
}

bool ProcLink::CopyFrom(const ProcLink& source) {
    return engine::CallCode<bool>("proc_link_copy", engine::addresses.pProcLinkCopy, this, &source, 0u);
}

void* ProcLink::Acquire(nn::os::MutexType** ppUseLock) {
    *ppUseLock = nullptr;
    const bool isLocked = !IsProcThread();
    ProcLinkHolder* pLocked = pHolder;
    if (isLocked) nn::os::LockMutex(&pLocked->mutex);
    u8 needsUseLock = 0;
    void* pProc =
        engine::CallCode<void*>("proc_link_acquire", engine::addresses.pProcLinkAcquire, this, nullptr, &needsUseLock, 1u);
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

void ProcLink::Release() { engine::CallCode<void>("proc_link_release", engine::addresses.pProcLinkRelease, this); }

}  // namespace game
