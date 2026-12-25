// The shader workers (vk_work.h).
#include "vk_work.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>

#include "vk_internal.h"
#include "os.h"

namespace hsd::work {

struct Ticket {
    std::function<void()> f;
    int cls = -1;        // (the class it is queued in; -1 not queued yet, -2 taken, -3 done; under mu)
    os_thread* worker = nullptr;   // (the background worker running it at the lower priority, which a bump raises; under mu)
};

namespace {

std::mutex mu;
std::condition_variable cv_now, cv_bg;   // (the workers that take only P0; the background ones)
std::condition_variable cv_done;         // (a job finished: run_here's wait for one a worker had taken, and wait's)
std::deque<TicketRef> q[kClasses];   // (newest at the front; a bumped ticket leaves a stale entry behind, skipped)
size_t live[kClasses]{};             // (tickets queued in each class, stale entries not counted)
int running = 0;
int64_t bumped = 0;
std::once_flag once;
int n_workers = 2, bg_cap = 1;

/// The next job a worker may take: P0 first, then P1 and P2 for a background worker (under mu)
TicketRef take(bool background, int& cls) {
    for (int c = 0; c < (background ? kClasses : P0 + 1); c++) {
        while (!q[c].empty()) {
            TicketRef t = std::move(q[c].front());
            q[c].pop_front();
            if (t->cls != c) continue;   // (bumped since)
            t->cls = -2, live[c]--, cls = c;
            return t;
        }
    }
    return nullptr;
}

/// A worker. A background one runs its P1 and P2 jobs at a lower scheduling priority (nice 10), so the game's own threads
/// go first when the machine is busy with a load, and its PW and P0 jobs at the game's; the others take only those
void worker(void* arg) {
    const bool background = arg != nullptr;
    os_thread* const me = os_thread_current();
    bool lowered = false;
    for (;;) {
        TicketRef t;
        int cls = P0;
        {
            std::unique_lock lk(mu);
            (background ? cv_bg : cv_now).wait(lk, [&] { return (t = take(background, cls)) != nullptr; });
            running++;
            if (background) {
                const bool want = cls > P0;
                if (want != lowered && os_thread_set_priority(me, want ? OS_PRIO_LOWEST : OS_PRIO_NORMAL)) lowered = want;
                t->worker = lowered ? me : nullptr;
            }
        }
        std::function<void()> f = std::move(t->f);
        f();
        std::lock_guard lk(mu);
        running--;
        t->worker = nullptr, t->cls = -3;
        cv_done.notify_all();
        if (background) lowered = os_thread_priority(me) == OS_PRIO_LOWEST;   // (a bump may have raised it)
    }
}

void start() {
    std::call_once(once, [] {
        // (half the machine's threads: the game's main, module and executor threads keep the other half; debug.workers=<n>
        // sets the count, for measuring)
        const unsigned hw = (unsigned)std::max(2, os_cpu_count());
        n_workers = (int)std::clamp(hw / 2, 2u, 12u);
        if (const char* v = dbg_value(SET_DBG_WORKERS); v && std::atoi(v) > 0) n_workers = std::clamp(std::atoi(v), 1, 64);
        bg_cap = std::max(1, n_workers / 2);
        for (int i = 0; i < n_workers; i++)
            os_thread_release(os_thread_start(worker, i < bg_cap ? (void*)1 : nullptr, 0, i < bg_cap ? "shader bg" : "shader worker"));
        logf("direct: shader workers: %d (at most %d on work for programs set at the load or speculative)", n_workers, bg_cap);
    });
}

}  // namespace

TicketRef make(std::function<void()> f) {
    auto t = std::make_shared<Ticket>();
    t->f = std::move(f);
    return t;
}

void push(const TicketRef& t, Class c) {
    start();
    {
        std::lock_guard lk(mu);
        if (t->cls != -1) return;
        t->cls = c, live[c]++;
        q[c].push_front(t);
    }
    if (c <= P0) cv_now.notify_one();   // (a background worker takes it too when no other is free)
    cv_bg.notify_one();
}

bool bump(const TicketRef& t, Class to) {
    if (!t) return false;
    {
        std::lock_guard lk(mu);
        if (t->cls == -2 && t->worker) {   // (running at the lower priority: raised to the game's)
            const bool raised = os_thread_set_priority(t->worker, OS_PRIO_NORMAL);
            t->worker = nullptr, bumped += raised;
            return raised;
        }
        if (t->cls < 0 || t->cls <= to) return false;
        live[t->cls]--, live[to]++, bumped++;
        t->cls = to;
        q[to].push_front(t);
    }
    cv_now.notify_one(), cv_bg.notify_one();
    return true;
}

bool run_here(const TicketRef& t) {
    if (!t) return false;
    std::function<void()> f;
    {
        std::unique_lock lk(mu);
        if (t->cls == -1) return false;
        if (t->cls == -2) {   // (a worker has it: wait for it, at the game's priority)
            if (t->worker && os_thread_set_priority(t->worker, OS_PRIO_NORMAL)) t->worker = nullptr;
            cv_done.wait(lk, [&] { return t->cls == -3; });
            return true;
        }
        if (t->cls == -3) return true;
        live[t->cls]--;   // (its queue entry stays behind, skipped by take as a bumped one is)
        t->cls = -2;
        f = std::move(t->f);
    }
    f();
    std::lock_guard lk(mu);
    t->cls = -3;
    cv_done.notify_all();
    return true;
}

bool wait(const TicketRef& t) {
    if (!t) return false;
    bump(t, PW);
    std::unique_lock lk(mu);
    if (t->cls == -1) return false;
    cv_done.wait(lk, [&] { return t->cls == -3; });
    return true;
}

int workers() {
    start();
    return n_workers;
}

size_t queued() {
    std::lock_guard lk(mu);
    return live[PW] + live[P0] + live[P1] + live[P2];
}

size_t pending() {
    std::lock_guard lk(mu);
    return live[PW] + live[P0] + live[P1] + live[P2] + (size_t)running;
}

bool wait_all(int64_t timeout_ns) {
    std::unique_lock lk(mu);
    return cv_done.wait_for(lk, std::chrono::nanoseconds(timeout_ns), [] { return live[PW] + live[P0] + live[P1] + live[P2] + (size_t)running == 0; });
}

void stats(char* out, size_t cap) {
    std::lock_guard lk(mu);
    std::snprintf(out, cap, "PW %zu, P0 %zu, P1 %zu, P2 %zu queued, %d running (of %d workers, %d of them background), %lld bumped", live[PW], live[P0], live[P1],
                  live[P2], running, n_workers, bg_cap, (long long)bumped);
}

}  // namespace hsd::work
