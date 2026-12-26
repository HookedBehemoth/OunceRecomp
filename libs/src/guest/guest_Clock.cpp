#include "guest/guest_Clock.h"

#include "guest_Lifted.h"
#include "host/host_Clock.h"
#include "host/host_Futex.h"

namespace guest {

uint64_t GetTick() {
    static const int64_t s_StartNs = host::NowNs();
    constexpr uint64_t kScale = (kTickFrequencyHz << 32) / 1000000000;
    return static_cast<uint64_t>(static_cast<unsigned __int128>(static_cast<uint64_t>(host::NowNs() - s_StartNs)) * kScale >> 32);
}

void SleepThread(int64_t ns, ReturnAddress caller) { host::SleepForGame(ns, static_cast<uint64_t>(caller)); }

}  // namespace guest

/// The lifted code's MRS CNTPCT_EL0 (a64_rt.c, whose own counts the Switch 1's 19.2 MHz)
extern "C" uint64_t a64_cntpct_host() { return guest::GetTick(); }
