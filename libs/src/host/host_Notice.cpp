#include "host/host_Notice.h"

#include <atomic>
#include <cstdio>
#include <cstring>

#include "host/host_Clock.h"
#include "host/host_Mutex.h"

namespace host {

namespace {

constinit Mutex s_Mutex;   ///< the three below
constinit char s_Text[1200]{};
constinit int64_t s_ForNs = 0, s_UntilNs = 0;
constinit std::atomic<bool> s_IsShown{false};   ///< (asked at each present)

}  // namespace

void SetNotice(const char* pText, int64_t forNs) {
    const ScopedLock lock(s_Mutex);
    std::snprintf(s_Text, sizeof(s_Text), "%s", pText);
    s_ForNs = forNs, s_UntilNs = 0;
    s_IsShown.store(s_Text[0] != 0, std::memory_order_release);
}

void ClearNotice(const char* pStart) {
    const ScopedLock lock(s_Mutex);
    if (std::strncmp(s_Text, pStart, std::strlen(pStart)) != 0) return;
    s_Text[0] = 0;
    s_IsShown.store(false, std::memory_order_release);
}

bool GetNotice(char* pOut, size_t capacity) {
    if (!s_IsShown.load(std::memory_order_acquire)) return false;
    const ScopedLock lock(s_Mutex);
    if (s_ForNs != 0) {
        const int64_t now = NowNs();
        if (s_UntilNs == 0) s_UntilNs = now + s_ForNs;
        if (now >= s_UntilNs) s_Text[0] = 0, s_IsShown.store(false, std::memory_order_release);
    }
    std::snprintf(pOut, capacity, "%s", s_Text);
    return s_Text[0] != 0;
}

}  // namespace host
