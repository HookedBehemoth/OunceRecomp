#include "host/host_Clock.h"

#include <cerrno>
#include <ctime>
#include <sched.h>
#include <sys/prctl.h>

namespace host {

namespace {

/// The kernel's timer slack (50 us by default) is added to every sleep's and every timed wait's end: the game's short
/// sleeps (a 100 us poll) would take half again as long. It is a thread's own, and a new thread inherits it: set for the
/// main thread here, before anything starts one
__attribute__((constructor)) void RemoveTimerSlack() { prctl(PR_SET_TIMERSLACK, 1UL, 0, 0, 0); }

}  // namespace

int64_t NowNs() {
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<int64_t>(now.tv_sec) * 1000000000LL + now.tv_nsec;
}

void SleepNs(int64_t ns) {
    if (ns <= 0) {
        sched_yield();
        return;
    }
    // (relative: a deadline read here could be past at the call, which would then keep the core)
    timespec left{static_cast<time_t>(ns / 1000000000LL), static_cast<long>(ns % 1000000000LL)};
    while (clock_nanosleep(CLOCK_MONOTONIC, 0, &left, &left) == EINTR) {}
}

void Yield() { sched_yield(); }

}  // namespace host
