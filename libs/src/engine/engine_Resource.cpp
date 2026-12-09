// The resource system's handles and the manager's units (texres_handle_release, f_801b4090, f_80387170)
#include "engine/engine_Resource.h"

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

}  // namespace engine::res
