#pragma once

// The clock of a test: it stands still while a thread of the test works, and goes on to the next one's end of sleep when all
// of them sleep. So a wait of 10 s takes no time, and how busy the PC is changes nothing. It takes the place of the C library's
// clock_gettime (the monotonic clock) and clock_nanosleep in the test's executable, which host::NowNs, host::SleepNs and
// std::chrono::steady_clock come to.
//
// A thread that sleeps or lets others wait for it is a test_clock::Thread. One that blocks in another way keeps the clock still:
// Away says that it does so on purpose.
#include <algorithm>
#include <cerrno>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <functional>
#include <mutex>
#include <new>
#include <pthread.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace test_clock {

struct State {
    std::mutex mutex;
    std::condition_variable moved;
    int64_t now = 1000000000000;
    int threads = 1;   ///< those that the clock waits for
    std::vector<int64_t> sleepers;

    /// With the mutex held
    void Move() {
        if (sleepers.empty() || static_cast<int>(sleepers.size()) < threads) return;
        now = std::max(now, *std::min_element(sleepers.begin(), sleepers.end()));
        moved.notify_all();
    }
};
alignas(State) inline unsigned char g_Storage[sizeof(State)];
inline State& Get() {
    static State* const s_pState = [] {
        // (a child process begins with the one thread that made it)
        pthread_atfork([] { Get().mutex.lock(); }, [] { Get().mutex.unlock(); }, [] {
            const int64_t now = Get().now;
            (new (g_Storage) State)->now = now;
        });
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
    Away() { Join(-1); }
    ~Away() { Join(1); }
};

class Thread {
public:
    explicit Thread(std::function<void()> run) {
        Join(1);
        m_Thread = std::thread([run = std::move(run)] {
            run();
            Join(-1);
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
    const int64_t end = state.now + ns;
    state.sleepers.push_back(end);
    state.Move();
    state.moved.wait(lock, [&] { return state.now >= end; });
    state.sleepers.erase(std::find(state.sleepers.begin(), state.sleepers.end(), end));
}
inline void SleepMs(int64_t ms) { Sleep(ms * 1000000); }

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
