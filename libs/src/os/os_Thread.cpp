#include "nn/os/os_Thread.h"

#include <atomic>

#include "guest/guest_CorePlacement.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "os_ObjectState.h"

namespace nn::os {

namespace {

using TlsDestructor = void (*)(u64);

// (AllocateTlsSlot gives the first 16 out, SdkAllocateTlsSlot the others from the last down to 17: the SDK's order)
constexpr u32 kMaxTlsSlots = 32, kGameTlsSlots = 16, kLeastSdkSlot = 17;
constexpr u32 kResultOutOfResource = 0x1203;

/// A thread's values, in a list with the other threads' once it has set one
struct SlotValues {
    std::atomic<u64> values[kMaxTlsSlots]{};
    SlotValues* pNext = nullptr;
    bool isListed = false;
};
constinit thread_local SlotValues t_Slots;

constinit host::Mutex s_SlotMutex;   ///< the list and who has which slot
constinit SlotValues* s_pSlotValues = nullptr;
constinit std::atomic<TlsDestructor> s_Destructors[kMaxTlsSlots]{};   ///< null: the slot is free

/// Takes the thread's values out of the list at its end
struct ListedValues {
    ~ListedValues() {
        const host::ScopedLock lock(s_SlotMutex);
        SlotValues** ppAt = &s_pSlotValues;
        while (*ppAt != &t_Slots) ppAt = &(*ppAt)->pNext;
        *ppAt = t_Slots.pNext;
        t_Slots.isListed = false;
    }
};

void ListValues() {
    static thread_local ListedValues t_Listed;
    (void)&t_Listed;
    const host::ScopedLock lock(s_SlotMutex);
    t_Slots.pNext = s_pSlotValues;
    s_pSlotValues = &t_Slots;
    t_Slots.isListed = true;
}

void NoDestructor(u64) {}   // engine: empty (f_8510abf0)

bool IsFree(u32 slot) { return !s_Destructors[slot].load(std::memory_order_relaxed); }

/// With s_SlotMutex held
void Take(u32 slot, TlsSlot* pOutSlot, TlsDestructor pDestructor) {
    for (SlotValues* pThread = s_pSlotValues; pThread; pThread = pThread->pNext) pThread->values[slot].store(0, std::memory_order_relaxed);
    s_Destructors[slot].store(pDestructor ? pDestructor : NoDestructor, std::memory_order_release);
    pOutSlot->innerValue = slot;
}

}  // namespace

void YieldThread() { host::Yield(); }

s32 GetCurrentCoreNumber() { return guest::t_CorePlacement.GetCore(); }

u64 GetThreadAvailableCoreMask() { return guest::kCoreMask; }

u32 AllocateTlsSlot(TlsSlot* pOutSlot, void (*pDestructor)(u64)) {
    const host::ScopedLock lock(s_SlotMutex);
    u32 slot = 0;
    while (slot < kGameTlsSlots && !IsFree(slot)) ++slot;
    if (slot == kGameTlsSlots) return kResultOutOfResource;
    Take(slot, pOutSlot, pDestructor);
    return 0;
}
u32 SdkAllocateTlsSlot(TlsSlot* pOutSlot, void (*pDestructor)(u64)) {
    const host::ScopedLock lock(s_SlotMutex);
    u32 slot = kMaxTlsSlots - 1;
    while (slot >= kLeastSdkSlot && !IsFree(slot)) --slot;
    if (slot < kLeastSdkSlot) host::Fatal("nn::os::SdkAllocateTlsSlot: all of the SDK's slots are taken");
    Take(slot, pOutSlot, pDestructor);
    return 0;
}

s32 GetUsedTlsSlotCount() {
    const host::ScopedLock lock(s_SlotMutex);
    s32 count = 0;
    for (u32 slot = 0; slot < kGameTlsSlots; ++slot) count += !IsFree(slot);
    return count;
}

void FreeTlsSlot(TlsSlot slot) {
    const host::ScopedLock lock(s_SlotMutex);
    if (slot.innerValue >= kMaxTlsSlots || !s_Destructors[slot.innerValue].exchange(nullptr, std::memory_order_acq_rel)) {
        host::Fatal("nn::os::FreeTlsSlot: slot %u is not allocated", slot.innerValue);
    }
}

u64 GetTlsValue(TlsSlot slot) { return slot.innerValue < kMaxTlsSlots ? t_Slots.values[slot.innerValue].load(std::memory_order_relaxed) : 0; }

void SetTlsValue(TlsSlot slot, u64 value) {
    if (slot.innerValue >= kMaxTlsSlots) return;
    if (!t_Slots.isListed) [[unlikely]] ListValues();
    t_Slots.values[slot.innerValue].store(value, std::memory_order_relaxed);
}

void detail::InvokeTlsDestructors(void (*call)(void (*pDestructor)(u64), u64 value)) {
    // (a destructor may set a value again: five rounds at most, the first also for values of 0, as the SDK)
    for (int round = 0; round < 5; ++round) {
        bool isAny = false;
        for (u32 slot = 0; slot < kMaxTlsSlots; ++slot) {
            const u64 value = t_Slots.values[slot].load(std::memory_order_relaxed);
            if (value == 0 && round > 0) continue;
            isAny = true;
            const TlsDestructor pDestructor = s_Destructors[slot].load(std::memory_order_acquire);
            if (pDestructor && pDestructor != NoDestructor) call(pDestructor, value);
            t_Slots.values[slot].store(0, std::memory_order_relaxed);
        }
        if (!isAny) return;
    }
}

}  // namespace nn::os

/// (games/oot/patches/frame_spine.c: the engine's worker index)
extern "C" uint64_t hos_tls_value(uint32_t slot) { return nn::os::GetTlsValue({slot}); }
