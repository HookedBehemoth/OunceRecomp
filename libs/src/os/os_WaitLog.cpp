#include "os_WaitLog.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include "guest/guest_Thread.h"
#include "guest/guest_Trace.h"
#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "host/host_Settings.h"
#include "os_ObjectState.h"
#include "ounce/ounce_SettingKeys.h"

namespace nn::os::detail {

namespace {

using Hex = unsigned long long;

const char* GetThreadName() {
    const guest::Thread* pSelf = guest::Thread::Current();
    return pSelf ? pSelf->GetName() : "(host)";
}

/// A thread's name, kept for when the thread is gone
struct ThreadName {
    char text[48];
    static ThreadName Current() {
        ThreadName name{};
        std::snprintf(name.text, sizeof(name.text), "%s", GetThreadName());
        return name;
    }
    bool operator==(const ThreadName& other) const { return std::strcmp(text, other.text) == 0; }
};

/// Rows of counts by a key, which are printed and dropped every 5 s
template <typename Key, typename Count, int N>
class PeriodicTable {
public:
    struct Row {
        Key key;
        Count count;
    };
    template <typename Add, typename Print>
    void Note(const Key& key, Add&& add, Print&& print) {
        constexpr s64 kEveryNs = 5000000000;
        const host::ScopedLock lock(m_Mutex);
        Row* pEnd = m_Rows + m_Count;
        Row* pRow = std::find_if(m_Rows, pEnd, [&](const Row& row) { return row.key == key; });
        if (pRow == pEnd && m_Count < N) *pEnd = {key, {}}, ++m_Count;
        if (pRow != std::end(m_Rows)) add(pRow->count);
        const s64 now = host::NowNs();
        if (now - m_LastNs <= kEveryNs) return;
        m_LastNs = now;
        print(m_Rows, m_Count);
        m_Count = 0;
    }

private:
    host::Mutex m_Mutex;
    Row m_Rows[N]{};
    int m_Count = 0;
    s64 m_LastNs = 0;
};

struct Times {
    s64 count, totalNs, longestNs;
    void Add(s64 ns) {
        ++count;
        totalNs += ns;
        longestNs = std::max(longestNs, ns);
    }
};

/// A few addresses, the oldest dropped for a new one
template <int N>
class AddressSet {
public:
    bool Has(u64 address) {
        const host::ScopedLock lock(m_Mutex);
        return std::ranges::find(m_Addresses, address) != std::end(m_Addresses);
    }
    void Add(u64 address) {
        const host::ScopedLock lock(m_Mutex);
        if (std::ranges::find(m_Addresses, address) == std::end(m_Addresses)) m_Addresses[m_Next++ % N] = address;
    }

private:
    host::Mutex m_Mutex;
    u64 m_Addresses[N]{};
    u32 m_Next = 0;
};

constinit AddressSet<8> s_WatchedConditions;
constinit AddressSet<64> s_WhoEvents;

}  // namespace

const WaitSettings& ReadWaitSettings() {
    namespace setting = ounce::setting;
    static const WaitSettings s_Settings = [] {
        const host::Settings& settings = host::GetSettings();
        if (!settings.IsRegistered()) return WaitSettings{};   // (a unit test)
        const char* pWho = settings.Get(setting::WAIT_WHO);
        return WaitSettings{reinterpret_cast<const MutexType*>(std::strtoull(settings.Get(setting::MUTEX_WATCH), nullptr, 16)),
                            *pWho ? pWho : nullptr,
                            std::strtoull(settings.Get(setting::WAIT_WHO_LR), nullptr, 16),
                            settings.Get(setting::LOG_WAITS),
                            settings.Get(setting::LOG_LONG_WAITS),
                            settings.Get(setting::LOG_QUEUES),
                            settings.Get(setting::LOG_MUTEX_WAKE)};
    }();
    return s_Settings;
}

void LogMutex(const char* pWhat, const MutexType* pMutex, const ConditionVariableType* pCondition) {
    const MutexState state = GetState(*pMutex);
    host::Log("watch %s: mutex %p cv %p by %s (lr %#llx); owner %u count %u state %u", pWhat, static_cast<const void*>(pMutex),
              static_cast<const void*>(pCondition), GetThreadName(), static_cast<Hex>(guest::GetCaller()), state.owner, state.count, state.state);
}

void WatchCondition(const ConditionVariableType* pCondition) {
    s_WatchedConditions.Add(reinterpret_cast<u64>(pCondition));
    LogMutex("cv wait", GetWaitSettings().pWatchedMutex, pCondition);
}

void LogWatchedCondition(const char* pWhat, const ConditionVariableType* pCondition) {
    if (s_WatchedConditions.Has(reinterpret_cast<u64>(pCondition))) LogMutex(pWhat, GetWaitSettings().pWatchedMutex, pCondition);
}

void LogWait(const char* pKind, s64 tookNs) {
    struct Key {
        ThreadName thread;
        const char* pKind;
        u64 caller;
        bool operator==(const Key&) const = default;
    };
    using Table = PeriodicTable<Key, Times, 128>;
    static constinit Table s_Table;
    s_Table.Note({ThreadName::Current(), pKind, guest::GetCaller()}, [&](Times& times) { times.Add(tookNs); },
                 [](Table::Row* pRows, int count) {
                     constexpr int kMostPrinted = 12;
                     std::sort(pRows, pRows + count, [](const Table::Row& a, const Table::Row& b) { return a.count.totalNs > b.count.totalNs; });
                     for (int i = 0; i < std::min(count, kMostPrinted); ++i) {
                         const Times& times = pRows[i].count;
                         host::Log("wait: %s %s lr %#llx: %lld waits, %.1f ms in all, longest %.2f ms", pRows[i].key.thread.text, pRows[i].key.pKind,
                                   static_cast<Hex>(pRows[i].key.caller), static_cast<long long>(times.count), static_cast<double>(times.totalNs) / 1e6,
                                   static_cast<double>(times.longestNs) / 1e6);
                     }
                 });
}

void LogLongWait(const char* pWhat, const char* pKind, u64 event) {
    static constinit std::atomic<int> s_Count{0};
    if (s_Count.fetch_add(1, std::memory_order_relaxed) >= 128) return;
    host::Log("wait: %s %s a %s event %#llx (lr %#llx)", GetThreadName(), pWhat, pKind, static_cast<Hex>(event), static_cast<Hex>(guest::GetCaller()));
}

void LogQueueWait(s64 tookNs) {
    using Table = PeriodicTable<ThreadName, Times, 32>;
    static constinit Table s_Table;
    s_Table.Note(ThreadName::Current(), [&](Times& times) { times.Add(tookNs); },
                 [](const Table::Row* pRows, int count) {
                     constexpr s64 kLeastPrinted = 100;
                     for (int i = 0; i < count; ++i) {
                         const Times& times = pRows[i].count;
                         if (times.count <= kLeastPrinted) continue;
                         host::Log("wake: %s: %lld messages received (%.1f us each, %.0f us longest)", pRows[i].key.text,
                                   static_cast<long long>(times.count), static_cast<double>(times.totalNs) / 1e3 / static_cast<double>(times.count),
                                   static_cast<double>(times.longestNs) / 1e3);
                     }
                 });
}

void LogQueuePut(const char* pWhat, u64 queue, u64 value) {
    static constinit std::atomic<int> s_Count{0};
    if (s_Count.fetch_add(1, std::memory_order_relaxed) >= 400) return;
    host::Log("queue: %s %s %#llx value %#llx", GetThreadName(), pWhat, static_cast<Hex>(queue), static_cast<Hex>(value));
}

void NoteWhoWaits(u64 event) {
    const WaitSettings& settings = GetWaitSettings();
    if (std::strcmp(GetThreadName(), settings.pWhoThread) != 0) return;
    if (settings.whoCaller != 0 && guest::GetCaller() != settings.whoCaller) return;
    s_WhoEvents.Add(event);
}

void NoteWhoSignals(u64 event) {
    if (!s_WhoEvents.Has(event)) return;
    struct Key {
        u64 event;
        ThreadName thread;
        u64 caller;
        bool operator==(const Key&) const = default;
    };
    using Table = PeriodicTable<Key, s64, 64>;
    static constinit Table s_Table;
    s_Table.Note({event, ThreadName::Current(), guest::GetCaller()}, [](s64& count) { ++count; },
                 [](const Table::Row* pRows, int count) {
                     for (int i = 0; i < count; ++i) {
                         host::Log("who: %s's event %#llx signaled by %s (lr %#llx) %lld times", GetWaitSettings().pWhoThread, static_cast<Hex>(pRows[i].key.event),
                                   pRows[i].key.thread.text, static_cast<Hex>(pRows[i].key.caller), static_cast<long long>(pRows[i].count));
                     }
                 });
}

}  // namespace nn::os::detail
