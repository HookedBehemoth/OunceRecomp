#include "nn/os/os_Thread.h"

#include <sched.h>

#include <atomic>

#include "nn/os/os_SyncApi.h"

namespace nn::os {

namespace {

constexpr u32 kMaxTlsSlots = 32;
constexpr int kCoreCount = 6;

std::atomic<int32_t> g_slot_used[kMaxTlsSlots];
thread_local u64 t_tls_slots[kMaxTlsSlots]{};
thread_local int t_ideal_core = -2;
thread_local u64 t_core_mask = 0;

int CoreOf(int ideal_core, u64 core_mask) {
    if (core_mask && !(core_mask & (core_mask - 1))) {
        return static_cast<int>(__builtin_ctzll(core_mask) % static_cast<unsigned>(kCoreCount));
    }
    if (ideal_core >= 0 && (!core_mask || ((core_mask >> ideal_core) & 1))) {
        return ideal_core % kCoreCount;
    }
    return core_mask ? static_cast<int>(__builtin_ctzll(core_mask) % static_cast<unsigned>(kCoreCount)) : 0;
}

}  // namespace

void YieldThread() { sched_yield(); }

s32 GetCurrentCoreNumber() { return CoreOf(t_ideal_core, t_core_mask); }

u64 GetThreadAvailableCoreMask() { return (1ULL << kCoreCount) - 1; }

u32 AllocateTlsSlot(TlsSlot* pOutSlot, void (*)(u64)) {
    for (u32 i = 0; i < kMaxTlsSlots; ++i) {
        int32_t expected = 0;
        if (g_slot_used[i].compare_exchange_strong(expected, 1, std::memory_order_acq_rel)) {
            pOutSlot->innerValue = i;
            return 0;
        }
    }
    return 0x2C01;
}

void FreeTlsSlot(TlsSlot slot) {
    if (slot.innerValue < kMaxTlsSlots) g_slot_used[slot.innerValue].store(0, std::memory_order_release);
}

u64 GetTlsValue(TlsSlot slot) {
    return slot.innerValue < kMaxTlsSlots ? t_tls_slots[slot.innerValue] : 0;
}

void SetTlsValue(TlsSlot slot, u64 value) {
    if (slot.innerValue < kMaxTlsSlots) t_tls_slots[slot.innerValue] = value;
}

}  // namespace nn::os

extern "C" {

bool nn_os_tls_alloc(uint32_t* out_slot) {
    nn::os::TlsSlot slot{};
    if (nn::os::AllocateTlsSlot(&slot, nullptr) != 0) return false;
    *out_slot = slot.innerValue;
    return true;
}

void nn_os_tls_free(uint32_t slot) { nn::os::FreeTlsSlot(nn::os::TlsSlot{slot}); }

uint64_t nn_os_tls_get(uint32_t slot) { return nn::os::GetTlsValue(nn::os::TlsSlot{slot}); }

void nn_os_tls_set(uint32_t slot, uint64_t value) { nn::os::SetTlsValue(nn::os::TlsSlot{slot}, value); }

int nn_os_thread_cores(void) { return nn::os::kCoreCount; }

int nn_os_thread_core_of(int ideal_core, uint64_t core_mask) { return nn::os::CoreOf(ideal_core, core_mask); }

void nn_os_thread_set_current_core(int ideal_core, uint64_t core_mask) {
    nn::os::t_ideal_core = ideal_core;
    nn::os::t_core_mask = core_mask;
}

}  // extern "C"
