#include "nn/os/os_Futex.h"

#include "os_Futex.h"

namespace nn::os {

namespace {

constexpr usize kTableSize = 256;
std::atomic<u32> s_waitTable[kTableSize] = {};

std::atomic<u32>& TableSlot(const void* pPlace) {
    const uintptr_t addr = reinterpret_cast<uintptr_t>(pPlace);
    return s_waitTable[(addr >> 4) & (kTableSize - 1)];
}

}  // namespace

void WaitForChange(std::atomic_ref<u64> value, u64& place, u64 seen) {
    std::atomic<u32>& seq = TableSlot(&place);
    const u32 q = seq.load(std::memory_order_seq_cst);
    if (value.load(std::memory_order_seq_cst) == seen) {
        detail::FutexWait(&seq, q);
    }
}

void WakeWaiters(u64& place) {
    std::atomic<u32>& seq = TableSlot(&place);
    seq.fetch_add(1u, std::memory_order_seq_cst);
    detail::FutexWakeAll(&seq);
}

}  // namespace nn::os
