#include "guest/guest_Clock.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

#include "guest_Lifted.h"
#include "host/host_Clock.h"
#include "host/host_Futex.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "ounce/ounce_SettingKeys.h"

namespace guest {

namespace {

constexpr int64_t kLogEveryNs = 5000000000;

/// log.sleep: the game's sleeps by caller, every 5 s
class SleepLog {
public:
    void Add(uint64_t caller, int64_t askedNs, int64_t sleptNs) {
        const host::ScopedLock lock(m_Mutex);
        Row* pRow = std::ranges::find_if(m_Rows, [&](const Row& row) { return row.caller == 0 || row.caller == caller; });
        if (pRow != std::end(m_Rows)) {
            pRow->caller = caller;
            ++pRow->count;
            pRow->askedNs += std::max<int64_t>(askedNs, 0);
            pRow->sleptNs += sleptNs;
        }
        const int64_t now = host::NowNs();
        if (now - m_LastNs <= kLogEveryNs) return;
        m_LastNs = now;
        for (const Row& row : m_Rows) {
            if (row.count == 0) continue;
            const double slept = static_cast<double>(row.sleptNs);
            host::Log("sleep: lr %#llx: %lld calls, asked %.2f ms, slept %.2f ms (%.1f us each)", static_cast<unsigned long long>(row.caller),
                      static_cast<long long>(row.count), static_cast<double>(row.askedNs) / 1e6, slept / 1e6, slept / 1e3 / static_cast<double>(row.count));
        }
        std::ranges::fill(m_Rows, Row{});
    }

private:
    struct Row {
        uint64_t caller = 0;
        int64_t count = 0, askedNs = 0, sleptNs = 0;
    };

    host::Mutex m_Mutex;
    Row m_Rows[64];
    int64_t m_LastNs = 0;
};
constinit SleepLog s_SleepLog;

/// log.tick: who reads the clock, every 5 s
class TickLog {
public:
    void Add(uint64_t caller) {
        const host::ScopedLock lock(m_Mutex);
        const uint32_t first = static_cast<uint32_t>(caller >> 2) * 2654435761u >> 8;
        for (uint32_t i = 0; i < kRows; ++i) {
            Row& row = m_Rows[(first + i) % kRows];
            if (row.caller != 0 && row.caller != caller) continue;
            row.caller = caller;
            ++row.count;
            break;
        }
        const int64_t now = host::NowNs();
        if (now <= m_NextNs) return;
        m_NextNs = now + kLogEveryNs;
        Print();
        for (Row& row : m_Rows) row.count = 0;
    }

private:
    static constexpr uint32_t kRows = 512;
    struct Row {
        uint64_t caller = 0;
        uint32_t count = 0;
    };

    void Print() {
        char line[1500] = "";
        size_t length = 0;
        for (int i = 0; i < 40 && length < 1400; ++i) {
            Row& most = *std::ranges::max_element(m_Rows, {}, &Row::count);
            if (most.count == 0) break;
            length += static_cast<size_t>(
                std::snprintf(line + length, sizeof(line) - length, " %llx:%u", static_cast<unsigned long long>(most.caller), most.count));
            most.count = 0;
        }
        host::Log("tick readers in 5 s:%s", line);
    }

    host::Mutex m_Mutex;
    Row m_Rows[kRows];
    int64_t m_NextNs = 0;
};
constinit TickLog s_TickLog;

}  // namespace

uint64_t GetTick() {
    static const int64_t s_StartNs = host::NowNs();
    constexpr uint64_t kScale = (kTickFrequencyHz << 32) / 1000000000;
    return static_cast<uint64_t>(static_cast<unsigned __int128>(static_cast<uint64_t>(host::NowNs() - s_StartNs)) * kScale >> 32);
}

uint64_t GetTick(ReturnAddress caller) {
    static const bool s_IsLogged = host::GetSettings().Get(ounce::setting::LOG_TICK);
    if (s_IsLogged) s_TickLog.Add(static_cast<uint64_t>(caller));
    return GetTick();
}

void SleepThread(int64_t ns, ReturnAddress caller) {
    static const bool s_IsLogged = host::GetSettings().Get(ounce::setting::LOG_SLEEP);
    if (!s_IsLogged) return host::SleepForGame(ns, static_cast<uint64_t>(caller));
    const int64_t start = host::NowNs();
    host::SleepForGame(ns, static_cast<uint64_t>(caller));
    s_SleepLog.Add(static_cast<uint64_t>(caller), ns, host::NowNs() - start);
}

}  // namespace guest

/// The lifted code's MRS CNTPCT_EL0 (a64_rt.c, whose own counts the Switch 1's 19.2 MHz)
extern "C" uint64_t a64_cntpct_host() { return guest::GetTick(); }
