#pragma once

#include <cstdint>

/// The guest's part of the crash report (host/host_Crash.h; boot hands these to it)
namespace guest {

/// After a crash at an address in no module: why that is, when it is a guest address
void ExplainCrashAddress(uintptr_t pc);
/// The calling thread's registers as of its last call out of lifted code, its frame chain, and the memory of the object that a
/// crash is usually about
void LogCrashedThread();
/// host::Fatal's end of the process, with the guest's lr and sp in its line
[[noreturn]] void EndByFatal(const char* pWhy);
/// The calling thread's frame chain, on stderr
void PrintBacktrace();

}  // namespace guest
