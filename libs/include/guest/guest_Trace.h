#pragma once

#include <cstdint>

#include "guest/guest_Context.h"

extern "C" int hos_trace;   // (hos.h: the `trace` setting, which boot reads)

namespace guest {

inline bool IsTracing() { return hos_trace != 0; }

/// trace=1: the game's call of a function of the SDK's, with up to four of its arguments
void LogCall(const char* pName, ReturnAddress caller, uint64_t a0 = 0, uint64_t a1 = 0, uint64_t a2 = 0, uint64_t a3 = 0);
template <typename... Args>
void TraceCall(const char* pName, ReturnAddress caller, Args... arguments) {
    if (IsTracing()) [[unlikely]] LogCall(pName, caller, (uint64_t)(arguments)...);
}

}  // namespace guest
