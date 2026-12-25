// What host asks of the runtime, set before anything else of the process runs: host itself calls nothing above it
#include "hos.h"
#include "host/host_Crash.h"
#include "host/host_Log.h"
#include "ounce_Window.h"

extern "C" void hos_host_start(void) {
    host::SetLogSource({
        .threadName =
            [] {
                HosThread* pSelf = hos_self();
                return pSelf ? static_cast<const char*>(hos_thread_name(pSelf)) : "host";
            },
        .frame = [] { return static_cast<int64_t>(hos_vi_present_number()); },
        .showsTimes = [] { return setting_bool(SET_LOG_TIME) != 0; },
    });
    host::SetCrashSource({
        .explainAddress = hos_crash_explain,
        .reportThread = hos_crash_thread,
        .afterReport = hos_hostcall_stats,   // (hostcall.stats: the host calls made, and the last 256 of them)
    });
    host::SetFatalHandler([](const char* pWhy) { hos_fatal(nullptr, "%s", pWhy); });
    ounce::SetUpWindow();
}
