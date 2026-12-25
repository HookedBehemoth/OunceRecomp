#include "host/host_PageWatch.h"

#include <atomic>
#include <bit>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/fs.h>
#include <linux/userfaultfd.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "host/host_Fault.h"
#include "host/host_Mutex.h"
#include "host_PageWatch.h"
#include "host_WatchCallbacks.h"

// (the game build's sysroot has Linux 5.15's headers: userfaultfd's asynchronous write protection and PAGEMAP_SCAN, Linux
// 6.7's, as the kernel defines them. The running kernel's answer decides whether they are used)
#ifndef UFFD_FEATURE_WP_UNPOPULATED
#define UFFD_FEATURE_WP_UNPOPULATED (1 << 13)
#endif
#ifndef UFFD_FEATURE_WP_ASYNC
#define UFFD_FEATURE_WP_ASYNC (1 << 15)
#endif
#ifndef PAGEMAP_SCAN
#include <linux/ioctl.h>
#include <linux/types.h>
#define PAGE_IS_WRITTEN (1 << 1)
struct page_region {
    __u64 start, end, categories;
};
#define PM_SCAN_WP_MATCHING (1 << 0)
struct pm_scan_arg {
    __u64 size, flags, start, end, walk_end, vec, vec_len, max_pages, category_inverted, category_mask, category_anyof_mask,
        return_mask;
};
#define PAGEMAP_SCAN _IOWR('f', 16, struct pm_scan_arg)
#endif

namespace host {

namespace {

constexpr size_t kPageShift = 12;
constexpr uintptr_t kPageMask = (uintptr_t{1} << kPageShift) - 1;

/// A range of addresses, page-aligned
struct Span {
    uintptr_t begin;
    uintptr_t end;

    size_t GetPageCount() const { return (end - begin) >> kPageShift; }
};

Span ToSpan(void* pAddress, size_t size) {
    const uintptr_t begin = reinterpret_cast<uintptr_t>(pAddress);
    return {begin, begin + size};
}

int Protect(uintptr_t begin, size_t size, int protection) { return mprotect(reinterpret_cast<void*>(begin), size, protection); }

/// Adds [begin, end) to the runs, to the last one when they touch
void AddRun(std::span<PageRun> runs, size_t& count, uint64_t begin, uint64_t end) {
    if (count != 0 && runs[count - 1].end == begin) {
        runs[count - 1].end = end;
    } else {
        runs[count++] = {begin, end};
    }
}

/// The kernel's own write protection: with UFFD_FEATURE_WP_ASYNC a write clears a page's protection in the kernel, without a
/// fault that user space sees, and PAGEMAP_SCAN finds the written pages and protects them again in one system call.
/// Unprivileged (UFFD_USER_MODE_ONLY)
class KernelWatch {
public:
    /// False: the kernel is older, or a sandbox refuses it
    bool Open() {
        const int fault = static_cast<int>(syscall(SYS_userfaultfd, O_CLOEXEC | O_NONBLOCK | UFFD_USER_MODE_ONLY));
        if (fault < 0) return false;
        uffdio_api api{};
        api.api = UFFD_API;
        api.features = UFFD_FEATURE_WP_ASYNC | UFFD_FEATURE_WP_UNPOPULATED;
        const int pagemap = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC);
        if (ioctl(fault, UFFDIO_API, &api) != 0 || pagemap < 0) {
            close(fault);
            if (pagemap >= 0) close(pagemap);
            return false;
        }
        m_Fault = fault;
        m_Pagemap = pagemap;
        return true;
    }

    Error Watch(Span span) {
        uffdio_register range{};
        range.range = ToRange(span);
        range.mode = UFFDIO_REGISTER_MODE_WP;
        if (ioctl(m_Fault, UFFDIO_REGISTER, &range) != 0) return Error::Failed;
        if (SetProtected(span, true) != 0) {
            (void)ioctl(m_Fault, UFFDIO_UNREGISTER, &range.range);
            return Error::Failed;
        }
        return Error::None;
    }

    Error Unwatch(Span span) {
        (void)SetProtected(span, false);
        uffdio_range range = ToRange(span);
        return ioctl(m_Fault, UFFDIO_UNREGISTER, &range) == 0 ? Error::None : Error::Failed;
    }

