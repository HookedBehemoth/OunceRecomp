#include "host_SystemFutex.h"

#include <cerrno>
#include <climits>
#include <ctime>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace host {

namespace {

timespec ToTimespec(int64_t ns) {
    return {static_cast<time_t>(ns / 1000000000LL), static_cast<long>(ns % 1000000000LL)};
}

}  // namespace

void SystemWait(std::atomic<uint32_t>* pWord, uint32_t expected) {
    syscall(SYS_futex, pWord, FUTEX_WAIT_PRIVATE, expected, nullptr, nullptr, 0);
}

void SystemWaitTimeout(std::atomic<uint32_t>* pWord, uint32_t expected, int64_t timeoutNs) {
    if (timeoutNs <= 0) return;
    const timespec timeout = ToTimespec(timeoutNs);
    syscall(SYS_futex, pWord, FUTEX_WAIT_PRIVATE, expected, &timeout, nullptr, 0);
}

bool SystemWaitUntil(std::atomic<uint32_t>* pWord, uint32_t expected, int64_t deadlineNs) {
    const timespec deadline = ToTimespec(deadlineNs >= 0 ? deadlineNs : 0);
    const long result = syscall(SYS_futex, pWord, FUTEX_WAIT_BITSET_PRIVATE, expected, deadlineNs >= 0 ? &deadline : nullptr,
                                nullptr, FUTEX_BITSET_MATCH_ANY);
    return !(result == -1 && errno == ETIMEDOUT);
}

void SystemWake(std::atomic<uint32_t>* pWord, int count) {
    syscall(SYS_futex, pWord, FUTEX_WAKE_PRIVATE, count, nullptr, nullptr, 0);
}

void SystemWakeAll(std::atomic<uint32_t>* pWord) { SystemWake(pWord, INT_MAX); }

}  // namespace host
