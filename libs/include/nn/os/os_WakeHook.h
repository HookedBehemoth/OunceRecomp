#pragma once

namespace nn::os {

/// Called on a thread that has woken from a wait of nn::os, before it looks at what it waited for; nullptr: none.
/// Test-only (ounce::HoldForLoads)
using WakeHook = void (*)();
void SetWakeHook(WakeHook hook);

namespace detail {

extern constinit WakeHook g_pWakeHook;

inline void CallWakeHook() {
    if (const WakeHook hook = __atomic_load_n(&g_pWakeHook, __ATOMIC_ACQUIRE)) hook();
}

}  // namespace detail

}  // namespace nn::os
