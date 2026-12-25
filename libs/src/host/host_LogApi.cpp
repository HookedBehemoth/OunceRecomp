// os.h's log and crash report, apart from its other calls, so that a test may bring a log of its own
#include "host/os.h"

#include <cstdarg>

#include "host/host_Crash.h"
#include "host/host_Log.h"

extern "C" {

void hos_log(const char* fmt, ...) {
    va_list arguments;
    va_start(arguments, fmt);
    host::LogV(fmt, arguments);
    va_end(arguments);
}
void hos_log_line(const char* line) { host::Log("%s", line); }
void hos_log_flush(void) { host::FlushLog(); }
double hos_log_seconds(void) { return host::GetLogSeconds(); }

void hos_crash_install(void) { host::InstallCrashReport(); }
int hos_crash_begin(void) { return host::BeginCrashReport(); }
void hos_crash_report(const char* what, uintptr_t pc) { host::WriteCrashReport(what, pc); }

}  // extern "C"