    int64_t TakeWritten(Span span, std::span<PageRun> runs) {
        constexpr size_t kBatch = 256;
        page_region regions[kBatch];
        pm_scan_arg scan{};
        scan.size = sizeof(scan);
        scan.flags = PM_SCAN_WP_MATCHING;
        scan.start = span.begin;
        scan.end = span.end;
        scan.vec = reinterpret_cast<uintptr_t>(regions);
        scan.category_mask = PAGE_IS_WRITTEN;
        scan.return_mask = PAGE_IS_WRITTEN;
        size_t count = 0;
        while (count < runs.size() && scan.start < scan.end) {
            const size_t room = runs.size() - count;
            scan.vec_len = room < kBatch ? room : kBatch;
            const long found = ioctl(m_Pagemap, PAGEMAP_SCAN, &scan);
            if (found < 0) return static_cast<int64_t>(Error::Failed);
            for (long i = 0; i < found; ++i) AddRun(runs, count, regions[i].start - span.begin, regions[i].end - span.begin);
            if (scan.walk_end >= scan.end) break;
            scan.start = scan.walk_end;
        }
        return static_cast<int64_t>(count);
    }

private:
    static uffdio_range ToRange(Span span) { return {span.begin, span.end - span.begin}; }

    int SetProtected(Span span, bool isProtected) {
        uffdio_writeprotect protect{};
        protect.range = ToRange(span);
        protect.mode = isProtected ? UFFDIO_WRITEPROTECT_MODE_WP : 0;
        return ioctl(m_Fault, UFFDIO_WRITEPROTECT, &protect);
    }

    int m_Fault = -1;
    int m_Pagemap = -1;
};

/// The watch by mprotect(PROT_READ) and a fault handler.
///
/// Each watched range keeps a bit a page. The invariant, kept under the range's spin lock: a page the watch has made
/// writable has its bit set. So any write that succeeds (the program's after its fault, or the kernel's into a buffer that
/// OpenForKernel opened) is reported by a later look: a look protects a page again before it clears the bit, and the caller
/// copies the page after the look. (A set bit on a page still read-only is harmless: reported once more.)
///
/// The ranges are a table sorted by address, never changed once published and replaced whole by Watch and Unwatch (under
/// the mutex). The fault handler (asked before every other one, on the signal stack) and OpenForKernel find a range by
/// binary search without a lock, inside an epoch: a reader counts itself on the epoch's parity, and a writer that replaced
/// the table flips the epoch and waits for the old parity's readers before it frees the old table or a removed range.
///
/// A writable page between read-only ones is a mapping of its own to the kernel (vm.max_map_count). While fewer pages than
/// a quarter of the limit are writable, a fault opens its page alone and the reports stay exact; beyond that the aligned
/// block of 64 pages around it, all marked written: more is reported than was written, never less. A look protects whole
/// runs, so the neighbours merge again. If an mprotect still fails, the whole range is opened and marked.
class FaultWatch {
public:
    void Open(size_t writablePages) {
        m_WritableLimit.store(writablePages != 0 ? writablePages : GetMappingLimit() / 4, std::memory_order_relaxed);
    }

    Error Watch(Span span) {
        const ScopedLock lock(m_Mutex);
        const Table* pTable = m_pTable.load(std::memory_order_relaxed);
        const size_t count = pTable ? pTable->count : 0, at = FindFirst(pTable, span.begin);
        if (at < count && pTable->GetRanges()[at]->span.begin < span.end) return Error::Invalid;   // (overlaps a watched one)
        Range* pRange = Range::Make(span);
        Table* pNew = Table::Make(count + 1);
        if (!pRange || !pNew) {
            std::free(pRange);
            std::free(pNew);
            return Error::NoMemory;
        }
        if (at != 0) std::memcpy(pNew->GetRanges(), pTable->GetRanges(), at * sizeof(Range*));
        pNew->GetRanges()[at] = pRange;
        if (count > at) std::memcpy(pNew->GetRanges() + at + 1, pTable->GetRanges() + at, (count - at) * sizeof(Range*));
        Publish(pNew);   // (before the protection: a fault on it finds the range)
        if (Protect(span.begin, span.end - span.begin, PROT_READ) != 0) {
            const int error = errno;
            (void)Protect(span.begin, span.end - span.begin, PROT_READ | PROT_WRITE);
            if (Remove(at)) std::free(pRange);
            return error == ENOMEM ? Error::NoMemory : Error::Failed;
        }
        return Error::None;
    }

