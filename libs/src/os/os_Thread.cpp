#include "nn/os/os_Thread.h"

#include <atomic>

#include "guest/guest_CorePlacement.h"
#include "host/host_Clock.h"

namespace nn::os {

namespace {

constexpr u32 kMaxTlsSlots = 32;
constexpr u32 kResultOutOfResource = 0x2C01;

constinit std::atomic<bool> s_IsSlotUsed[kMaxTlsSlots]{};
constinit thread_local u64 t_SlotValues[kMaxTlsSlots]{};

}  // namespace

void YieldThread() { host::Yield(); }

s32 GetCurrentCoreNumber() { return guest::t_CorePlacement.GetCore(); }

u64 GetThreadAvailableCoreMask() { return guest::kCoreMask; }

u32 AllocateTlsSlot(TlsSlot* pOutSlot, void (*)(u64)) {
    for (u32 i = 0; i < kMaxTlsSlots; ++i) {
        if (s_IsSlotUsed[i].exchange(true, std::memory_order_acq_rel)) continue;
        pOutSlot->innerValue = i;
        return 0;
    }
    return kResultOutOfResource;
}

void FreeTlsSlot(TlsSlot slot) {
    if (slot.innerValue < kMaxTlsSlots) s_IsSlotUsed[slot.innerValue].store(false, std::memory_order_release);
}

u64 GetTlsValue(TlsSlot slot) { return slot.innerValue < kMaxTlsSlots ? t_SlotValues[slot.innerValue] : 0; }

void SetTlsValue(TlsSlot slot, u64 value) {
    if (slot.innerValue < kMaxTlsSlots) t_SlotValues[slot.innerValue] = value;
}

}  // namespace nn::os

/// (games/oot/patches/frame_spine.c: the engine's worker index)
extern "C" uint64_t hos_tls_value(uint32_t slot) { return nn::os::GetTlsValue({slot}); }
