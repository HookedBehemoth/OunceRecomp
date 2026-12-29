#include "guest/guest_Crash.h"

#include <cstdio>

#include "guest/guest_Thread.h"
#include "guest/hos_guest.h"
#include "host/host_Crash.h"
#include "host/host_Log.h"

namespace guest {

namespace {

using Hex = unsigned long long;

}  // namespace

void ExplainCrashAddress(uintptr_t pc) {
    if (static_cast<uint64_t>(pc) >> 32 != 0) return;   // (the lifted BLR and BR call a code pointer as it is)
    host::Log("CRASH: the host jumped to %#llx, a code pointer that is no host function (a guest address: a code pointer the lift did not translate "
              "where it was made); the guest backtrace below leads up to the call",
              static_cast<Hex>(pc));
}

/// (the guest's registers are values in the PC's registers and stack: the report has those. What the guest's memory shows is
/// where its code last called the host)
void LogCrashedThread() {
    const Thread* pSelf = Thread::Current();
    if (!pSelf) {
        host::Log("CRASH: thread host, no guest state (a host thread)");
        return;
    }
    host::Log("CRASH: thread %s, sp %#llx at the guest's last call of the host", pSelf->GetName(), static_cast<Hex>(hos_call_site.sp));
    uint64_t chain[41];
    const int count = Thread::CopyCallFrames(chain, 41);
    char text[1024];
    size_t length = static_cast<size_t>(std::snprintf(text, sizeof(text), "CRASH: guest backtrace: lr"));
    for (int i = 0; i < count && length < sizeof(text) - 24; ++i) {
        length += static_cast<size_t>(std::snprintf(text + length, sizeof(text) - length, " %#llx", static_cast<Hex>(chain[i])));
    }
    host::Log("%s", text);
}

void EndByFatal(const char* pWhy) {
    char detail[80] = "";
    if (Thread::Current()) {
        std::snprintf(detail, sizeof(detail), " (lr %#llx sp %#llx)", static_cast<Hex>(hos_call_site.lr), static_cast<Hex>(hos_call_site.sp));
    }
    host::ReportFatal(pWhy, detail);
}

}  // namespace guest
