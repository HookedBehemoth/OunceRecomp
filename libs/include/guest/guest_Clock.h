#pragma once

#include <cstdint>

#include "guest/guest_Context.h"

namespace guest {

/// The Switch 2's counter (CNTPCT_EL0): 31.25 MHz, 32 ns a tick, from the first look at it. The SDK checks
/// nn::os::GetSystemTickFrequency against it as it starts, and stops otherwise
inline constexpr uint64_t kTickFrequencyHz = 31250000;
inline constexpr int64_t kNsPerTick = 1000000000 / kTickFrequencyHz;

uint64_t GetTick();
/// The game's own look at it (log.tick: by caller)
uint64_t GetTick(ReturnAddress caller);

/// The game's sleeps: 0 or less gives the core to another thread, as each of Horizon's three kinds of yield (every guest
/// thread has a thread of the PC's own). `caller` names it in log.sleep
void SleepThread(int64_t ns, ReturnAddress caller);

}  // namespace guest
