#pragma once

#include <cstdarg>
#include <cstddef>
#include <cstdint>

/// The log: a line a call on stderr, `[hos <thread>] <text>`, or `[hos <seconds> p<frame> <thread>] <text>` with times.
namespace host {

/// What a line's head says that host does not know, asked for at each line (boot sets them). Null: "host" for the
/// thread, 0 for the frame, no times
struct LogSource {
    const char* (*threadName)() = nullptr;
    int64_t (*frame)() = nullptr;
    bool (*showsTimes)() = nullptr;   ///< asked once, at the first line
};
void SetLogSource(const LogSource& source);

void Log(const char* pFormat, ...) __attribute__((format(printf, 1, 2)));
void LogV(const char* pFormat, va_list arguments) __attribute__((format(printf, 1, 0)));
/// A line's head, as Log writes it: its length
int FormatLogHead(char* pOut, size_t capacity);
void FlushLog();
/// Since the process started, as the log's times are
double GetLogSeconds();

/// An error that ends the process: the line, a crash report, exit code 3. Boot may replace what it does
using FatalHandler = void (*)(const char* pWhy);
void SetFatalHandler(FatalHandler handler);
[[noreturn]] void Fatal(const char* pFormat, ...) __attribute__((format(printf, 1, 2)));

}  // namespace host
