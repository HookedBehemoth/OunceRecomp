#include "host/host_Notice.h"

#include <atomic>
#include <cstdio>

#include "host/host_Mutex.h"

namespace host {

namespace {

constinit Mutex s_Mutex;   ///< s_Text
constinit char s_Text[1024]{};
constinit std::atomic<bool> s_IsShown{false};   ///< (asked at each present)

}  // namespace

void SetNotice(const char* pText) {
    const ScopedLock lock(s_Mutex);
    std::snprintf(s_Text, sizeof(s_Text), "%s", pText);
    s_IsShown.store(s_Text[0] != 0, std::memory_order_release);
}

bool GetNotice(char* pOut, size_t capacity) {
    if (!s_IsShown.load(std::memory_order_acquire)) return false;
    const ScopedLock lock(s_Mutex);
    std::snprintf(pOut, capacity, "%s", s_Text);
    return s_Text[0] != 0;
}

}  // namespace host