    Error Unwatch(Span span) {
        const ScopedLock lock(m_Mutex);
        const Table* pTable = m_pTable.load(std::memory_order_relaxed);
        const size_t at = FindFirst(pTable, span.begin);
        if (!pTable || at >= pTable->count) return Error::Invalid;
        Range* pRange = pTable->GetRanges()[at];
        if (pRange->span.begin != span.begin || pRange->span.end != span.end) return Error::Invalid;
        // Writable first, dropped from the table after: a fault taken before this finds the range still, or finds none and is
        // resumed once (OnFault) onto the page that is writable by now
        m_HasUnwatched.store(true, std::memory_order_seq_cst);
        const Error error = Protect(span.begin, span.end - span.begin, PROT_READ | PROT_WRITE) != 0 ? Error::Failed : Error::None;
        if (!Remove(at)) {   // (kept, writable: reported as written from here on)
            const ScopedSpin spin(*pRange);
            MarkWritten(*pRange, 0, span.GetPageCount());
            return Error::NoMemory;
        }
        size_t written = 0;   // (nobody else reads pRange any more)
        for (size_t word = 0; word < pRange->GetWordCount(); ++word) {
            written += static_cast<size_t>(std::popcount(pRange->GetWritten()[word].load(std::memory_order_relaxed)));
        }
        m_WritablePages.fetch_sub(written, std::memory_order_relaxed);
        std::free(pRange);
        return error;
    }

    int64_t TakeWritten(Span span, std::span<PageRun> runs) {
        // (the mutex held: the table and its ranges stay; the ranges' own locks order this against faults and OpenForKernel)
        const ScopedLock lock(m_Mutex);
        const Table* pTable = m_pTable.load(std::memory_order_relaxed);
        size_t count = 0;
        for (size_t i = FindFirst(pTable, span.begin); pTable && i < pTable->count && pTable->GetRanges()[i]->span.begin < span.end; ++i) {
            if (!TakeWritten(*pTable->GetRanges()[i], span, runs, count)) break;
        }
        return static_cast<int64_t>(count);
    }

    FaultAnswer OnFault(const Fault& fault) {
        if (fault.kind != FaultKind::Access) return FaultAnswer::Pass;
#if defined(__x86_64__)
        if (!fault.isWrite) return FaultAnswer::Pass;   // (a read of a watched page never faults: someone else's protection)
#endif
        const int savedErrno = errno;
        const uintptr_t page = fault.address & ~kPageMask;
        FaultAnswer answer = FaultAnswer::Pass;
        bool isWatched = false;
        {
            const Reader reader(*this);
            if (Range* pRange = reader.Find(page)) {
                isWatched = true;
                size_t first = (page - pRange->span.begin) >> kPageShift, last = first + 1;
                if (m_WritablePages.load(std::memory_order_relaxed) >= m_WritableLimit.load(std::memory_order_relaxed)) {
                    const size_t pages = pRange->span.GetPageCount();
                    first &= ~size_t{63};
                    last = first + 64 < pages ? first + 64 : pages;
                }
                const ScopedSpin spin(*pRange);
                if (MakeWritable(*pRange, first, last)) answer = FaultAnswer::Resume;
            }
        }
        // A write fault on no watched page: the page may have been unwatched (made writable, then dropped from the table)
        // between the fault and this look. Resumed once: the write runs again, and faults again if it is not ours
        if (!isWatched && m_HasUnwatched.load(std::memory_order_acquire) && t_RetriedPage != page) {
            t_RetriedPage = page;
            answer = FaultAnswer::Resume;
        } else {
            t_RetriedPage = 0;
        }
        errno = savedErrno;
        return answer;
    }

    /// The kernel is about to write into [pAddress, pAddress + size), or it was changed behind the watch's back: its watched
    /// pages are marked written and made writable
    void OpenForKernel(void* pAddress, size_t size) {
        if (size == 0) return;
        const uintptr_t address = reinterpret_cast<uintptr_t>(pAddress);
        const uintptr_t limit = address + size < address ? UINTPTR_MAX : address + size;
        const Span span{address & ~kPageMask, limit > UINTPTR_MAX - kPageMask ? ~kPageMask : (limit + kPageMask) & ~kPageMask};
        const Reader reader(*this);
        const Table* pTable = reader.GetTable();
        for (size_t i = FindFirst(pTable, span.begin); pTable && i < pTable->count && pTable->GetRanges()[i]->span.begin < span.end; ++i) {
            Range& range = *pTable->GetRanges()[i];
            const uintptr_t begin = range.span.begin > span.begin ? range.span.begin : span.begin;
            const uintptr_t end = range.span.end < span.end ? range.span.end : span.end;
            const ScopedSpin spin(range);
            (void)MakeWritable(range, (begin - range.span.begin) >> kPageShift, (end - range.span.begin) >> kPageShift);
        }
    }

private:
    using Word = std::atomic<uint64_t>;

