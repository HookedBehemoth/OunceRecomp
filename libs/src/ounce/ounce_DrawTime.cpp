#include "ounce/ounce_DrawTime.h"

#include <atomic>

#include "host/host_Thread.h"

namespace ounce {

namespace {

struct ThreadTime {
    std::atomic<u32> id{0};
    std::atomic<s64> ns{0};
};
constexpr u32 kThreadsMost = 512;
constinit ThreadTime s_Threads[kThreadsMost];
constinit std::atomic<u32> s_ThreadCount{0};
constinit std::atomic<bool> s_IsMeasured{false};

struct Open {
    ThreadTime* pTime = nullptr;   ///< null: none yet, or more threads than are kept
    int depth = 0;
    s64 startNs = 0;
};
constinit thread_local Open t_Open;

}  // namespace

void MeasureDrawTime() { s_IsMeasured.store(true, std::memory_order_relaxed); }

void BeginDrawTime() {
    if (!s_IsMeasured.load(std::memory_order_relaxed)) return;
    if (t_Open.depth++ == 0) t_Open.startNs = host::CurrentThreadCpuNs();
}
void EndDrawTime() {
    if (t_Open.depth == 0 || --t_Open.depth != 0) return;   // (0: begun before it was measured)
    if (!t_Open.pTime) {
        const u32 i = s_ThreadCount.load(std::memory_order_relaxed) < kThreadsMost ? s_ThreadCount.fetch_add(1, std::memory_order_relaxed) : kThreadsMost;
        if (i >= kThreadsMost) return;
        t_Open.pTime = &s_Threads[i];
        t_Open.pTime->id.store(host::CurrentThreadId(), std::memory_order_relaxed);
    }
    t_Open.pTime->ns.fetch_add(host::CurrentThreadCpuNs() - t_Open.startNs, std::memory_order_relaxed);
}

s64 GetDrawTimeNs(u32 threadId) {
    for (const ThreadTime& time : s_Threads) {
        if (time.id.load(std::memory_order_relaxed) == threadId) return time.ns.load(std::memory_order_relaxed);
    }
    return 0;
}

}  // namespace ounce
