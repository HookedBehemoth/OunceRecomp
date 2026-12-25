#include "ounce_StatsAfter.h"

#include <cstdint>

#include "guest/guest_Kernel.h"
#include "guest/guest_Thread.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Thread.h"
#include "ounce/ounce_SettingKeys.h"

namespace ounce {

namespace {

/// For a run that is stopped and does not exit
struct Report {
    int64_t seconds;

    void Run() {
        host::SleepNs(seconds * 1000000000);
        host::Log("stats: after %lld s", static_cast<long long>(seconds));
        guest::Thread::LogAll();
        guest::LogKernelWaiters();
        host::FlushLog();
    }
};

}  // namespace

void StartStatsAfter() {
    static Report s_Report{host::GetSettings().Get(setting::STATS_AFTER)};
    if (s_Report.seconds > 0) host::ThreadRef::StartMethod<&Report::Run>(&s_Report, 0, "stats after");
}

}  // namespace ounce
