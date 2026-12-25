#include "host/host_Log.h"

#include <cstdio>
#include <cstring>

#include "host/host_Clock.h"
#include "host/host_Crash.h"
#include "host/host_Process.h"

namespace host {

namespace {

constexpr int kTextSize = 4096;

constinit LogSource s_Source{};
constinit FatalHandler s_FatalHandler = nullptr;

int64_t s_StartNs = 0;
__attribute__((constructor)) void StartLogClock() { s_StartNs = NowNs(); }

bool ShowsTimes() {
    static const bool s_Shows = s_Source.showsTimes && s_Source.showsTimes();
    return s_Shows;
}

}  // namespace

void SetLogSource(const LogSource& source) { s_Source = source; }

double GetLogSeconds() { return static_cast<double>(NowNs() - s_StartNs) / 1e9; }

int FormatLogHead(char* pOut, size_t capacity) {
    const char* pThread = s_Source.threadName ? s_Source.threadName() : "host";
    if (!ShowsTimes()) return std::snprintf(pOut, capacity, "[hos %s] ", pThread);
    return std::snprintf(pOut, capacity, "[hos %.3f p%lld %s] ", GetLogSeconds(),
                         static_cast<long long>(s_Source.frame ? s_Source.frame() : 0), pThread);
}

void LogV(const char* pFormat, va_list arguments) {
    char text[kTextSize];
    char line[kTextSize + 128];
    const int length = std::vsnprintf(text, sizeof(text), pFormat, arguments);
    if (length >= kTextSize) text[kTextSize - 2] = '~';   // (cut)
    const int head = FormatLogHead(line, sizeof(line));
    std::snprintf(line + head, sizeof(line) - static_cast<size_t>(head), "%s\n", text);
    std::fputs(line, stderr);
    std::fflush(stderr);
}

void Log(const char* pFormat, ...) {
    va_list arguments;
    va_start(arguments, pFormat);
    LogV(pFormat, arguments);
    va_end(arguments);
}

// (a line is written out as it is made)
void FlushLog() {}

void SetFatalHandler(FatalHandler handler) { s_FatalHandler = handler; }

void Fatal(const char* pFormat, ...) {
    char why[1024];
    va_list arguments;
    va_start(arguments, pFormat);
    std::vsnprintf(why, sizeof(why), pFormat, arguments);
    va_end(arguments);
    if (s_FatalHandler) s_FatalHandler(why);
    ReportFatal(why);
}

}  // namespace host
