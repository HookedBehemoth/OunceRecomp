#include "ounce_HostStart.h"

#include "guest/guest_Crash.h"
#include "guest/guest_Thread.h"
#include "hos.h"
#include "host/host_Crash.h"
#include "host/host_Log.h"
#include "ounce_CallStatistics.h"
#include "ounce_PresentNumber.h"
#include "ounce_Window.h"

void ounce::SetUpHost() {
    host::SetLogSource({
        .threadName =
            [] {
                const guest::Thread* pSelf = guest::Thread::Current();
                return pSelf ? pSelf->GetName() : "host";
            },
        .frame = [] { return GetPresentNumber(); },
        .showsTimes = [] { return setting_bool(SET_LOG_TIME) != 0; },
    });
    host::SetCrashSource({
        .explainAddress = guest::ExplainCrashAddress,
        .reportThread = guest::LogCrashedThread,
        .afterReport = ReportCallStatistics,
    });
    host::SetFatalHandler(guest::EndByFatal);
    SetUpWindow();
}
