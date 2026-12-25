// GPU writes copied into guest memory once their submission completes (vk_readback.h).
#include "vk_readback.h"

#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>

#include "os.h"
#include "vk_address_map.h"

namespace hsd {
namespace {

struct Pending {
    uint64_t value;
    std::vector<ReadbackItem> items;
    std::function<void()> then;
};
std::mutex mu;   // (the queue; held while copying, so a drain that returns has copied everything done before it)
std::condition_variable cv;
std::deque<Pending> queue[2];   // (0 = graphics timeline, 1 = async compute timeline)
int64_t st_items = 0, st_bytes = 0, st_subs = 0;

void drain_locked() {
    Mem* last = nullptr;
    for (int qi = 0; qi < 2; qi++) {
        if (queue[qi].empty()) continue;
        const uint64_t done = sync_completed(qi == 1);
        while (!queue[qi].empty() && queue[qi].front().value <= done) {
            Pending& p = queue[qi].front();
            for (const ReadbackItem& it : p.items) {
                if (it.mem != last) mem_invalidate(it.mem), last = it.mem;
                vk::WriteMemory(it.guest, it.src, it.size);
                st_bytes += it.size;
            }
            st_items += (int64_t)p.items.size(), st_subs += !p.items.empty();
            if (p.then) p.then();
            queue[qi].pop_front();
        }
    }
}

void thread_main() {
    for (;;) {
        uint64_t v = 0;
        bool cmp = false;
        {
            std::unique_lock lk(mu);
            cv.wait(lk, [] { return !queue[0].empty() || !queue[1].empty(); });
            if (!queue[0].empty()) v = queue[0].front().value, cmp = false;
            else v = queue[1].front().value, cmp = true;
        }
        if (sync_wait_value(v, 100'000'000, cmp)) {
            std::lock_guard lk(mu);
            drain_locked();
        }
    }
}

}  // namespace

void readback_init() { os_thread_release(os_thread_start([](void*) { thread_main(); }, nullptr, 0, "direct readback")); }

void readback_add(uint64_t value, std::vector<ReadbackItem>&& items, bool on_compute) {
    {
        std::lock_guard lk(mu);
        queue[on_compute ? 1 : 0].push_back({value, std::move(items), {}});
    }
    cv.notify_one();
}
void readback_then(uint64_t value, std::function<void()>&& fn) {
    {
        std::lock_guard lk(mu);
        queue[0].push_back({value, {}, std::move(fn)});
    }
    cv.notify_one();
}

void readback_drain() {
    std::lock_guard lk(mu);
    drain_locked();
}

void readback_stats(char* out, size_t cap, double frames) {
    std::lock_guard lk(mu);
    std::snprintf(out, cap, "readback a frame: %.1f submissions, %.1f items, %.0f bytes copied into guest memory; %zu submissions waiting",
                  st_subs / frames, st_items / frames, st_bytes / frames, queue[0].size() + queue[1].size());
    st_items = st_bytes = st_subs = 0;
}

}  // namespace hsd
