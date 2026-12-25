// The items' pages are read-only. A write into one faults, and the page is opened for that one instruction
// (host::StepAfterFault): the items on it are compared before and after, and it is closed again. So a change has its writer.
// What no fault sees is found by the watch's thread, which compares every millisecond, and is logged without a writer: another
// thread's write while a page was open, or the kernel's (a file read: BeginWatchedRead)
#include "ounce_WriteWatch.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "guest/guest_Memory.h"
#include "host/host_Clock.h"
#include "host/host_Fault.h"
#include "host/host_Log.h"
#include "host/host_Memory.h"
#include "host/host_Mutex.h"
#include "host/host_Thread.h"
#include "nn/util/util_BitUtil.h"
#include "ounce/ounce_FileReadWatch.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_GuestExpression.h"
#include "ounce_PresentNumber.h"
#include "ounce/ounce_TextureWatch.h"

namespace ounce {

namespace {

using Hex = unsigned long long;
using Bytes = std::array<uint8_t, GuestItem::kMaxSize>;

constexpr uint64_t kPage = host::kMemoryPageSize;
constexpr uint64_t PageOf(uint64_t address) { return nn::util::AlignDown(address, kPage); }

void Protect(uint64_t address, uint64_t size, host::Protection protection) { host::ProtectMemory(reinterpret_cast<uint8_t*>(address), size, protection); }

struct Item {
    GuestItem source;
    std::atomic<uint64_t> wanted{0};     ///< the last evaluation; the watch's thread moves the address there
    std::atomic<uint64_t> address{0};    ///< watched; 0: none yet
    std::atomic<uint64_t> previous{0};   ///< before a move: a fault there may still be on its way
    uint64_t refused = 0;                ///< not the guest's memory, as logged
    Bytes last{};
    int changes = 0;

    uint64_t GetSize() const { return static_cast<uint64_t>(source.size); }
    bool IsOn(uint64_t page, uint64_t at) const { return at != 0 && page >= PageOf(at) && page <= PageOf(at + GetSize() - 1); }
    void Copy(uint64_t at, Bytes& out) const { std::memcpy(out.data(), reinterpret_cast<const uint8_t*>(at), GetSize()); }
    bool IsSame(uint64_t at, const Bytes& bytes) const { return std::memcmp(reinterpret_cast<const uint8_t*>(at), bytes.data(), GetSize()) == 0; }
};

class WriteWatch {
public:
    explicit WriteWatch(std::vector<GuestItem> items);
    bool IsOn() const { return m_Count != 0; }
    void Evaluate();
    host::ReaderWriterLock& GetFileReadLock() { return m_FileReads; }

private:
    static constexpr int kMaxItems = 16;
    static constexpr int kMaxChanges = 400;   ///< logged of one item
    static constexpr uint64_t kRecords = 1024;
    static constexpr uint64_t kWidestStore = 64;

    /// A thread's write while its instruction runs alone
    struct Step {
        bool isRunning;
        GuestWriter writer;
        uint32_t items;     ///< on the opened pages, as bits
        uint32_t reached;   ///< of them, those that a store at the address can touch
        std::array<uint64_t, 4> pages;
        int pageCount;
        std::array<Bytes, kMaxItems> before;
    };
    struct Change {
        std::atomic<uint64_t> sequence{0};   ///< its number + 1 once it is written
        int item;
        bool isReached;
        Bytes before, after;
        GuestWriter writer;
    };

    host::FaultAnswer OnFault(const host::Fault& fault);
    void EndStep();
    void Run();
    void ReportChanges();
    void Compare(Item& item);
    void Log(Item& item, const Bytes& before, const Bytes& after, const std::string& writer);
    bool IsWatched(uint64_t page) const;

    static constinit thread_local Step t_Step;

