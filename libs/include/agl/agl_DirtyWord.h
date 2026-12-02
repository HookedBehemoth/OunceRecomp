#pragma once

#include <atomic>

#include "nn/os/os_Tick.h"
#include "nn/types.h"

namespace agl {

/// Runs the update of an object that a word's bits say is out of date, once among the threads that want it: the word's
/// top bit is set meanwhile, and another thread waits for it. update(bits). True when it ran here.
template <typename F>
bool UpdateDirty(u32& word, F&& update) {
    constexpr u32 Busy = 1u << 31;
    std::atomic_ref<u32> state(word);
    if (state.load(std::memory_order_acquire) == 0) return false;
    const u32 bits = state.fetch_or(Busy, std::memory_order_acquire);
    if ((bits & ~Busy) == 0) {
        state.store(0);
        return false;
    }
    if ((bits & Busy) != 0) {
        while ((state.load() & Busy) != 0) {
            nn::os::SleepThread(nn::os::ConvertToTimeSpan(nn::os::GetSystemTickFrequency() / 1000000));
        }
        state.store(0);
        return false;
    }
    update(bits);
    state.store(0, std::memory_order_release);
    return true;
}

}  // namespace agl