    /// (with its bits behind it, in one allocation that starts zeroed)
    struct Range {
        Span span;
        std::atomic<int> spin;

        static Range* Make(Span span) {
            const size_t words = (span.GetPageCount() + 63) / 64;
            Range* pRange = static_cast<Range*>(std::calloc(1, sizeof(Range) + words * sizeof(Word)));
            if (pRange) pRange->span = span;
            return pRange;
        }
        size_t GetWordCount() const { return (span.GetPageCount() + 63) / 64; }
        Word* GetWritten() { return reinterpret_cast<Word*>(this + 1); }
    };

    /// (with its ranges behind it)
    struct Table {
        size_t count;

        static Table* Make(size_t count) {
            Table* pTable = static_cast<Table*>(std::malloc(sizeof(Table) + count * sizeof(Range*)));
            if (pTable) pTable->count = count;
            return pTable;
        }
        Range** GetRanges() { return reinterpret_cast<Range**>(this + 1); }
        Range* const* GetRanges() const { return reinterpret_cast<Range* const*>(this + 1); }
    };

    /// A range's lock, async-signal-safe: no system call but sched_yield
    class ScopedSpin {
    public:
        explicit ScopedSpin(Range& range) : m_Range(range) {
            while (m_Range.spin.exchange(1, std::memory_order_acquire) != 0) {
                while (m_Range.spin.load(std::memory_order_relaxed) != 0) sched_yield();
            }
        }
        ~ScopedSpin() { m_Range.spin.store(0, std::memory_order_release); }
        ScopedSpin(const ScopedSpin&) = delete;

    private:
        Range& m_Range;
    };

    /// The table, which stays while this lives
    class Reader {
    public:
        explicit Reader(FaultWatch& watch) : m_Watch(watch) {
            for (;;) {
                m_Epoch = m_Watch.m_Epoch.load(std::memory_order_seq_cst);
                m_Watch.m_Readers[m_Epoch & 1].fetch_add(1, std::memory_order_seq_cst);
                if (m_Watch.m_Epoch.load(std::memory_order_seq_cst) == m_Epoch) break;
                m_Watch.m_Readers[m_Epoch & 1].fetch_sub(1, std::memory_order_seq_cst);   // (a writer flipped it meanwhile)
            }
            m_pTable = m_Watch.m_pTable.load(std::memory_order_acquire);
        }
        ~Reader() { m_Watch.m_Readers[m_Epoch & 1].fetch_sub(1, std::memory_order_seq_cst); }
        Reader(const Reader&) = delete;

        const Table* GetTable() const { return m_pTable; }
        /// The range that holds the page
        Range* Find(uintptr_t page) const {
            const size_t i = FindFirst(m_pTable, page);
            return m_pTable && i < m_pTable->count && m_pTable->GetRanges()[i]->span.begin <= page ? m_pTable->GetRanges()[i] : nullptr;
        }

    private:
        FaultWatch& m_Watch;
        unsigned m_Epoch;
        const Table* m_pTable;
    };

    /// (the mutex held) The new table in place, and the old one freed once no reader can still hold it
    void Publish(Table* pTable) {
        Table* pOld = m_pTable.exchange(pTable, std::memory_order_seq_cst);
        const unsigned epoch = m_Epoch.load(std::memory_order_relaxed);
        m_Epoch.store(epoch + 1, std::memory_order_seq_cst);
        while (m_Readers[epoch & 1].load(std::memory_order_seq_cst) != 0) sched_yield();
        std::free(pOld);
    }

    /// (the mutex held) The table without that range, which is the caller's to free after it. False: no memory
    bool Remove(size_t at) {
        const Table* pTable = m_pTable.load(std::memory_order_relaxed);
        Table* pNew = Table::Make(pTable->count - 1);
        if (!pNew) return false;
        std::memcpy(pNew->GetRanges(), pTable->GetRanges(), at * sizeof(Range*));
        std::memcpy(pNew->GetRanges() + at, pTable->GetRanges() + at + 1, (pTable->count - at - 1) * sizeof(Range*));
        Publish(pNew);
        return true;
    }

