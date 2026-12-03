#pragma once

#include <atomic>

#include "engine/engine_Calls.h"
#include "nn/types.h"

// Waiting for a value another thread writes, and waking who waits for it, with the game's own functions: threads of both
// sides wait for the same values. (Without the game's table, in a program without the game, the standard library's)

namespace engine {

/// Returns when the value is no longer the one seen, or earlier
inline void WaitForChange(std::atomic_ref<u64> value, u64& place, u64 seen) {
    const Calls& calls = GetCalls();
    if (calls.atomic_monitor == nullptr) {
        value.wait(seen);
        return;
    }
    const u64 monitor = calls.atomic_monitor(&place);
    if (value.load(std::memory_order_acquire) == seen) calls.atomic_wait(&place, monitor);
}

/// Wakes the threads that wait for the value to change
inline void WakeWaiters(std::atomic_ref<u64> value, u64& place) {
    const Calls& calls = GetCalls();
    if (calls.atomic_notify_all == nullptr) {
        value.notify_all();
    } else {
        calls.atomic_notify_all(&place);
    }
}

}  // namespace engine
