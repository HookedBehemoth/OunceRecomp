#include "nn/os/os_Tick.h"

#include "guest/guest_Clock.h"
#include "host/host_Futex.h"

namespace nn::os {

Tick GetSystemTick() { return static_cast<Tick>(guest::GetTick()); }
Tick GetSystemTickForGame(guest::ReturnAddress caller) { return static_cast<Tick>(guest::GetTick(caller)); }

s64 GetSystemTickFrequency() { return guest::kTickFrequencyHz; }
Tick ConvertToTick(s64 timeSpan) { return timeSpan / guest::kNsPerTick; }
s64 ConvertToTimeSpan(Tick tick) { return tick * guest::kNsPerTick; }

void SleepThread(s64 timeSpan) {
    if (timeSpan > 0) host::SleepForGame(timeSpan, reinterpret_cast<u64>(__builtin_return_address(0)));
}

}  // namespace nn::os
