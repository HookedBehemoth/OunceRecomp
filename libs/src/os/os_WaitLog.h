#pragma once

#include "nn/types.h"

/// log.waits: nn::os' waits by thread and caller, every 5 s: how many, how long, the longest
namespace nn::os::detail {

bool ReadIsWaitLogged();
inline bool IsWaitLogged() {
    static const bool s_IsLogged = ReadIsWaitLogged();
    return s_IsLogged;
}
void LogWait(const char* pKind, s64 tookNs);

}  // namespace nn::os::detail
