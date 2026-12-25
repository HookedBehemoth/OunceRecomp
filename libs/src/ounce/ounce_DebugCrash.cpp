// debug.crash=<kind>@<present>: a crash on purpose at that present, on the presenting thread (one of the game's), to check
// the crash report and ounce's verdict
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "hos.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Thread.h"
#include "ounce/ounce_SettingKeys.h"

namespace {

struct Crash {
    /// segv (a write to an unmapped address), abort (with nothing said), fatal (host::Fatal), threads (four at once: one report)
    char kind[16] = "";
    long long present = -1;

    Crash() {
        const char* pText = host::GetSettings().Get(ounce::setting::DBG_CRASH);
        if (*pText == 0 || std::sscanf(pText, "%15[a-z]@%lld", kind, &present) == 2) return;
        present = -1;
        host::Log("debug.crash: %s is not <segv|abort|fatal|threads>@<present>", pText);
    }
    bool Is(const char* pKind) const { return std::strcmp(kind, pKind) == 0; }
};

constinit std::atomic<bool> s_IsTime{false};

[[gnu::noinline]] void WriteTo(uintptr_t address) { *reinterpret_cast<volatile int*>(address) = 1; }

void CrashWithOthers(void*) {
    while (!s_IsTime.load(std::memory_order_acquire)) host::Yield();
    WriteTo(24);
}

}  // namespace

extern "C" void hos_debug_crash(int64_t present) {
    static const Crash s_Crash;
    if (s_Crash.present < 0 || present != s_Crash.present) return;
    host::Log("debug.crash: %s at present %lld, on purpose", s_Crash.kind, static_cast<long long>(present));
    host::FlushLog();
    if (s_Crash.Is("abort")) std::abort();
    if (s_Crash.Is("fatal")) host::Fatal("debug.crash: a fatal error on purpose");
    if (s_Crash.Is("threads")) {
        for (int i = 0; i < 3; ++i) host::ThreadRef::Start(CrashWithOthers, nullptr, 0, "debug.crash");
        host::SleepNs(50000000);
        s_IsTime.store(true, std::memory_order_release);
    }
    WriteTo(16);
}
