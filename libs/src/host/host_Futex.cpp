#include "host/host_Futex.h"

namespace host {

namespace {

/// Looks at a held lock before the thread sleeps
constexpr int kSpins = 100;

}  // namespace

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
