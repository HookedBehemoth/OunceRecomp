#include "guest/guest_CallCounts.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <vector>

#include "host/host_Log.h"

namespace guest {

namespace {

constexpr int64_t kFirstPresent = 600, kLastPresent = 800, kEvery = 600;
constexpr double kFrames = static_cast<double>(kLastPresent - kFirstPresent);

/// A function's count, and for a virtual call one per code pointer it led to
struct Entry {
    std::atomic<uint64_t> key;   ///< 0: free
    std::atomic<uint32_t> count;
    std::atomic<const char*> pName;
    std::atomic<uint64_t> code;
    std::atomic<CallKind> kind;
};
constexpr size_t kEntries = 4096;
constinit Entry s_Entries[kEntries]{};
constinit std::atomic<uint32_t> s_NotKept{0};
constinit std::atomic<bool> s_IsCounting{false};

void Report(int64_t present) {
    struct Row {
        CallKind kind;
        const char* pName;
        uint64_t code;
        uint32_t count;
    };
    std::vector<Row> rows;
    double totals[3] = {};
    for (const Entry& entry : s_Entries) {
        const Row row{entry.kind, entry.pName, entry.code, entry.count};
        if (!row.pName || row.count == 0) continue;
        rows.push_back(row);
        totals[static_cast<int>(row.kind)] += row.count;
    }
    std::ranges::sort(rows, std::greater{}, &Row::count);
    host::Log("frame spine: calls back into the game, presents %lld to %lld, a frame: %.1f functions, %.1f virtual ones; %.1f of the system (%u not kept)",
              static_cast<long long>(present - (kLastPresent - kFirstPresent)), static_cast<long long>(present), totals[0] / kFrames, totals[1] / kFrames,
              totals[2] / kFrames, s_NotKept.load());
    for (const Row& row : rows) {
        static constexpr const char* kKinds[] = {"function", "virtual", "system"};
        char code[24] = "";
        if (row.code != 0) std::snprintf(code, sizeof(code), " %#llx", static_cast<unsigned long long>(row.code));
        host::Log("frame spine: call back: %9.2f %-8s %s%s", row.count / kFrames, kKinds[static_cast<int>(row.kind)], row.pName, code);
    }
}

}  // namespace

void CountCall(CallKind kind, const char* pName, uint64_t code) {
    if (!s_IsCounting.load(std::memory_order_relaxed)) return;
    constexpr uint64_t kSpread = 0x9e3779b97f4a7c15;
    const uint64_t key = code * kSpread ^ reinterpret_cast<uint64_t>(pName);
    size_t at = (key ^ (key >> 13) ^ (key >> 41)) * kSpread >> 52;
    static_assert(kEntries == 1 << 12);
    for (size_t tries = 0; tries < kEntries; ++tries, at = (at + 1) % kEntries) {
        Entry& entry = s_Entries[at];
        uint64_t found = entry.key.load(std::memory_order_relaxed);
        if (found == 0 && entry.key.compare_exchange_strong(found, key)) {
            found = key;
            entry.pName = pName;
            entry.code = code;
            entry.kind = kind;
        }
        if (found != key) continue;
        entry.count.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    ++s_NotKept;
}

void CountCallsAtPresent(int64_t present) {
    if (present >= kFirstPresent && (present - kFirstPresent) % kEvery == 0) {
        for (Entry& entry : s_Entries) entry.count = 0;
        s_IsCounting = true;
    }
    if (present < kLastPresent || (present - kLastPresent) % kEvery != 0 || !s_IsCounting) return;
    s_IsCounting = false;
    Report(present);
}

}  // namespace guest

/// (games/oot/patches/hooks.c, by hrhost/hr_host.h)
extern "C" void hr_host_spine_frame(int64_t present) { guest::CountCallsAtPresent(present); }
