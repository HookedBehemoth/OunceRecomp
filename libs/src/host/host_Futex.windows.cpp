#include "host_SystemFutex.h"

#include "host/host_Clock.h"
#include "host_Windows.h"

#pragma comment(lib, "synchronization.lib")

// WaitOnAddress sleeps for whole milliseconds, rounded up here (the process asks for 1 ms ticks, host_Clock.windows.cpp)
namespace host {

namespace {

/// False: the time was up
bool WaitFor(std::atomic<uint32_t>* pWord, uint32_t expected, DWORD ms) {
    return WaitOnAddress(pWord, &expected, sizeof(expected), ms) || GetLastError() != ERROR_TIMEOUT;
}

DWORD ToMilliseconds(int64_t ns) { return static_cast<DWORD>((ns + 999999) / 1000000); }

}  // namespace

void SystemWait(std::atomic<uint32_t>* pWord, uint32_t expected) { WaitFor(pWord, expected, INFINITE); }

void SystemWaitTimeout(std::atomic<uint32_t>* pWord, uint32_t expected, int64_t timeoutNs) {
    if (timeoutNs > 0) WaitFor(pWord, expected, ToMilliseconds(timeoutNs));
}

bool SystemWaitUntil(std::atomic<uint32_t>* pWord, uint32_t expected, int64_t deadlineNs) {
    if (deadlineNs < 0) return WaitFor(pWord, expected, INFINITE);
    const int64_t left = deadlineNs - NowNs();
    return left > 0 && WaitFor(pWord, expected, ToMilliseconds(left));
}

void SystemWake(std::atomic<uint32_t>* pWord, int count) {
    if (count == 1) {
        WakeByAddressSingle(pWord);
    } else {
        WakeByAddressAll(pWord);
    }
}

void SystemWakeAll(std::atomic<uint32_t>* pWord) { WakeByAddressAll(pWord); }

}  // namespace host
