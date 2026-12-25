// os.h's log, apart from its other calls, so that a test may bring a log of its own
#include "host/os.h"

#include <cstdarg>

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


}  // extern "C"
