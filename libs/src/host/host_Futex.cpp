#include "host_SystemFutex.h"

#include "host/host_Clock.h"
#include "host/host_Futex.h"

namespace host {

namespace {

/// Looks at a held lock before the thread sleeps
constexpr int kSpins = 100;

constinit std::atomic<const WaitListener*> s_pListener{nullptr};

const WaitListener* GetListener() { return s_pListener.load(std::memory_order_acquire); }

}  // namespace

void SetWaitListener(const WaitListener* pListener) { s_pListener.store(pListener, std::memory_order_seq_cst); }

void FutexWait(std::atomic<uint32_t>* pWord, uint32_t expected) {
    const WaitListener* pListener = GetListener();
    bool isWoken = false;
    if (pListener == nullptr || !pListener->Wait(pWord, expected, -1, &isWoken)) SystemWait(pWord, expected);
}

void FutexWaitTimeout(std::atomic<uint32_t>* pWord, uint32_t expected, int64_t timeoutNs) {
    const WaitListener* pListener = GetListener();
    bool isWoken = false;
    if (pListener != nullptr && timeoutNs > 0 && pListener->Wait(pWord, expected, NowNs() + timeoutNs, &isWoken)) return;
    SystemWaitTimeout(pWord, expected, timeoutNs);
}

bool FutexWaitUntil(std::atomic<uint32_t>* pWord, uint32_t expected, int64_t deadlineNs) {
    const WaitListener* pListener = GetListener();
    bool isWoken = false;
    if (pListener != nullptr && pListener->Wait(pWord, expected, deadlineNs, &isWoken)) return isWoken;
    return SystemWaitUntil(pWord, expected, deadlineNs);
}

void FutexWake(std::atomic<uint32_t>* pWord, int count) {
    if (const WaitListener* pListener = GetListener()) pListener->Wake(pWord);
    SystemWake(pWord, count);
}

void FutexWakeAll(std::atomic<uint32_t>* pWord) {
    if (const WaitListener* pListener = GetListener()) pListener->Wake(pWord);
    SystemWakeAll(pWord);
}

void SleepForGame(int64_t ns, uint64_t caller) {
    const WaitListener* pListener = GetListener();
    if (pListener == nullptr || !pListener->Sleep(ns, caller)) SleepNs(ns);
}

void LockWordContended(std::atomic<uint32_t>* pWord) {
    for (int i = 0; i < kSpins; ++i) {
        if (pWord->load(std::memory_order_relaxed) == 0) {
            uint32_t expected = 0;
            if (pWord->compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
                return;
            }
        }
        CpuPause();
    }
    while (pWord->exchange(2, std::memory_order_acquire) != 0) FutexWait(pWord, 2);
}

}  // namespace host