    std::unique_ptr<Item[]> m_pItems;
    int m_Count = 0;
    std::array<Change, kRecords> m_Changes{};
    std::atomic<uint64_t> m_ChangeCount{0};
    uint64_t m_Reported = 0;
    host::ReaderWriterLock m_FileReads;   ///< held for reading by each file read, for writing while the pages are closed again
};
constinit thread_local WriteWatch::Step WriteWatch::t_Step{};

constinit std::atomic<WriteWatch*> s_pWatch{nullptr};   ///< none: it is off
constinit thread_local bool t_IsInFileRead = false;

WriteWatch::WriteWatch(std::vector<GuestItem> items) {
    if (items.empty()) return;
    if (!host::StepAfterFault(nullptr, nullptr)) {   // (a question: no fault is resumed)
        host::Log("watch: debug.watch needs the single step, which only Linux on x86-64 has");
        return;
    }
    if (items.size() > kMaxItems) host::Fatal("debug.watch has %zu items, of at most %d", items.size(), kMaxItems);
    m_Count = static_cast<int>(items.size());
    m_pItems = std::make_unique<Item[]>(items.size());
    for (int i = 0; i < m_Count; ++i) m_pItems[i].source = std::move(items[static_cast<size_t>(i)]);
    host::AddFaultHandler([](const host::Fault& fault, uintptr_t data) { return reinterpret_cast<WriteWatch*>(data)->OnFault(fault); },
                          reinterpret_cast<uintptr_t>(this), host::FaultOrder::First);
    host::ThreadRef::StartMethod<&WriteWatch::Run>(this, 0, "watch");
    host::Log("watch: %d items watched (debug.watch; writers named as exe+offset: tools/re/samap.py)", m_Count);
}

bool WriteWatch::IsWatched(uint64_t page) const {
    return std::any_of(&m_pItems[0], &m_pItems[m_Count], [&](const Item& item) { return item.IsOn(page, item.address) || item.IsOn(page, item.previous); });
}

host::FaultAnswer WriteWatch::OnFault(const host::Fault& fault) {
    const uint64_t page = PageOf(fault.address);
    if (fault.kind != host::FaultKind::Access || !fault.isWrite || !IsWatched(page)) return host::FaultAnswer::Pass;
    Step& step = t_Step;
    if (!step.isRunning) {
        step.isRunning = true;
        step.writer = GuestWriter::Capture(fault.pc);
        step.items = step.reached = 0;
        step.pageCount = 0;
    }
    for (int i = 0; i < m_Count; ++i) {
        const Item& item = m_pItems[i];
        const uint64_t at = item.address;
        if (!item.IsOn(page, at)) continue;
        if ((step.items >> i & 1) == 0) item.Copy(at, step.before[static_cast<size_t>(i)]);
        step.items |= 1u << i;
        if (fault.address + kWidestStore > at && fault.address < at + item.GetSize()) step.reached |= 1u << i;
    }
    if (step.pageCount == static_cast<int>(step.pages.size())) host::Fatal("watch: one instruction writes into %d pages", step.pageCount + 1);
    step.pages[static_cast<size_t>(step.pageCount++)] = page;
    Protect(page, kPage, host::Protection::ReadWrite);
    host::StepAfterFault([](void* pWatch) { static_cast<WriteWatch*>(pWatch)->EndStep(); }, this);
    return host::FaultAnswer::Resume;
}

void WriteWatch::EndStep() {
    Step& step = t_Step;
    for (int i = 0; i < m_Count; ++i) {
        const Item& item = m_pItems[i];
        const uint64_t at = item.address;
        const Bytes& before = step.before[static_cast<size_t>(i)];
        if ((step.items >> i & 1) == 0 || at == 0 || item.IsSame(at, before)) continue;
        const uint64_t number = m_ChangeCount.fetch_add(1, std::memory_order_acq_rel);
        Change& change = m_Changes[number % kRecords];
        change.item = i;
        change.isReached = (step.reached >> i & 1) != 0;
        change.before = before;
        item.Copy(at, change.after);
        change.writer = step.writer;
        change.sequence.store(number + 1, std::memory_order_release);
    }
    for (int i = 0; i < step.pageCount; ++i)
        if (const uint64_t page = step.pages[static_cast<size_t>(i)]; IsWatched(page)) Protect(page, kPage, host::Protection::Read);
    step.isRunning = false;
}

void WriteWatch::Log(Item& item, const Bytes& before, const Bytes& after, const std::string& writer) {
    if (item.changes == kMaxChanges) return;
    ++item.changes;
    host::Log("watch: %s = %#llx: %s -> %s by %s", item.source.expression.c_str(), static_cast<Hex>(item.address.load()),
              FormatGuestBytes(before.data(), item.source.size).c_str(), FormatGuestBytes(after.data(), item.source.size).c_str(), writer.c_str());
    if (item.changes == kMaxChanges) host::Log("watch: %s: %d changes logged, no more", item.source.expression.c_str(), kMaxChanges);
}

void WriteWatch::ReportChanges() {
    const uint64_t count = m_ChangeCount.load(std::memory_order_acquire);
    if (count - m_Reported > kRecords) {
        host::Log("watch: %llu changes lost (more than the records hold)", static_cast<Hex>(count - m_Reported - kRecords));
        m_Reported = count - kRecords;
    }
    for (; m_Reported < count; ++m_Reported) {
        const Change& change = m_Changes[m_Reported % kRecords];
        if (change.sequence.load(std::memory_order_acquire) != m_Reported + 1) break;   // (still being written: the next time)
        Item& item = m_pItems[change.item];
        Log(item, change.before, change.after, (change.isReached ? "" : "a writer not seen, while the page was open for ") + change.writer.Format());
        item.last = change.after;
    }
}

void WriteWatch::Compare(Item& item) {
    const uint64_t wanted = item.wanted.load(std::memory_order_acquire), at = item.address;
    if (wanted != at) {   // (the first address, or the object moved)
        item.previous.store(at, std::memory_order_release);
        if (at != 0) Protect(at, item.GetSize(), host::Protection::ReadWrite);   // (a page that another item shares is closed again by Run)
        item.Copy(wanted, item.last);
        host::Log("watch: %s %s %#llx at present %lld: %s", item.source.expression.c_str(), at != 0 ? "moved to" : "at", static_cast<Hex>(wanted),
                  static_cast<long long>(GetPresentNumber()), FormatGuestBytes(item.last.data(), item.source.size).c_str());
        item.address.store(wanted, std::memory_order_release);
        return;
    }
    if (at == 0 || item.IsSame(at, item.last)) return;
    Bytes now;
    item.Copy(at, now);
    Log(item, item.last, now, "a writer not seen at present " + std::to_string(GetPresentNumber()));
    item.last = now;
}

void WriteWatch::Run() {
    for (;;) {
        host::SleepNs(1000000);
        ReportChanges();
        std::for_each(&m_pItems[0], &m_pItems[m_Count], [this](Item& item) { Compare(item); });
        const host::ScopedWriteLock lock(m_FileReads);
        for (int i = 0; i < m_Count; ++i)
            if (const uint64_t at = m_pItems[i].address) Protect(at, m_pItems[i].GetSize(), host::Protection::Read);
    }
}

void WriteWatch::Evaluate() {
    for (int i = 0; i < m_Count; ++i) {
        Item& item = m_pItems[i];
        const std::optional<uint64_t> address = EvaluateGuestExpression(item.source.expression);
        if (!address || *address == 0 || *address == item.wanted || *address == item.refused) continue;
        if (!guest::GetMemory().Contains(*address, item.GetSize())) {   // (the host's memory: the kernel's writes into a closed page would fail)
            item.refused = *address;
            host::Log("watch: %s = %#llx is not guest memory: not watched", item.source.expression.c_str(), static_cast<Hex>(*address));
            continue;
        }
        item.wanted.store(*address, std::memory_order_release);
    }
}

}  // namespace

void UpdateWriteWatch() {
    static WriteWatch s_Watch(ParseGuestItems(host::GetSettings().Get(setting::DBG_WATCH), 4));
    if (!s_Watch.IsOn()) return;
    s_pWatch.store(&s_Watch, std::memory_order_release);
    s_Watch.Evaluate();
}

void BeginWatchedRead(uint64_t address, uint64_t size, const char* pPath) {
    if (size == 0) return;
    if (WriteWatch* pWatch = s_pWatch.load(std::memory_order_acquire)) {
        pWatch->GetFileReadLock().LockRead();
        t_IsInFileRead = true;
        Protect(address, size, host::Protection::ReadWrite);
    }
    OpenTexturesForRead(address, size, pPath);
}

void EndWatchedRead() {
    if (!t_IsInFileRead) return;
    t_IsInFileRead = false;
    s_pWatch.load(std::memory_order_acquire)->GetFileReadLock().UnlockRead();
}

}  // namespace ounce
