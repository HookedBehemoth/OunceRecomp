#pragma once

#include <atomic>
#include <cstdint>

/// The wait on a word in memory, which every lock is made of: host's own (host_Mutex.h) and nn::os', whose objects have
/// the SDK's layouts (libs/src/os). Linux: futexes; Windows: WaitOnAddress.
namespace host {

inline void CpuPause() {
#if defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    __asm__ __volatile__("yield");
#endif
}

/// Sleeps while *pWord is `expected`. It may return early: the caller looks at the word again
void FutexWait(std::atomic<uint32_t>* pWord, uint32_t expected);
/// The same for at most `timeoutNs`; 0 or less returns at once
void FutexWaitTimeout(std::atomic<uint32_t>* pWord, uint32_t expected, int64_t timeoutNs);
/// The same until the clock (NowNs) reaches `deadlineNs`; a negative one is none. False: the time was up
bool FutexWaitUntil(std::atomic<uint32_t>* pWord, uint32_t expected, int64_t deadlineNs);
void FutexWake(std::atomic<uint32_t>* pWord, int count);
void FutexWakeAll(std::atomic<uint32_t>* pWord);

/// A word as a lock: 0 free, 1 held, 2 held and perhaps slept on. An uncontended lock or unlock is one atomic instruction,
/// and an unlock makes a system call only when a thread may sleep
void LockWordContended(std::atomic<uint32_t>* pWord);

inline void LockWord(std::atomic<uint32_t>* pWord) {
    uint32_t expected = 0;
    if (!pWord->compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
        LockWordContended(pWord);
    }
}

inline void UnlockWord(std::atomic<uint32_t>* pWord) {
    if (pWord->fetch_sub(1, std::memory_order_release) != 1) {
        pWord->store(0, std::memory_order_release);
        FutexWake(pWord, 1);
    }
}

}  // namespace host
