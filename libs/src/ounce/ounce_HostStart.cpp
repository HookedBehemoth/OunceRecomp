// What host asks of the runtime, set before anything else of the process runs: host itself calls nothing above it
#include "guest/guest_Crash.h"
#include "guest/guest_Thread.h"
#include "hos.h"
#include "host/host_Crash.h"
#include "host/host_Log.h"
#include "ounce_CallStatistics.h"
#include "ounce_Window.h"

extern "C" void hos_host_start(void) {
    host::SetLogSource({
        .threadName =
            [] {
                const guest::Thread* pSelf = guest::Thread::Current();
                return pSelf ? pSelf->GetName() : "host";
            },
        .frame = [] { return static_cast<int64_t>(hos_vi_present_number()); },
        .showsTimes = [] { return setting_bool(SET_LOG_TIME) != 0; },
    });
    host::SetCrashSource({
        .explainAddress = guest::ExplainCrashAddress,
        .reportThread = guest::LogCrashedThread,
        .afterReport = ounce::ReportCallStatistics,
    });
    host::SetFatalHandler(guest::EndByFatal);
    ounce::SetUpWindow();
}
