#pragma once

// The clock of a test: it stands still while a thread of the test works, and goes on to the next one's end of sleep when all
// of them sleep. So a wait of 10 s takes no time, and how busy the PC is changes nothing. It takes the place of the C library's
// clock_gettime (the monotonic clock) and clock_nanosleep in the test's executable, which host::NowNs, host::SleepNs and
// std::chrono::steady_clock come to, and of the waits of host's futexes: a thread that waits for another one or for a time sleeps too.
//
// The clock knows the test's first thread, each test_clock::Thread and those made with Expect. One of them that blocks in another way
// (a read, a join) keeps the clock still: Away says that it does so on purpose.
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <functional>
#include <limits>
#include <mutex>
#include <new>
#include <pthread.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "host/host_Futex.h"
#include "host/host_Thread.h"

namespace test_clock {

constexpr int64_t kNever = std::numeric_limits<int64_t>::max();
/// The clock knows the calling thread
inline thread_local bool t_IsKnown = gettid() == getpid();

struct State {
    std::mutex mutex;
    std::condition_variable moved;
    int64_t now = 1000000000000;
    int threads = 1;   ///< those that the clock waits for
    struct Sleeper {
        int64_t end;
        const void* pWord;   ///< whose wake ends the sleep too; null: none
    };
    std::vector<Sleeper*> sleepers;   ///< with those whose sleep is over, until they run

    /// With the mutex held
    void Move() {
        if (sleepers.empty() || static_cast<int>(sleepers.size()) < threads) return;
        const int64_t next = (*std::min_element(sleepers.begin(), sleepers.end(), [](auto* a, auto* b) { return a->end < b->end; }))->end;
        if (next == kNever) return;
        now = std::max(now, next);
        moved.notify_all();
    }
    /// False: woken before the time was up
    bool Sleep(std::unique_lock<std::mutex>& lock, int64_t end, const void* pWord) {
        Sleeper self{end, pWord};
        sleepers.push_back(&self);
        Move();
        moved.wait(lock, [&] { return now >= self.end; });
        sleepers.erase(std::find(sleepers.begin(), sleepers.end(), &self));
        return self.pWord == pWord;
    }
};
alignas(State) inline unsigned char g_Storage[sizeof(State)];
extern const host::WaitListener kWaits;
inline State& Get() {
    static State* const s_pState = [] {
        // (a child process begins with the one thread that made it)
        pthread_atfork([] { Get().mutex.lock(); }, [] { Get().mutex.unlock(); }, [] {
            const int64_t now = Get().now;
            (new (g_Storage) State)->now = now;
            t_IsKnown = true;
        });
        host::SetWaitListener(&kWaits);
        return new (g_Storage) State;
    }();
    return *s_pState;
}

inline void Join(int count) {
    State& state = Get();
    const std::lock_guard lock(state.mutex);
    state.threads += count;
    state.Move();
}
/// The clock does not wait for this thread meanwhile
struct Away {
    Away() { t_IsKnown = false, Join(-1); }
    ~Away() { Join(1), t_IsKnown = true; }
};
/// The next thread that host starts is known, for good
inline void Expect() {
    Join(1);
    host::SetThreadStartListener([](const char*) { host::SetThreadStartListener(nullptr), t_IsKnown = true; });
}

class Thread {
public:
    explicit Thread(std::function<void()> run) {
        Join(1);
        m_Thread = std::thread([run = std::move(run)] {
            t_IsKnown = true;
            run();
            t_IsKnown = false, Join(-1);
        });
    }
    Thread(Thread&&) = default;
    void Wait() {
        const Away away;
        m_Thread.join();
    }
    void Detach() { m_Thread.detach(); }

private:
    std::thread m_Thread;
};

inline void Sleep(int64_t ns) {
    State& state = Get();
    std::unique_lock lock(state.mutex);
    state.Sleep(lock, state.now + ns, nullptr);
}
inline void SleepMs(int64_t ms) { Sleep(ms * 1000000); }

inline const host::WaitListener kWaits = {
    [](std::atomic<uint32_t>* pWord, uint32_t expected, int64_t deadlineNs, bool* pIsWoken) {
        if (!t_IsKnown) return false;
        State& state = Get();
        std::unique_lock lock(state.mutex);
        *pIsWoken = pWord->load() != expected || !state.Sleep(lock, deadlineNs < 0 ? kNever : deadlineNs, pWord);
        return true;
    },
    [](std::atomic<uint32_t>* pWord) {
        State& state = Get();
        const std::lock_guard lock(state.mutex);
        for (State::Sleeper* pSleeper : state.sleepers) {
            if (pSleeper->pWord == pWord) *pSleeper = {state.now, nullptr};
        }
        state.moved.notify_all();
    },
    [](int64_t, uint64_t) { return false; },
};

}  // namespace test_clock

extern "C" int clock_gettime(clockid_t clock, timespec* pOut) noexcept {
    if (clock != CLOCK_MONOTONIC) return static_cast<int>(syscall(SYS_clock_gettime, clock, pOut));
    test_clock::State& state = test_clock::Get();
    const std::lock_guard lock(state.mutex);
    *pOut = {static_cast<time_t>(state.now / 1000000000), static_cast<long>(state.now % 1000000000)};
    return 0;
}
extern "C" int clock_nanosleep(clockid_t, int, const timespec* pTime, timespec*) {
    test_clock::Sleep(static_cast<int64_t>(pTime->tv_sec) * 1000000000 + pTime->tv_nsec);
    return 0;
}
