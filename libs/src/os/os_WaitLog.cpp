#include "os_WaitLog.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "guest/guest_Thread.h"
#include "guest/guest_Trace.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "host/host_Settings.h"
#include "ounce/ounce_SettingKeys.h"

namespace nn::os::detail {

namespace {

/// Rows that are printed and dropped every 5 s
class WaitTable {
public:
    void Add(const char* pKind, u64 caller, s64 tookNs) {
        const guest::Thread* pSelf = guest::Thread::Current();
        const char* pThread = pSelf ? pSelf->GetName() : "(host)";
        const host::ScopedLock lock(m_Mutex);
        Row* pEnd = m_Rows + m_Count;
        Row* pRow = std::find_if(m_Rows, pEnd, [&](const Row& row) { return row.pKind == pKind && row.caller == caller && std::strcmp(row.thread, pThread) == 0; });
        if (pRow == pEnd && pRow != std::end(m_Rows)) {
            *pRow = {{}, pKind, caller, 0, 0, 0};   // (the name is kept for when the thread is gone)
            std::snprintf(pRow->thread, sizeof(pRow->thread), "%s", pThread);
            ++m_Count;
        }
        if (pRow != std::end(m_Rows)) {
            ++pRow->count;
            pRow->totalNs += tookNs;
            pRow->longestNs = std::max(pRow->longestNs, tookNs);
        }
        constexpr s64 kEveryNs = 5000000000;
        const s64 now = host::NowNs();
        if (now - m_LastNs <= kEveryNs) return;
        m_LastNs = now;
        Print();
        m_Count = 0;
    }

private:
    struct Row {
        char thread[48];
        const char* pKind;
        u64 caller;
        s64 count, totalNs, longestNs;
    };

    void Print() {
        constexpr int kMostPrinted = 12;
        std::sort(m_Rows, m_Rows + m_Count, [](const Row& a, const Row& b) { return a.totalNs > b.totalNs; });
        for (int i = 0; i < std::min(m_Count, kMostPrinted); ++i) {
            const Row& row = m_Rows[i];
            host::Log("wait: %s %s lr %#llx: %lld waits, %.1f ms in all, longest %.2f ms", row.thread, row.pKind, static_cast<unsigned long long>(row.caller),
                      static_cast<long long>(row.count), static_cast<double>(row.totalNs) / 1e6, static_cast<double>(row.longestNs) / 1e6);
        }
    }

    host::Mutex m_Mutex;
    Row m_Rows[128]{};
    int m_Count = 0;
    s64 m_LastNs = 0;
};
constinit WaitTable s_Waits;

}  // namespace

bool ReadIsWaitLogged() {
    const host::Settings& settings = host::GetSettings();
    return settings.IsRegistered() && settings.Get(ounce::setting::LOG_WAITS);   // (a unit test has none)
}

void LogWait(const char* pKind, s64 tookNs) { s_Waits.Add(pKind, guest::GetCaller(), tookNs); }

}  // namespace nn::os::detail
