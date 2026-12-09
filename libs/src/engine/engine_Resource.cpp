// The resource system's handles and the manager's units (texres_load_file, texres_handle_release, f_801b4090,
// f_80387170; the queries f_80383bc0, f_836d7aa0, f_80717dd0, f_801b13c0, f_80387ce0, f_81038b90)
#include "engine/engine_Resource.h"

#include <cstring>

#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Thread.h"
#include "sead/sead_SafeString.h"

namespace engine::res {

UnitRing::Cell& UnitRing::GetCell(u64 position) const {
    return pCells[capacity != 0 ? static_cast<s32>(static_cast<u32>(capacity - 1) & static_cast<u32>(position)) : 0];
}

bool UnitRing::Push(u64 value) {
    std::atomic_ref<u64> position(tail);
    u64 index = position.load(std::memory_order_relaxed);
    for (;;) {
        Cell& cell = GetCell(index);
        std::atomic_ref<u64> sequence(cell.sequence);
        const u64 seen = sequence.load(std::memory_order_acquire);
        if (seen == index) {
            if (!position.compare_exchange_strong(index, index + 1, std::memory_order_relaxed)) continue;
            cell.value = value;
            sequence.store(index + 1, std::memory_order_release);
            engine::WakeWaiters(sequence, cell.sequence);
            return true;
        }
        if (seen < index) {
            const u64 lap = static_cast<u64>(static_cast<s64>(capacity));
            if (index - std::atomic_ref<u64>(head).load(std::memory_order_relaxed) >= lap) return false;
            engine::WaitForChange(sequence, cell.sequence, seen);
        } else if ((seen & BusyBit) != 0) {
            engine::WaitForChange(sequence, cell.sequence, seen);
        }
        index = position.load(std::memory_order_relaxed);
    }
}

s32 ResourceMgr::GetUnitIndex(const ResourceUnit* pUnit) const {
    const s64 offset = reinterpret_cast<s64>(pUnit) - reinterpret_cast<s64>(pUnits);
    if (offset < 0) return -1;
    const s64 end = reinterpret_cast<s64>(pUnits) + static_cast<s64>(unitCount) * static_cast<s64>(sizeof(ResourceUnit));
    if (end <= reinterpret_cast<s64>(pUnit)) return -1;
    return static_cast<s32>(offset / static_cast<s64>(sizeof(ResourceUnit)));
}

void ResourceMgr::ReleaseUnit(Handle& handle) {
    ResourceUnit* pUnit = handle.pUnit;
    if (pUnit == nullptr) return;
    handle.pUnit = nullptr;
    if (std::atomic_ref<s32>(pUnit->users).fetch_sub(1, std::memory_order_relaxed) != 0) return;
    const s32 index = GetUnitIndex(pUnit);
    if (index == -1) return;
    freeUnits.Push(static_cast<u64>(static_cast<s64>(index)) + 1);
}

void Handle::Unload() {
    if ((flags & Flag_Requested) == 0) return;
    flags = static_cast<u8>((flags & ~StateMask) | State_Released);
    if (ticket.pJob != nullptr) {
        WaitTicket(ticket);
        if (pUnit == nullptr) {
            status = Status_NoUnit;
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
    WaitTicket(ticket);
    if (ticket.pQueue != nullptr) ReleaseTicket(ticket);
}

namespace {

u8 LoadByte(const u8& value) { return std::atomic_ref<u8>(const_cast<u8&>(value)).load(std::memory_order_relaxed); }
s32 LoadWord(const s32& value) { return std::atomic_ref<s32>(const_cast<s32&>(value)).load(std::memory_order_relaxed); }

/// A unit's load state that may still be settling: false while it is busy
bool IsStateSettled(const u8& state) {
    const u8 value = LoadByte(state);
    if (value <= ResourceUnit::Load_Done) return true;
    if (value != ResourceUnit::Load_Settling) return false;
    std::atomic_thread_fence(std::memory_order_acquire);
    return true;
}

}  // namespace

void* Handle::Load(const sead::SafeString& path, const LoadArg* pArg, s32* pStatus) {
    if ((flags & Flag_Requested) != 0) {
        // (the game formats the previous and this file's paths here, for a message it does not show)
        if (pUnit != nullptr) pUnit->pPath[pUnit->pathCapacity - 1] = '\0';
        status = Status_Busy;
        if (pStatus != nullptr) *pStatus = Status_Busy;
    } else {
        flags = static_cast<u8>((flags & 0xf0) | Flag_Requested);
        status = Status_None;
        kind = pArg != nullptr ? pArg->kind : LoadArg::Kind_File;
        const SharedLoadArg* pSharedArg =
            pArg != nullptr && pArg->kind == LoadArg::Kind_Shared ? static_cast<const SharedLoadArg*>(pArg) : nullptr;
        ResourceUnit* pShared = pSharedArg != nullptr ? pSharedArg->pShared->pUnit : nullptr;
        if (pShared != nullptr) {
            pUnit = pShared;
            std::atomic_ref<s32>(pShared->holders).fetch_add(1, std::memory_order_relaxed);
            pShared->unk02 = 0;
            status = 2;
            Update(pSharedArg->pHeap);
        } else {
            RequestLoad(s_pResourceMgr, *this, path, pArg);
        }
        if (pStatus != nullptr) *pStatus = status;
    }
    return IsReady() ? pUnit->pResource : nullptr;
}

bool Handle::IsTicketPending() const {
    return ticket.pJob != nullptr && LoadWord(ticket.state) == ResourceTicket::State_Pending;
}

bool Handle::IsUnitSettled() const {
    const ResourceMgr* pMgr = s_pResourceMgr;
    std::atomic_thread_fence(std::memory_order_acquire);
    const uintptr_t thread = static_cast<uintptr_t>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot));
    const ResourceUnit* pLoadUnit = pUnit;
    const bool isLoader = reinterpret_cast<uintptr_t>(pMgr->pLoaderThreadsBegin) <= thread &&
                          thread <= reinterpret_cast<uintptr_t>(pMgr->pLoaderThreadsEnd);
    if (pLoadUnit == nullptr) return true;
    u8 state = LoadByte(pLoadUnit->loadState);
    if (state > ResourceUnit::Load_Done) {
        if (state != ResourceUnit::Load_Settling) return false;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (isLoader) return true;
        state = LoadByte(pLoadUnit->loadState);
    }
    if (isLoader || state == ResourceUnit::Load_Done) return true;
    if ((pLoadUnit->flags04 & ResourceUnit::Flag04_SecondState) != 0) return IsStateSettled(pLoadUnit->secondState);
    return LoadWord(pLoadUnit->status) != ResourceUnit::Status_Reading;
}

bool Handle::IsLoadDone() const {
    if ((flags & (Flag_Requested | Flag_Done)) != Flag_Requested) return false;
    if (IsTicketPending()) return false;
    return IsUnitSettled();
}

bool Handle::IsFailed() const {
    if (IsTicketPending()) return false;
    if ((flags & Flag_Requested) != 0 && !IsUnitSettled()) return false;
    bool isUnitFailed = false;
    if ((flags & Flag_Requested) != 0 && pUnit != nullptr) {
        const u32 unitStatus = static_cast<u32>(LoadWord(pUnit->status));
        isUnitFailed = unitStatus < 0x10 && ((ResourceUnit::FailedStatuses >> unitStatus) & 1) != 0;
    }
    return isUnitFailed || static_cast<u32>(status - 5) < 0xb;
}

bool Handle::IsReady() const {
    if ((flags & Flag_Requested) == 0) return false;
    if (IsTicketPending()) return false;
    if (!IsUnitSettled()) return false;
    if ((flags & Flag_Done) == 0 || pUnit == nullptr) return false;
    const s32 unitStatus = LoadWord(pUnit->status);
    if (unitStatus == ResourceUnit::Status_Ready) return true;
    if (unitStatus != ResourceUnit::Status_Read || pUnit->pResource == nullptr) return false;
    if ((pUnit->flags0c & ResourceUnit::Flag0c_NeedsSetUp) != 0) return (pUnit->flags04 & ResourceUnit::Flag04_SetUp) == 0;
    return true;
}

void Handle::ReportStatus() {
    const char* pPath = "***";
    if (pUnit != nullptr) {
        pUnit->pPath[pUnit->pathCapacity - 1] = '\0';
        pPath = pUnit->pPath;
    }
    switch (status) {
    case 1:
    case 2:
    case 3:
    case 4:
    case Status_Busy: return;
    case 7: break;
    default: s_pResourceListener->OnStatus(status, &pPath, 0); return;
    }
    ResourceSource* pSource = pUnit != nullptr ? pUnit->pSource : nullptr;
    if (pSource == nullptr || (pSource->flags & ResourceSource::Flag_Quiet) == 0) {
        s_pResourceListener->OnStatus(7, &pPath, 0);
        if (pUnit == nullptr || (pSource = pUnit->pSource) == nullptr) return;
    }
    if ((pSource->flags & ResourceSource::Flag_CountsKind) != 0) {
        const char* pName = pSource->pInfo->pName;
        const bool isAudio = std::strncmp(pName, "Audio", 5) == 0 || std::strncmp(pName, "Sound", 5) == 0;
        s_pResourceMgr->failedKinds |= isAudio ? ResourceMgr::Failed_Audio : ResourceMgr::Failed_Other;
    }
    s32 expected = 0;
    std::atomic_ref<s32>(pSource->hasFailed).compare_exchange_strong(expected, 1, std::memory_order_relaxed);
}

void Handle::TakeFailure() {
    if (pUnit != nullptr) {
        const u32 unitStatus = static_cast<u32>(pUnit->status);
        if (unitStatus < 0x10 && ((1u << unitStatus) & ResourceUnit::FailedStatuses) != 0) {
            const u32 why = pUnit->flags0c;
            if ((why & (1u << 8)) != 0) status = 5;
            else if ((why & (1u << 9)) != 0) status = 6;
            else if ((why & (1u << 10)) != 0) status = 9;
            else if ((why & (1u << 11)) != 0) status = 10;
            else if ((why & (1u << 12)) != 0) status = 11;
            else if ((why & (1u << 13)) != 0) status = 12;
            else if ((why & (1u << 14)) != 0) status = 13;
            else if ((why & (1u << 7)) != 0) status = 7;
            else if ((why & (1u << 15)) != 0) status = 14;
            else status = -1;
        }
    }
    if (kind != LoadArg::Kind_Shared) ReportStatus();
    Unload();
}

bool Handle::Update(sead::Heap* pHeap) {
    if ((flags & Flag_Done) != 0) return true;
    if ((flags & (Flag_Requested | State_Released)) != Flag_Requested) return false;
    if (IsTicketPending()) return false;
    if (!IsUnitSettled()) return false;
    std::atomic_thread_fence(std::memory_order_acquire);
    bool isEnded = false;
    if (LoadWord(ticket.state) == ResourceTicket::State_Failed ||
        (pUnit != nullptr && LoadByte(pUnit->loadState) == ResourceUnit::Load_Done)) {
        status = Status_NoUnit;
        isEnded = true;
    } else if (static_cast<u32>(status - 5) < 9 || status == Status_NoUnit) {
        isEnded = true;
    } else {
        if (status == Status_None || pUnit == nullptr) return false;
        switch (LoadWord(pUnit->status)) {
        case 0:
        case ResourceUnit::Status_Reading: return false;
        case ResourceUnit::Status_Read:
        case 10:
        case 11:
        case 13: FinishUnit(*this, pHeap); break;
        case 9: TakeFailure(); break;
        case 12:
        case 15:
            status = Status_UnitFailed;
            isEnded = true;
            break;
        case ResourceUnit::Status_Ready:
            if (status == 4) status = 1;
            if (kind != LoadArg::Kind_Shared) ReportStatus();
            break;
        default: break;
        }
    }
    if (isEnded) {
        if (kind != LoadArg::Kind_Shared) ReportStatus();
        Unload();
    }
    flags |= Flag_Done;
    return true;
}

}  // namespace engine::res
