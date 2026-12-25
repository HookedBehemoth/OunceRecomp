#pragma once

#include <atomic>
#include <new>

#include "host/host_Fault.h"
#include "host/host_Mutex.h"

namespace host {

/// The registered fault handlers. The list is replaced whole by a registration (one pointer store), and never changed or
/// freed after, so a fault on any thread walks a complete list without a lock
class FaultHandlers {
public:
    constexpr FaultHandlers() = default;

    void Add(FaultHandler handler, uintptr_t data, FaultOrder order) {
        const ScopedLock lock(m_Mutex);
        const List* pOld = m_pList.load(std::memory_order_relaxed);
        const int count = pOld ? pOld->count : 0;
        List* pNew = count < kMost ? new (std::nothrow) List : nullptr;
        if (!pNew) return;
        if (order == FaultOrder::First) pNew->entries[pNew->count++] = {handler, data};
        for (int i = 0; i < count; ++i) pNew->entries[pNew->count++] = pOld->entries[i];
        if (order == FaultOrder::Last) pNew->entries[pNew->count++] = {handler, data};
        m_pList.store(pNew, std::memory_order_release);
    }

    void SetLast(FaultHandler handler, uintptr_t data) {
        if (Entry* pEntry = new (std::nothrow) Entry{handler, data}) m_pLast.store(pEntry, std::memory_order_release);
    }

    FaultAnswer Ask(const Fault& fault) const {
        const List* pList = m_pList.load(std::memory_order_acquire);
        for (int i = 0; pList && i < pList->count; ++i) {
            if (pList->entries[i].handler(fault, pList->entries[i].data) == FaultAnswer::Resume) return FaultAnswer::Resume;
        }
        return FaultAnswer::Pass;
    }

    FaultAnswer AskLast(const Fault& fault) const {
        const Entry* pLast = m_pLast.load(std::memory_order_acquire);
        return pLast ? pLast->handler(fault, pLast->data) : FaultAnswer::Pass;
    }

private:
    static constexpr int kMost = 16;

    struct Entry {
        FaultHandler handler;
        uintptr_t data;
    };
    struct List {
        int count = 0;
        Entry entries[kMost];
    };

    Mutex m_Mutex;
    std::atomic<const List*> m_pList{nullptr};
    std::atomic<const Entry*> m_pLast{nullptr};
};

}  // namespace host
