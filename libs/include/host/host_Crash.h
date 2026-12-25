#pragma once

#include <cstdint>

/// The crash report: CRASH: lines in the log, which ounce makes the run's crash.txt of (ounce/builder/src/crash.rs).
namespace host {

/// What the report says that host does not know (boot sets it); each may be null
struct CrashSource {
    /// After the first line, when the crash's address is in no module
    void (*explainAddress)(uintptr_t pc) = nullptr;
    /// After the host's backtrace: the calling thread's own state
    void (*reportThread)() = nullptr;
    /// After the report's last line
    void (*afterReport)() = nullptr;
};
void SetCrashSource(const CrashSource& source);

/// A fault that no handler takes, and abort(), write a report before the process ends. A report takes locks that the crash
/// may have left taken (the loader's, for the modules' names, and stderr's): one that has not ended the process after
/// `deadlineNs` is cut there with exit code 3
void InstallCrashReport(int64_t deadlineNs = 5000000000);

/// One report at a time: true for the thread that is to write it. False: this thread crashed inside its own report. A
/// thread that crashes while another reports waits here until the process ends
bool BeginCrashReport(const char* pWhat, uintptr_t pc);
/// After BeginCrashReport: what happened, at `pc` when that is known (else 0), the host's backtrace, the thread's state
void WriteCrashReport(const char* pWhat, uintptr_t pc);

/// The FATAL: line (`pWhy`, and `pDetail` after it), then the report, then exit code 3
[[noreturn]] void ReportFatal(const char* pWhy, const char* pDetail = "");

}  // namespace host
