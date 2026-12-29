// The runtime's fatal errors: host's report (host_Crash.h) with the guest's lr and sp in the FATAL: line
#include "hos.h"

#include <cstdarg>
#include <cstdio>

#include "host/host_Crash.h"

namespace {

[[noreturn]] void Fatal(uint64_t lr, uint64_t sp, const char* pFormat, va_list arguments) {
    char why[1024], detail[80] = "";
    std::vsnprintf(why, sizeof(why), pFormat, arguments);
    if (sp != 0) {
        std::snprintf(detail, sizeof(detail), " (lr %#llx sp %#llx)", static_cast<unsigned long long>(lr), static_cast<unsigned long long>(sp));
    } else if (lr != 0) {
        std::snprintf(detail, sizeof(detail), " (lr %#llx)", static_cast<unsigned long long>(lr));
    }
    host::ReportFatal(why, detail);
}

}  // namespace

extern "C" {

void hos_fatal(const char* fmt, ...) {
    va_list arguments;
    va_start(arguments, fmt);
    Fatal(hos_call_site.lr, hos_call_site.sp, fmt, arguments);
}

void hos_fatal_lr(uint64_t lr, const char* fmt, ...) {
    va_list arguments;
    va_start(arguments, fmt);
    Fatal(lr, 0, fmt, arguments);
}

}  // extern "C"
