// What a game asks of NVN, and what a quiet one is doing.
//
// Every proc the game gets (nvnDeviceGetProcAddress, nvnBootstrapLoader, the SDK's exports through nvn2_dispatch) is a plain
// host function (runtime/nvn_native.c). With counting on (hostcall.stats, trace, hostcall.slow) the proc table hands out each
// proc's counted entry instead (NV, runtime/patch.h), which comes here first
#include "ounce_CallStatistics.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "guest/guest_Kernel.h"
#include "guest/guest_Thread.h"
#include "guest/guest_Trace.h"
#include "hos.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Thread.h"
#include "ounce/ounce_SettingKeys.h"

namespace ounce {

namespace {

using Hex = unsigned long long;

/// The procs called so far, each once, in their first call's order
constinit std::atomic<HosProc*> s_pProcs[4096]{};
constinit std::atomic<uint32_t> s_ProcCount{0};

/// The last calls: what a stalled thread was doing
struct RecentCall {
    const HosProc* pProc;
    uint32_t threadId;
    uint64_t arguments[4];
    uint64_t caller;
};
constexpr uint32_t kRecentCalls = 256;
constinit RecentCall s_Recent[kRecentCalls]{};
constinit std::atomic<uint32_t> s_RecentCount{0};

/// stats_after=<seconds> (with hostcall.stats): the counts at that time, for a run that is stopped and does not exit
void ReportAfter(void* pSeconds) {
    const int64_t seconds = static_cast<int64_t>(reinterpret_cast<uintptr_t>(pSeconds));
    host::SleepNs(seconds * 1000000000);
    host::Log("stats: after %lld s", static_cast<long long>(seconds));
    guest::Thread::LogAll();
    guest::LogKernelWaiters();
    host::FlushLog();
    ReportCallStatistics();
}

}  // namespace

void ReportCallStatistics() {
    if (!host::GetSettings().Get(setting::HOSTCALL_STATS)) return;
    std::fprintf(stderr, "[hos] NVN procs called:\n");
    for (uint32_t i = 0; i < std::min<uint32_t>(s_ProcCount, std::size(s_pProcs)); ++i) {
        const HosProc* pProc = s_pProcs[i].load(std::memory_order_acquire);
        if (pProc) std::fprintf(stderr, "  %10ld  %s\n", static_cast<long>(pProc->calls), pProc->name);
    }
    const uint32_t end = s_RecentCount, begin = end > kRecentCalls ? end - kRecentCalls : 0;
    std::fprintf(stderr, "[hos] last %u NVN calls (oldest first): thread, call(x0, x1, x2, x3) lr\n", end - begin);
    for (uint32_t i = begin; i < end; ++i) {
        const RecentCall& call = s_Recent[i % kRecentCalls];
        std::fprintf(stderr, "  %6u %s(%#llx, %#llx, %#llx, %#llx) lr %#llx\n", call.threadId, call.pProc->name, static_cast<Hex>(call.arguments[0]),
                     static_cast<Hex>(call.arguments[1]), static_cast<Hex>(call.arguments[2]), static_cast<Hex>(call.arguments[3]),
                     static_cast<Hex>(call.caller));
    }
    std::fflush(stderr);
}

}  // namespace ounce

extern "C" {

int (*hos_proc_hook)(HosProc* p, Ctx* c);

void hos_stats_start(void) {
    const int64_t seconds = host::GetSettings().Get(ounce::setting::STATS_AFTER);
    if (seconds > 0) host::ThreadRef::Start(ounce::ReportAfter, reinterpret_cast<void*>(seconds), 0, "stats after");
}

int hos_proc_counted(HosProc* p, Ctx* c) {
    using namespace ounce;
    if (__atomic_load_n(&p->listed, __ATOMIC_RELAXED) == 0 && __atomic_exchange_n(&p->listed, 1, __ATOMIC_RELAXED) == 0) {   // (C's counters)
        const uint32_t i = s_ProcCount.fetch_add(1, std::memory_order_relaxed);
        if (i < std::size(s_pProcs)) s_pProcs[i].store(p, std::memory_order_release);
    }
    RecentCall& recent = s_Recent[s_RecentCount.fetch_add(1, std::memory_order_relaxed) % kRecentCalls];
    recent.pProc = p;
    recent.threadId = host::CurrentThreadId();
    std::memcpy(recent.arguments, c->x, sizeof(recent.arguments));
    recent.caller = c->x[30];
    const int32_t count = __atomic_add_fetch(&p->calls, 1, __ATOMIC_RELAXED);
    if (guest::IsTracing() && count <= 3) {
        host::Log("hostcall %s(%#llx, %#llx, %#llx, %#llx)", p->name, static_cast<Hex>(c->x[0]), static_cast<Hex>(c->x[1]), static_cast<Hex>(c->x[2]),
                  static_cast<Hex>(c->x[3]));
    }
    return hos_proc_hook ? hos_proc_hook(p, c) : 0;
}

}  // extern "C"
