#pragma once

#include <cstdint>

extern "C" int hos_trace;   // (hos.h: the `trace` setting, which boot reads)

namespace guest {

inline bool IsTracing() { return hos_trace != 0; }

/// Where the game called the SDK's function that runs, as the calling thread's context has it; 0 on a thread of the PC's
uint64_t GetCaller();

/// trace=1: the game's call of a function of the SDK's, with up to four of its arguments and its caller
void LogCall(const char* pName, uint64_t a0 = 0, uint64_t a1 = 0, uint64_t a2 = 0, uint64_t a3 = 0);
template <typename... Args>
void TraceCall(const char* pName, Args... arguments) {
    if (IsTracing()) [[unlikely]] LogCall(pName, (uint64_t)(arguments)...);
}

}  // namespace guest
