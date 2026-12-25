#pragma once

#include <atomic>

#include "host/host_Log.h"
#include "nn/types.h"

namespace nn::fs::detail {

/// Objects behind the handles that the game holds: a place in the table, from 1 on. An object is made with new
template <typename T>
class HandleTable {
public:
    u64 Add(T* pObject) {
        for (u64 i = 0; i < kCapacity; ++i) {
            T* pFree = nullptr;
            if (m_pObjects[i].compare_exchange_strong(pFree, pObject)) return i + 1;
        }
        host::Fatal("fs: more than %d files or folders are open", static_cast<int>(kCapacity));
    }
    T& Get(u64 handle) {
        T* pObject = handle - 1 < kCapacity ? m_pObjects[handle - 1].load(std::memory_order_acquire) : nullptr;
        if (!pObject) host::Fatal("fs: %#llx is no open handle", static_cast<unsigned long long>(handle));
        return *pObject;
    }
    void Delete(u64 handle) {
        T* pObject = &Get(handle);
        m_pObjects[handle - 1].store(nullptr, std::memory_order_release);
        delete pObject;
    }

private:
    static constexpr u64 kCapacity = 4096;

    std::atomic<T*> m_pObjects[kCapacity]{};
};

}  // namespace nn::fs::detail