    /// The first range that ends above the address
    static size_t FindFirst(const Table* pTable, uintptr_t address) {
        size_t low = 0, high = pTable ? pTable->count : 0;
        while (low < high) {
            const size_t middle = low + (high - low) / 2;
            if (pTable->GetRanges()[middle]->span.end > address) {
                high = middle;
            } else {
                low = middle + 1;
            }
        }
        return low;
    }

    /// Bits [first, last) of a word
    static uint64_t GetBits(size_t first, size_t last) {
        return (last - first >= 64 ? ~uint64_t{0} : (uint64_t{1} << (last - first)) - 1) << first;
    }

    /// (the range's lock held)
    void MarkWritten(Range& range, size_t first, size_t last) {
        size_t added = 0;
        while (first < last) {
            const size_t word = first / 64, end = last - word * 64 < 64 ? last - word * 64 : 64;
            const uint64_t bits = GetBits(first % 64, end);
            const uint64_t before = range.GetWritten()[word].fetch_or(bits, std::memory_order_relaxed);
            added += static_cast<size_t>(std::popcount(bits & ~before));
            first = word * 64 + end;
        }
        if (added != 0) m_WritablePages.fetch_add(added, std::memory_order_relaxed);
    }

    /// (the range's lock held) Pages [first, last) marked written, then made writable; else the whole range. False: not
    /// even that
    bool MakeWritable(Range& range, size_t first, size_t last) {
        MarkWritten(range, first, last);
        if (Protect(range.span.begin + (first << kPageShift), (last - first) << kPageShift, PROT_READ | PROT_WRITE) == 0) return true;
        MarkWritten(range, 0, range.span.GetPageCount());
        return Protect(range.span.begin, range.span.end - range.span.begin, PROT_READ | PROT_WRITE) == 0;
    }

    /// One range's written pages in `span`. False: `runs` is full
    bool TakeWritten(Range& range, Span span, std::span<PageRun> runs, size_t& count) {
        const uintptr_t begin = range.span.begin > span.begin ? range.span.begin : span.begin;
        const uintptr_t end = range.span.end < span.end ? range.span.end : span.end;
        const size_t first = (begin - range.span.begin) >> kPageShift, last = (end - range.span.begin) >> kPageShift;
        for (size_t word = first / 64; word * 64 < last; ++word) {
            Word& written = range.GetWritten()[word];
            if (written.load(std::memory_order_acquire) == 0) continue;
            const size_t from = first > word * 64 ? first - word * 64 : 0;
            const size_t to = last < (word + 1) * 64 ? last - word * 64 : 64;
            // Under the range's lock the bits are stable: each run of written pages that fits in `runs` is protected again
            // before its bits are cleared, so a page is never writable and clean
            const ScopedSpin spin(range);
            uint64_t left = written.load(std::memory_order_relaxed) & GetBits(from, to), taken = 0;
            bool isFull = false;
            while (left != 0) {
                const size_t at = static_cast<size_t>(std::countr_zero(left));
                const size_t length = static_cast<size_t>(std::countr_one(left >> at));
                const uint64_t run = GetBits(at, at + length);
                left &= ~run;
                const uintptr_t address = range.span.begin + ((word * 64 + at) << kPageShift);
                const uint64_t runBegin = address - span.begin;
                const bool joins = count != 0 && runs[count - 1].end == runBegin;
                if (!joins && count >= runs.size()) {
                    isFull = true;
                    break;
                }
                // (when it cannot be protected again: reported, and left writable and written)
                if (Protect(address, length << kPageShift, PROT_READ) == 0) taken |= run;
                AddRun(runs, count, runBegin, runBegin + (length << kPageShift));
            }
            if (taken != 0) {
                written.fetch_and(~taken, std::memory_order_release);
                m_WritablePages.fetch_sub(static_cast<size_t>(std::popcount(taken)), std::memory_order_relaxed);
            }
            if (isFull) return false;
        }
        return true;
    }

    static size_t GetMappingLimit() {
        constexpr size_t kDefault = 65530;
        const int file = open("/proc/sys/vm/max_map_count", O_RDONLY | O_CLOEXEC);
        if (file < 0) return kDefault;
        char text[32];
        const ssize_t length = read(file, text, sizeof(text) - 1);
        close(file);
        if (length <= 0) return kDefault;
        text[length] = 0;
        const unsigned long long limit = std::strtoull(text, nullptr, 10);
        return limit != 0 ? static_cast<size_t>(limit) : kDefault;
    }

