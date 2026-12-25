// The twin run's core (ounce_TwinCore.h, docs/twin.md)
#include "ounce/ounce_TwinCore.h"

#include <cerrno>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <initializer_list>

#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/futex.h>
#include <linux/seccomp.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include "guest/hos_guest.h"
#include "nn/types.h"
#include "nn/util/util_BitUtil.h"

namespace ounce::twin {
namespace {

constexpr uint64_t kPage = 4096;
/// the pages the two runs may write together
constexpr uint32_t kMaxPages = 1u << 15;
constexpr uint32_t kNone = ~0u;
/// the differing runs a report prints (it counts them all)
constexpr int kShownRuns = 24;
constexpr size_t kSharedSize = 256 << 10;
constexpr int kWaitSeconds = 5;

/// what the child tells the parent: memory the two share (MAP_SHARED), made once
struct Shared {
    volatile uint32_t phase;     // 0 setting up, 1 the game's body, 2 the port, 3 comparing
    volatile uint32_t outcome;   // Outcome
    volatile uint32_t length;
    char text[kSharedSize - 12];
};
Shared* s_pShared;

// ---- the child's (one thread; host memory, never protected)
struct Page {
    uint64_t address;
    uint8_t wrote;   // bit 0: the game's body, bit 1: the port
    uint8_t gone;    // unmapped after it: bit 0 by the game's body, bit 1 by the port
    uint32_t game;   // the page's index in what the game's body left (GameSide), kNone if it did not write it
    uint32_t writer;   // the code that first wrote it, its offset in the executable (kNone: outside it)
};
bool s_InChild;
const Call* s_pCall;
int s_Phase;
Page* s_pPages;
uint32_t s_PageCount;
uint32_t* s_pSlots;          // 2 * kMaxPages: a page's index + 1, by its address
unsigned char* s_pBefore;    // each page's bytes before the side that wrote it ran
alignas(16) unsigned char s_Context[0x1000];

/// What the game's body left, in memory its process shares with the port's: the game's body runs in a process of its
/// own, forked from the port's before either ran, so the two start from the same state, the host's memory too (the
/// runtime's books of the guest's memory, libs' statics), and neither has anything to put back
constexpr int kHosts = 8;
struct GameSide {
    volatile uint32_t done;
    uint32_t pageCount;
    unsigned char result[16];
    unsigned char hosts[kHosts][64];
    uint64_t addresses[kMaxPages];
    uint8_t gone[kMaxPages];   // (the body unmapped the page after it wrote it)
    uint32_t writers[kMaxPages];   // (Page::writer, the game's body's)
};
GameSide* s_pSide;
/// the game's body's stack (GameBody): a stack of its own, in the child's memory
Range s_BodyStack;
constexpr uint64_t kBodyStackSize = 8 << 20;
unsigned char* s_pGameBytes;   // each page's bytes as the game's body left them, by its index in GameSide

void Say(const char* pFormat, ...) __attribute__((format(printf, 1, 2)));
void Say(const char* pFormat, ...) {
    Shared& s = *s_pShared;
    if (s.length >= sizeof s.text - 1) return;
    va_list args;
    va_start(args, pFormat);
    const int n = vsnprintf(s.text + s.length, sizeof s.text - s.length, pFormat, args);
    va_end(args);
    if (n > 0) s.length = s.length + n < sizeof s.text - 1 ? s.length + n : uint32_t(sizeof s.text - 1);
}

const char* PhaseName(uint32_t phase) {
    return phase == 1 ? "the game's body" : phase == 2 ? "the port" : phase == 3 ? "the comparison" : "the set-up";
}

uint64_t s_FaultCode;   // (a fault's code: its offset in the executable, 0 none)

/// The memory shared with the GPU (Call::pShared), in the child: each piece (a part of one mapping) moved aside, its place
/// the child's own memory, filled a page at a time as it is first touched (Fill)
struct Lazy {
    uint64_t base, size;
    uint64_t aside;   // (where the shared mapping is now: the GPU's bytes, read when a page is filled)
    uint64_t first;   // (the index of its first page in s_pFilled)
};
constexpr int kMaxLazy = 4096;
Lazy s_Lazy[kMaxLazy];
int s_LazyCount;
uint8_t* s_pFilled;   // a bit a page of the pieces: filled in this process (its own memory: the game's body's is its own)
/// The pages the game's body filled, as it was given them, in memory its process shares with the port's: the port is
/// given the same bytes, though the GPU may have written them since. (Full: the port reads them as they are then)
constexpr uint32_t kMaxFills = 8192;
struct FillStore {
    uint32_t count;
    uint32_t slots[2 * kMaxFills];   // (an index + 1, by the page's address)
    uint64_t addresses[kMaxFills];
};
FillStore* s_pFills;
unsigned char* s_pFillBytes;

[[noreturn]] void Fail(const char* pWhy, uint64_t value, bool hex = true) {
    Say(hex ? "%s call %u: failed: %s: %s %#llx\n" : "%s call %u: failed: %s: %s %llu\n", s_pCall->pLabel, s_pCall->number,
        PhaseName(s_Phase), pWhy, (unsigned long long)value);
    if (s_FaultCode) Say("  the fault's code: the executable +%#llx (addr2line -f names the function)\n", (unsigned long long)s_FaultCode);
    s_pShared->outcome = uint32_t(Outcome::Failed);
    _exit(2);
}

/// whether the page is mapped (a function may unmap memory it wrote: a freed address region)
bool Mapped(uint64_t page) {
    unsigned char resident;
    return mincore(reinterpret_cast<void*>(page), kPage, &resident) == 0 || errno != ENOMEM;
}

const Lazy* LazyOf(uint64_t a) {
    for (int i = 0; i < s_LazyCount; i++)
        if (a - s_Lazy[i].base < s_Lazy[i].size) return &s_Lazy[i];
    return nullptr;
}

/// A page of the memory shared with the GPU, touched for the first time in this process: its bytes put in (the game's
/// body's, when it filled the page, else the GPU's), then read-only, as the guest's protected pages are (a write
/// faults again and is kept). False when a is in no such page that is still unfilled
bool Fill(uint64_t a) {
    const Lazy* pLazy = LazyOf(a);
    if (pLazy == nullptr) return false;
    const uint64_t page = a & ~(kPage - 1), bit = pLazy->first + (page - pLazy->base) / kPage;
    if ((s_pFilled[bit >> 3] >> (bit & 7)) & 1) return false;
    const void* pFrom = reinterpret_cast<const void*>(pLazy->aside + (page - pLazy->base));
    FillStore& store = *s_pFills;
    uint32_t h = uint32_t((page >> 12) * 0x9E3779B1u) & (2 * kMaxFills - 1);
    for (; store.slots[h] != 0; h = (h + 1) & (2 * kMaxFills - 1)) {
        if (store.addresses[store.slots[h] - 1] == page) {
            pFrom = s_pFillBytes + uint64_t(store.slots[h] - 1) * kPage;
            break;
        }
    }
    if (mprotect(reinterpret_cast<void*>(page), kPage, PROT_READ | PROT_WRITE) != 0) Fail("mprotect", page);
    std::memcpy(reinterpret_cast<void*>(page), pFrom, kPage);
    if (s_Phase == 1 && store.slots[h] == 0 && store.count < kMaxFills) {
        const uint32_t i = store.count++;
        store.addresses[i] = page;
        std::memcpy(s_pFillBytes + uint64_t(i) * kPage, reinterpret_cast<const void*>(page), kPage);
        store.slots[h] = i + 1;
    }
    if (mprotect(reinterpret_cast<void*>(page), kPage, PROT_READ) != 0) Fail("mprotect", page);
    s_pFilled[bit >> 3] |= uint8_t(1u << (bit & 7));
    return true;
}

/// Write-protects a range of the guest's memory. A part of it may have been unmapped since the parent read the ranges
/// (another thread freed it before the fork): what is still mapped of it is protected, from /proc/self/maps, the rest
/// left out. Before the filter (it opens a file); no allocation (another thread of the parent's may have held malloc's)
/// Calls f(lo, hi) for each mapping's part of [base, base + size), from /proc/self/maps as it was at the first call (read
/// once, before the filter, since it opens a file; no allocation)
template <class F>
void ForEachMapped(uint64_t base, uint64_t size, F f) {
    static char* s_pMaps;
    static size_t s_MapsSize;
    if (!s_pMaps) {
        constexpr size_t kMax = 16 << 20;
        void* p = mmap(nullptr, kMax, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        const int fd = p == MAP_FAILED ? -1 : open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
        if (fd < 0) Fail("reading /proc/self/maps", uint64_t(errno), false);
        s_pMaps = static_cast<char*>(p);
        for (ssize_t n; s_MapsSize < kMax - 1 && (n = read(fd, s_pMaps + s_MapsSize, kMax - 1 - s_MapsSize)) > 0;) s_MapsSize += size_t(n);
        close(fd);
    }
    const uint64_t end = base + size;
    for (const char *p = s_pMaps, *pEnd = s_pMaps + s_MapsSize; p < pEnd;) {
        // (a line: lo-hi perms ...)
        uint64_t lo = 0, hi = 0;
        for (; p < pEnd && *p != '-'; p++) lo = lo * 16 + uint64_t(*p <= '9' ? *p - '0' : *p - 'a' + 10);
        for (p++; p < pEnd && *p != ' '; p++) hi = hi * 16 + uint64_t(*p <= '9' ? *p - '0' : *p - 'a' + 10);
        while (p < pEnd && *p++ != '\n') {}
        const uint64_t a = lo > base ? lo : base, b = hi < end ? hi : end;
        if (a < b) f(a, b);
    }
}

void Protect(uint64_t base, uint64_t size) {
    if (mprotect(reinterpret_cast<void*>(base), size, PROT_READ) == 0) return;
    if (errno != ENOMEM) Fail("mprotect of a range", base);
    ForEachMapped(base, size, [](uint64_t a, uint64_t b) {
        if (mprotect(reinterpret_cast<void*>(a), b - a, PROT_READ) != 0) Fail("mprotect of a range", a);
    });
}

/// Memory shared with the GPU made the child's own (Call::pShared): each mapping's part of it moved aside, and in its
/// place memory of the child's, no access until Fill puts a page's bytes in. The parent's mapping is left as it is
void MakeOwn(uint64_t base, uint64_t size) {
    ForEachMapped(base, size, [](uint64_t a, uint64_t b) {
        if (s_LazyCount == kMaxLazy) Fail("more pieces of memory shared with the GPU than a twin keeps", kMaxLazy);
        const size_t n = size_t(b - a);
        void* pAside = mmap(nullptr, n, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (pAside == MAP_FAILED) Fail("mmap", uint64_t(errno));
        pAside = mremap(reinterpret_cast<void*>(a), n, n, MREMAP_MAYMOVE | MREMAP_FIXED, pAside);
        if (pAside == MAP_FAILED) Fail("mremap of memory shared with the GPU", a);
        if (mmap(reinterpret_cast<void*>(a), n, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0) == MAP_FAILED)
            Fail("mmap", uint64_t(errno));
        const uint64_t first = s_LazyCount ? s_Lazy[s_LazyCount - 1].first + s_Lazy[s_LazyCount - 1].size / kPage : 0;
        s_Lazy[s_LazyCount++] = {a, b - a, reinterpret_cast<uint64_t>(pAside), first};
    });
}

bool Protected(uint64_t a) {
    for (int i = 0; i < s_pCall->rangeCount; i++)
        if (a - s_pCall->pRanges[i].base < s_pCall->pRanges[i].size) return true;
    return LazyOf(a) != nullptr;
}

bool Skipped(uint64_t a) {
    for (int i = 0; i < s_pCall->skipCount; i++)
        if (a - s_pCall->pSkips[i].base < s_pCall->pSkips[i].size) return true;
    for (int i = 0; i < s_pCall->hostCount; i++)
        if (a - s_pCall->pHosts[i].base < s_pCall->pHosts[i].size) return true;
    return false;
}

uint32_t Find(uint64_t page, bool add, bool keepBefore = true) {
    uint32_t h = uint32_t((page >> 12) * 0x9E3779B1u) & (2 * kMaxPages - 1);
    for (;; h = (h + 1) & (2 * kMaxPages - 1)) {
        if (s_pSlots[h] == 0) {
            if (!add) return kNone;
            if (s_PageCount == kMaxPages) Fail("wrote more pages than a twin keeps", kMaxPages);
            const uint32_t i = s_PageCount++;
            s_pPages[i] = {page, 0, 0, kNone, kNone};
            if (keepBefore) std::memcpy(s_pBefore + uint64_t(i) * kPage, reinterpret_cast<void*>(page), kPage);
            s_pSlots[h] = i + 1;
            return i;
        }
        if (s_pPages[s_pSlots[h] - 1].address == page) return s_pSlots[h] - 1;
    }
}

extern "C" const char __executable_start[], etext[];   // (the linker's: the executable's code)

/// the signalled code's offset in the executable, for addr2line (kNone: outside it, in the C library say)
uint32_t CodeOffset(const void* pUcontext) {
    const ucontext_t* pUc = static_cast<const ucontext_t*>(pUcontext);
#if defined(__x86_64__)
    const uint64_t pc = uint64_t(pUc->uc_mcontext.gregs[REG_RIP]);
#elif defined(__aarch64__)
    const uint64_t pc = uint64_t(pUc->uc_mcontext.pc);
#endif
    const uint64_t lo = reinterpret_cast<uint64_t>(__executable_start), hi = reinterpret_cast<uint64_t>(etext);
    return pc - lo < hi - lo && pc - lo < kNone ? uint32_t(pc - lo) : kNone;
}

void OnSignal(int signal, siginfo_t* pInfo, void* pUcontext) {
    const uint64_t a = reinterpret_cast<uint64_t>(pInfo->si_addr);
    // (memory shared with the GPU, touched first: its bytes put in, read-only; the access is made again)
    if (signal == SIGSEGV && pInfo->si_code == SEGV_ACCERR && s_Phase >= 1 && Fill(a)) return;
    if (signal == SIGSEGV && pInfo->si_code == SEGV_ACCERR && (s_Phase == 1 || s_Phase == 2) && Protected(a)) {
        // (a write to a protected page: kept as it was, then written)
        const uint64_t page = a & ~(kPage - 1);
        const uint32_t i = Find(page, true);
        s_pPages[i].wrote |= uint8_t(s_Phase);
        s_pPages[i].writer = CodeOffset(pUcontext);
        if (mprotect(reinterpret_cast<void*>(page), kPage, PROT_READ | PROT_WRITE) != 0) Fail("mprotect", page);
        return;
    }
    if (signal == SIGSYS) Fail("made the system call", uint64_t(pInfo->si_syscall), false);
    // (where: the code's offset in the executable, for addr2line, which names the lifted function or libs')
    if (const uint32_t code = CodeOffset(pUcontext); code != kNone) s_FaultCode = code;
    Fail(signal == SIGSEGV ? "faulted at" : signal == SIGABRT ? "aborted (signal)" : "stopped by signal", signal == SIGSEGV || signal == SIGBUS ? a : uint64_t(signal));
}

/// the child's system calls: memory, the clock, signals and leaving; a write goes nowhere (EBADF); a futex only wakes;
/// anything else (a file, the GPU's ioctl, a thread, a wait) stops it (SIGSYS)
void Filter() {
#if defined(__x86_64__)
    constexpr uint32_t kArch = AUDIT_ARCH_X86_64;
#elif defined(__aarch64__)
    constexpr uint32_t kArch = AUDIT_ARCH_AARCH64;
#endif
    static const uint32_t kAllowed[] = {SYS_mmap, SYS_munmap, SYS_mprotect, SYS_madvise, SYS_mremap, SYS_brk, SYS_rt_sigreturn,
                                        SYS_rt_sigprocmask, SYS_rt_sigaction, SYS_exit, SYS_exit_group, SYS_clock_gettime,
                                        SYS_gettid, SYS_getpid, SYS_tgkill, SYS_sched_yield, SYS_mincore};
    static const uint32_t kWrites[] = {SYS_write, SYS_writev, SYS_pwrite64, SYS_pwritev};
    sock_filter f[64];
    unsigned n = 0;
    f[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, NN_OFFSETOF(seccomp_data, arch));
    f[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, kArch, 1, 0);
    f[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
    f[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, NN_OFFSETOF(seccomp_data, nr));
    for (uint32_t nr : kAllowed) {
        f[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, nr, 0, 1);
        f[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
    }
    for (uint32_t nr : kWrites) {
        f[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, nr, 0, 1);
        f[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EBADF);
    }
    f[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_futex, 0, 4);
    f[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, NN_OFFSETOF(seccomp_data, args) + 8);
    f[n++] = BPF_STMT(BPF_ALU | BPF_AND | BPF_K, uint32_t(FUTEX_CMD_MASK));
    f[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, FUTEX_WAKE, 0, 1);
    f[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
    f[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRAP);
    sock_fprog prog = {static_cast<unsigned short>(n), f};
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) != 0) Fail("seccomp", uint64_t(errno));
}

uint64_t X(int reg) {
    uint64_t v;
    std::memcpy(&v, s_Context + HOS_CTX_X + 8 * reg, 8);
    return v;
}

/// whether the 8 bytes at a are guest memory that is still mapped (a word the report may read)
bool Readable(uint64_t a) {
    for (int i = 0; i < s_pCall->rangeCount; i++) {
        const Range& r = s_pCall->pRanges[i];
        if (a - r.base < r.size && r.size - (a - r.base) >= 8) return Mapped(a & ~(kPage - 1));
    }
    const Lazy* pLazy = LazyOf(a);
    return pLazy != nullptr && pLazy->size - (a - pLazy->base) >= 8;   // (filled when it is read)
}

/// where a byte is: from an argument's pointer (the field of the object), in the game's data, one pointer away from an
/// argument (a field of an object that a field of the argument's names: x0+0x338->+0x1c0), else its address
void Name(uint64_t a, char* pOut, size_t size) {
    constexpr uint64_t kNear = 0x10000;
    constexpr uint64_t kObject = 0x4000;   // (the argument's bytes searched for a pointer)
    int best = -1;
    uint64_t off = 0;
    for (int r = 0; r < 8; r++) {
        const uint64_t base = X(r);
        if (base >= 0x10000 && a >= base && a - base < kNear && (best < 0 || a - base < off)) best = r, off = a - base;
    }
    const Call& c = *s_pCall;
    if (best >= 0) {
        snprintf(pOut, size, "x%d+%#llx", best, (unsigned long long)off);
        return;
    }
    if (a - c.imageHost < c.imageSize) {
        snprintf(pOut, size, "g_%08llx", (unsigned long long)(c.imageGuest + (a - c.imageHost)));
        return;
    }
    // (the words are read as the port left them: an object's pointers that neither side changed)
    uint64_t field = 0;
    for (int r = 0; r < 8; r++) {
        const uint64_t base = X(r);
        if (base < 0x10000 || (base & 7) != 0) continue;
        uint64_t page = ~0ull;
        bool readable = false;
        for (uint64_t k = 0; k < kObject; k += 8) {
            if (((base + k) & ~(kPage - 1)) != page) page = (base + k) & ~(kPage - 1), readable = Readable(page);
            if (!readable) break;
            uint64_t p;
            std::memcpy(&p, reinterpret_cast<const void*>(base + k), 8);
            if (p >= 0x10000 && a >= p && a - p < kNear && (best < 0 || a - p < off)) best = r, field = k, off = a - p;
        }
    }
    if (best >= 0) snprintf(pOut, size, "x%d+%#llx->+%#llx", best, (unsigned long long)field, (unsigned long long)off);
    else snprintf(pOut, size, "%#llx", (unsigned long long)a);
}

uint32_t Ulps(uint32_t a, uint32_t b) {
    auto key = [](uint32_t v) -> int64_t { return (v & 0x80000000u) ? -int64_t(v & 0x7fffffffu) : int64_t(v); };
    const int64_t d = key(a) - key(b);
    return d < 0 ? uint32_t(-d) : uint32_t(d);
}
/// a float as data holds one: neither NaN nor infinite, and normal or 0 (a small whole number reads as a denormal)
bool IsNumber(uint32_t v) {
    const uint32_t e = v & 0x7f800000u;
    return e != 0x7f800000u && (e != 0 || (v & 0x7fffffffu) == 0);
}

/// one run of differing bytes [lo, hi) of a page: game's g, port's p (the page's bytes); true when every aligned word
/// that differs is a float 2 ulps or fewer from the other
bool Report(uint64_t page, const unsigned char* g, const unsigned char* p, uint32_t lo, uint32_t hi, bool show) {
    bool rounding = true;
    for (uint32_t w = lo & ~3u; w < hi; w += 4) {
        uint32_t a, b;
        std::memcpy(&a, g + w, 4);
        std::memcpy(&b, p + w, 4);
        if (a != b && (!IsNumber(a) || !IsNumber(b) || Ulps(a, b) > 2)) rounding = false;
    }
    if (!show) return rounding;
    char where[48];
    Name(page + lo, where, sizeof where);
    // (the 16-byte lines that hold the run, at most 32 bytes: the field and its neighbours)
    const uint32_t wlo = lo & ~15u, whi = ((hi + 15) & ~15u) < wlo + 32 ? (hi + 15) & ~15u : wlo + 32;
    Say("  %s: %u bytes%s: game", where, hi - lo, rounding ? " (rounding)" : "");
    for (uint32_t k = wlo; k < whi; k++) Say("%s%02x", k > wlo && k % 4 == 0 ? " " : k == wlo ? " " : "", g[k]);
    Say(", port");
    for (uint32_t k = wlo; k < whi; k++) Say("%s%02x", k > wlo && k % 4 == 0 ? " " : k == wlo ? " " : "", p[k]);
    if (wlo != lo) Say(" (from %+d)", int(wlo) - int(lo));
    int words = 0;
    for (uint32_t w = wlo; w < whi && words < 4; w += 4) {
        uint32_t a, b;
        std::memcpy(&a, g + w, 4);
        std::memcpy(&b, p + w, 4);
        if (a == b || !IsNumber(a) || !IsNumber(b)) continue;
        float fa, fb;
        std::memcpy(&fa, &a, 4);
        std::memcpy(&fb, &b, 4);
        Say("%s +%#x %.9g/%.9g (%u ulp)", words++ ? "," : "; as f32", w - wlo, double(fa), double(fb), Ulps(a, b));
    }
    Say("\n");
    return rounding;
}

void Sort(uint32_t* pOrder, uint32_t n) {
    for (uint32_t gap = n / 2; gap; gap /= 2)
        for (uint32_t i = gap; i < n; i++)
            for (uint32_t j = i; j >= gap && s_pPages[pOrder[j - gap]].address > s_pPages[pOrder[j]].address; j -= gap) {
                const uint32_t t = pOrder[j];
                pOrder[j] = pOrder[j - gap];
                pOrder[j - gap] = t;
            }
}

/// the game's body, in its own process (forked from the port's, which waits for it): what it wrote, its result and the
/// host-side fields as it left them go to GameSide
[[noreturn]] void GameBody(const Call& c, pid_t port) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);   // (the parent kills the port's process when it is late: this one goes with it)
    if (getppid() != port) _exit(2);
    // (a stack of its own: a lifted call of a replaced function leaves SP in the context as the caller's entry had it,
    // and the caller's locals, an argument's object among them, may lie below it. The arguments the call put on the
    // stack at its SP are copied to the top of the body's, where the body reads them)
    uint64_t callSp;
    std::memcpy(&callSp, reinterpret_cast<const unsigned char*>(c.pContext) + HOS_CTX_X + 31 * 8, sizeof callSp);
    const uint64_t sp = (s_BodyStack.base + s_BodyStack.size - kPage - c.stackSize) & ~uint64_t(15);
    if (c.stackSize) std::memcpy(reinterpret_cast<void*>(sp), reinterpret_cast<const void*>(callSp), c.stackSize);
    std::memcpy(reinterpret_cast<unsigned char*>(c.pContext) + HOS_CTX_X + 31 * 8, &sp, sizeof sp);
    Filter();
    s_Phase = 1;
    s_pShared->phase = 1;
    c.pGame(c.pContext);
    s_Phase = 3;
    GameSide& side = *s_pSide;
    for (uint32_t i = 0; i < s_PageCount; i++) {
        const uint64_t page = s_pPages[i].address;
        side.addresses[i] = page;
        side.gone[i] = !Mapped(page);
        side.writers[i] = s_pPages[i].writer;
        if (!side.gone[i]) std::memcpy(s_pGameBytes + uint64_t(i) * kPage, reinterpret_cast<const void*>(page), kPage);
    }
    side.pageCount = s_PageCount;
    std::memcpy(side.result, reinterpret_cast<unsigned char*>(c.pContext) + (c.result.reg == 'v' ? HOS_CTX_V : HOS_CTX_X), 16);
    for (int i = 0; i < c.hostCount && i < kHosts; i++)
        if (Mapped(c.pHosts[i].base & ~(kPage - 1)))
            std::memcpy(side.hosts[i], reinterpret_cast<const void*>(c.pHosts[i].base), c.pHosts[i].size < 64 ? c.pHosts[i].size : 64);
    side.done = 1;
    _exit(0);
}

[[noreturn]] void Child(const Call& c) {
    s_InChild = true;
    s_pCall = &c;
    s_Phase = 0;
    // (the pages' bytes: kept in memory of the child's own, committed as it is touched; the game's side's in memory
    // its process shares with this one)
    const size_t store = size_t(kMaxPages) * kPage;
    const size_t pageTables = size_t(kMaxPages) * (sizeof(Page) + 2 * sizeof(uint32_t) + sizeof(uint32_t));
    void* pMemory = mmap(nullptr, store + pageTables, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    const size_t sideSize = (sizeof(GameSide) + 4095) & ~size_t(4095);
    void* pShared = mmap(nullptr, sideSize + store, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (pMemory == MAP_FAILED || pShared == MAP_FAILED) Fail("mmap", uint64_t(errno));
    s_pBefore = static_cast<unsigned char*>(pMemory);
    s_pPages = reinterpret_cast<Page*>(s_pBefore + store);
    s_pSlots = reinterpret_cast<uint32_t*>(s_pPages + kMaxPages);
    uint32_t* pOrder = s_pSlots + 2 * kMaxPages;
    s_pSide = static_cast<GameSide*>(pShared);
    s_pGameBytes = static_cast<unsigned char*>(pShared) + sideSize;
    struct sigaction action = {};
    action.sa_sigaction = OnSignal;
    action.sa_flags = SA_SIGINFO;
    sigemptyset(&action.sa_mask);
    sigset_t unblock;
    sigemptyset(&unblock);
    for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT, SIGSYS}) {
        sigaction(s, &action, nullptr);
        sigaddset(&unblock, s);
    }
    sigprocmask(SIG_UNBLOCK, &unblock, nullptr);
    if (c.contextSize > sizeof s_Context) Fail("the context is larger than a twin keeps", c.contextSize);
    std::memcpy(s_Context, c.pContext, c.contextSize);
    if (c.pChildStart) c.pChildStart();
    for (int i = 0; i < c.rangeCount; i++) Protect(c.pRanges[i].base, c.pRanges[i].size);
    // (the memory shared with the GPU: the child's own from here; what the game's body filled, kept for the port)
    for (int i = 0; i < c.sharedCount; i++) MakeOwn(c.pShared[i].base, c.pShared[i].size);
    if (s_LazyCount) {
        const uint64_t pages = s_Lazy[s_LazyCount - 1].first + s_Lazy[s_LazyCount - 1].size / kPage;
        const size_t fillsSize = nn::util::AlignUp(sizeof(FillStore), kPage);
        void* pFills = mmap(nullptr, fillsSize + size_t(kMaxFills) * kPage, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        void* pFilled = mmap(nullptr, size_t(pages + 7) / 8, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (pFills == MAP_FAILED || pFilled == MAP_FAILED) Fail("mmap", uint64_t(errno));
        s_pFills = static_cast<FillStore*>(pFills);
        s_pFillBytes = static_cast<unsigned char*>(pFills) + fillsSize;
        s_pFilled = static_cast<uint8_t*>(pFilled);
    }

    // (the game's body, in a process of its own, on a stack of its own)
    void* pBodyStack = mmap(nullptr, kBodyStackSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (pBodyStack == MAP_FAILED) Fail("mmap", uint64_t(errno));
    s_BodyStack = {reinterpret_cast<uint64_t>(pBodyStack), kBodyStackSize};
    const uint32_t said = s_pShared->length;
    const pid_t self = getpid(), game = _Fork();
    if (game < 0) Fail("fork", uint64_t(errno));
    if (game == 0) GameBody(c, self);
    int status = 0;
    while (waitpid(game, &status, 0) < 0 && errno == EINTR) {}
    if (!s_pSide->done) {
        // (its failure is said, by itself; else how it ended)
        if (s_pShared->length == said) {
            s_Phase = 1;
            Fail(WIFSIGNALED(status) ? "ended by signal" : "ended with status", uint64_t(WIFSIGNALED(status) ? WTERMSIG(status) : WEXITSTATUS(status)), false);
        }
        _exit(2);
    }
    const GameSide& side = *s_pSide;
    const int hostCount = c.hostCount < kHosts ? c.hostCount : kHosts;

    // (libs' port, from the same state)
    Filter();
    s_Phase = 2;
    s_pShared->phase = 2;
    c.pPort(c.pContext);
    unsigned char result[2][16];
    std::memcpy(result[0], side.result, 16);
    std::memcpy(result[1], reinterpret_cast<unsigned char*>(c.pContext) + (c.result.reg == 'v' ? HOS_CTX_V : HOS_CTX_X), 16);
    s_Phase = 3;
    s_pShared->phase = 3;

    // (the comparison: every page either wrote, the game's bytes against the port's; the stack below SP left out)
    uint32_t port = 0;
    for (uint32_t i = 0; i < s_PageCount; i++) {
        s_pPages[i].gone = Mapped(s_pPages[i].address) ? 0 : 2;
        port++;
    }
    for (uint32_t j = 0; j < side.pageCount; j++) {
        // (a page the port did not write: its bytes now are those before either ran, if it is still mapped)
        const uint32_t i = Find(side.addresses[j], true, false);
        if (!(s_pPages[i].wrote & 2)) s_pPages[i].gone = Mapped(side.addresses[j]) ? 0 : 2;
        s_pPages[i].wrote |= 1;
        s_pPages[i].game = j;
        s_pPages[i].gone |= side.gone[j];
    }
    for (uint32_t i = 0; i < s_PageCount; i++) pOrder[i] = i;
    Sort(pOrder, s_PageCount);
    // (the result, then the bytes: counted first, for the summary, then printed)
    bool resultDiffers = false, rounding = true;
    uint64_t ra = 0, rb = 0;
    if (c.result.reg && std::memcmp(result[0], result[1], c.result.bytes) != 0) {
        resultDiffers = true;
        std::memcpy(&ra, result[0], c.result.bytes < 8 ? c.result.bytes : 8);
        std::memcpy(&rb, result[1], c.result.bytes < 8 ? c.result.bytes : 8);
        rounding = c.result.reg == 'v' && c.result.bytes == 4 && IsNumber(uint32_t(ra)) && IsNumber(uint32_t(rb)) && Ulps(uint32_t(ra), uint32_t(rb)) <= 2;
    }
    uint32_t runs = 0, bytes = 0;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            const Outcome outcome = runs == 0 && !resultDiffers ? Outcome::Same : rounding ? Outcome::Rounding : Outcome::Differs;
            if (outcome == Outcome::Same)
                Say("%s call %u: same (%u pages by the game, %u by the port)\n", c.pLabel, c.number, side.pageCount, port);
            else
                Say("%s call %u: %s: %u runs, %u bytes%s (%u pages by the game, %u by the port)\n", c.pLabel, c.number,
                    OutcomeName(outcome), runs, bytes, resultDiffers ? ", the result" : "", side.pageCount, port);
            s_pShared->outcome = uint32_t(outcome);
            if (resultDiffers) {
                Say("  result %c0 (%u bytes): game %#llx, port %#llx", c.result.reg, c.result.bytes, (unsigned long long)ra, (unsigned long long)rb);
                if (c.result.reg == 'v' && c.result.bytes == 4) {
                    float fa, fb;
                    std::memcpy(&fa, &ra, 4);
                    std::memcpy(&fb, &rb, 4);
                    Say("; as f32 %.9g/%.9g (%u ulp)", double(fa), double(fb), Ulps(uint32_t(ra), uint32_t(rb)));
                }
                Say("\n");
            }
            if (outcome == Outcome::Same) break;
        }
        uint32_t shown = 0;
        for (uint32_t k = 0; k < s_PageCount; k++) {
            const Page& pg = s_pPages[pOrder[k]];
            const uint64_t page = pg.address;
            if (pg.gone == 3) continue;   // (both unmapped it)
            if (pg.gone) {
                // (one side unmapped a page it wrote, the other left it mapped)
                rounding = false;
                if (pass == 0) {
                    runs++;
                    bytes += kPage;
                } else if (shown++ < kShownRuns) {
                    char where[48];
                    Name(page, where, sizeof where);
                    Say("  %s: the page: unmapped by %s, mapped by %s\n", where, pg.gone == 1 ? "the game's body" : "the port",
                        pg.gone == 1 ? "the port" : "the game's body");
                }
                continue;
            }
            const unsigned char* g = (pg.wrote & 1) ? s_pGameBytes + uint64_t(pg.game) * kPage : s_pBefore + uint64_t(pOrder[k]) * kPage;
            const unsigned char* p = reinterpret_cast<const unsigned char*>(page);
            if (std::memcmp(g, p, kPage) == 0) continue;
            auto differs = [&](uint32_t at) { return g[at] != p[at] && !Skipped(page + at); };
            bool writersSaid = false;
            for (uint32_t at = 0; at < kPage;) {
                if (!differs(at)) {
                    at++;
                    continue;
                }
                // (a run: differing bytes with gaps of fewer than 8 equal ones)
                uint32_t last = at;
                for (uint32_t e = at + 1; e < kPage && e - last < 8; e++)
                    if (differs(e)) last = e;
                if (pass == 0) {
                    rounding &= Report(page, g, p, at, last + 1, false);
                    runs++;
                    bytes += last + 1 - at;
                } else if (shown++ < kShownRuns) {
                    Report(page, g, p, at, last + 1, true);
                    if (!writersSaid) {
                        // (under a page's first run: the code that first wrote the page, each side's)
                        writersSaid = true;
                        const uint32_t writers[2] = {pg.game != kNone ? side.writers[pg.game] : kNone, (pg.wrote & 2) ? pg.writer : kNone};
                        Say("    the page first written");
                        for (int s = 0; s < 2; s++) {
                            Say(s == 0 ? " by the game's body " : ", by the port ");
                            if (!(pg.wrote & (1 << s))) Say("not at all");
                            else if (writers[s] == kNone) Say("outside the executable");
                            else Say("at the executable +%#x", writers[s]);
                        }
                        Say(" (addr2line -f names the function)\n");
                    }
                }
                at = last + 1;
            }
        }
    }
    if (runs > kShownRuns) Say("  (%u more runs)\n", runs - kShownRuns);
    for (int i = 0; i < hostCount; i++) {
        const HostField& h = c.pHosts[i];
        if (!Mapped(h.base & ~(kPage - 1)) || std::memcmp(side.hosts[i], reinterpret_cast<const void*>(h.base), h.size < 64 ? h.size : 64) == 0) continue;
        char where[48];
        Name(h.base, where, sizeof where);
        Say("  host-side %s: %llu bytes (%s): not compared\n", where, (unsigned long long)h.size, h.pWhat);
    }
    _exit(0);
}

}  // namespace

const char* OutcomeName(Outcome outcome) {
    switch (outcome) {
        case Outcome::Same: return "same";
        case Outcome::Rounding: return "rounding";
        case Outcome::Differs: return "differs";
        case Outcome::Failed: break;
    }
    return "failed";
}

bool InChild() {
    return s_InChild;
}

void RefuseGpu(const char* pWhat) {
    if (!s_InChild || (s_Phase != 1 && s_Phase != 2)) return;
    Say("%s call %u: failed: %s reaches the GPU (%s): ounce twin compares no function that records or submits GPU work (docs/twin.md)\n",
        s_pCall->pLabel, s_pCall->number, PhaseName(s_Phase), pWhat);
    s_pShared->outcome = uint32_t(Outcome::Failed);
    _exit(2);
}

Outcome Run(const Call& call, char* pOut, size_t outSize) {
    pOut[0] = 0;
    if (!s_pShared) {
        void* p = mmap(nullptr, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) {
            snprintf(pOut, outSize, "%s call %u: failed: no shared memory (%d)\n", call.pLabel, call.number, errno);
            return Outcome::Failed;
        }
        s_pShared = static_cast<Shared*>(p);
    }
    s_pShared->phase = 0;
    s_pShared->outcome = uint32_t(Outcome::Failed);
    s_pShared->length = 0;
    const pid_t pid = _Fork();
    if (pid < 0) {
        snprintf(pOut, outSize, "%s call %u: failed: fork (%d)\n", call.pLabel, call.number, errno);
        return Outcome::Failed;
    }
    if (pid == 0) Child(call);
    timespec start, now;
    clock_gettime(CLOCK_MONOTONIC, &start);
    int status = 0;
    bool late = false;
    for (;;) {
        const pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid || (r < 0 && errno != EINTR)) break;
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec - start.tv_sec >= kWaitSeconds) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            late = true;
            break;
        }
        const timespec pause = {0, 200000};
        nanosleep(&pause, nullptr);
    }
    const Shared& s = *s_pShared;
    const size_t n = s.length < outSize - 1 ? s.length : outSize - 1;
    std::memcpy(pOut, s.text, n);
    pOut[n] = 0;
    Outcome outcome = Outcome(s.outcome);
    if (late || (n == 0 && outcome == Outcome::Failed)) {
        const size_t at = strlen(pOut);
        if (late)
            snprintf(pOut + at, outSize - at, "%s call %u: failed: %s did not end in %d s\n", call.pLabel, call.number, PhaseName(s.phase), kWaitSeconds);
        else
            snprintf(pOut + at, outSize - at, "%s call %u: failed: the child ended in %s (status %#x)\n", call.pLabel, call.number, PhaseName(s.phase), status);
        outcome = Outcome::Failed;
    }
    return outcome;
}

}  // namespace ounce::twin