    /// The page whose write fault, no watched one's, was resumed once
    static constinit thread_local uintptr_t t_RetriedPage;

    Mutex m_Mutex;
    std::atomic<Table*> m_pTable{nullptr};
    std::atomic<unsigned> m_Epoch{0};
    std::atomic<unsigned> m_Readers[2]{};
    std::atomic<size_t> m_WritablePages{0};        ///< bits set, over all ranges
    std::atomic<size_t> m_WritableLimit{16384};    ///< writable pages before a fault opens a whole block
    std::atomic<bool> m_HasUnwatched{false};       ///< a fault may have raced an Unwatch
};

constinit thread_local uintptr_t FaultWatch::t_RetriedPage = 0;

enum class WatchMode : int { None, Kernel, Fault };

constinit KernelWatch s_KernelWatch;
constinit FaultWatch s_FaultWatch;
constinit Mutex s_ModeMutex;
constinit std::atomic<WatchMode> s_Mode{WatchMode::None};
constinit bool s_IsFallbackAsked = false;
constinit size_t s_FallbackWritablePages = 0;

WatchMode GetMode() { return s_Mode.load(std::memory_order_acquire); }

/// The watch chosen, at the first use
WatchMode ChooseMode() {
    if (const WatchMode mode = GetMode(); mode != WatchMode::None) return mode;
    const ScopedLock lock(s_ModeMutex);
    if (const WatchMode mode = GetMode(); mode != WatchMode::None) return mode;
    if (!s_IsFallbackAsked && s_KernelWatch.Open()) {
        s_Mode.store(WatchMode::Kernel, std::memory_order_release);
        return WatchMode::Kernel;
    }
    s_FaultWatch.Open(s_FallbackWritablePages);
    SetWatchCallbacks([](const Fault& fault) { return s_FaultWatch.OnFault(fault); },
                  [](void* pAddress, size_t size) { s_FaultWatch.OpenForKernel(pAddress, size); });
    s_Mode.store(WatchMode::Fault, std::memory_order_release);
    return WatchMode::Fault;
}

bool IsPageRange(void* pAddress, size_t size) {
    const uintptr_t address = reinterpret_cast<uintptr_t>(pAddress);
    return address != 0 && size != 0 && ((address | size) & kPageMask) == 0;
}

}  // namespace

Error WatchPages(void* pAddress, size_t size) {
    if (!IsPageRange(pAddress, size) || reinterpret_cast<uintptr_t>(pAddress) + size < size) return Error::Invalid;
    const Span span = ToSpan(pAddress, size);
    return ChooseMode() == WatchMode::Kernel ? s_KernelWatch.Watch(span) : s_FaultWatch.Watch(span);
}

Error UnwatchPages(void* pAddress, size_t size) {
    if (!IsPageRange(pAddress, size)) return Error::Invalid;
    switch (GetMode()) {
        case WatchMode::None: return Error::None;
        case WatchMode::Kernel: return s_KernelWatch.Unwatch(ToSpan(pAddress, size));
        case WatchMode::Fault: break;
    }
    return s_FaultWatch.Unwatch(ToSpan(pAddress, size));
}

int64_t TakeWrittenPages(void* pAddress, size_t size, std::span<PageRun> runs) {
    if (!IsPageRange(pAddress, size) || runs.empty()) return static_cast<int64_t>(Error::Invalid);
    switch (GetMode()) {
        case WatchMode::None: return static_cast<int64_t>(Error::Invalid);
        case WatchMode::Kernel: return s_KernelWatch.TakeWritten(ToSpan(pAddress, size), runs);
        case WatchMode::Fault: break;
    }
    return s_FaultWatch.TakeWritten(ToSpan(pAddress, size), runs);
}

Error UseFallbackPageWatch(size_t writablePages) {
    const ScopedLock lock(s_ModeMutex);
    if (GetMode() != WatchMode::None) return Error::Invalid;
    s_IsFallbackAsked = true;
    s_FallbackWritablePages = writablePages;
    return Error::None;
}

void NotePagesChanged(void* pAddress, size_t size) {
    if (GetMode() == WatchMode::Fault) s_FaultWatch.OpenForKernel(pAddress, size);
}

}  // namespace host
