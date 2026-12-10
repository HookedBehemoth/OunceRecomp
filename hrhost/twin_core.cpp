// The twin run's core (twin_core.h, docs/twin.md)
#include "twin_core.h"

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
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include "hos_guest.h"

namespace hrhost::twin {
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
};
bool s_InChild;
const Call* s_pCall;
int s_Phase;
Page* s_pPages;
uint32_t s_PageCount;
uint32_t* s_pSlots;          // 2 * kMaxPages: a page's index + 1, by its address
unsigned char* s_pBefore;    // each page's bytes before either ran
unsigned char* s_pGame;      // each page's bytes as the game's body left them
alignas(16) unsigned char s_Context[0x1000];

/// a GPU-facing call one side made (StandIn)
struct GpuCall {
    const char* pName;
    uint8_t count;       // the arguments kept
    bool known;          // the arguments' kinds were given (else x0 alone)
    Arg kinds[8];
    uint8_t local;       // bit i: argument i points into a stack (the game's guest stack, the port's host stack)
    uint64_t values[8];
};
constexpr uint32_t kMaxGpuCalls = 8192;
constexpr int kShownGpuCalls = 12;
GpuCall* s_pGpu[2];
uint32_t s_GpuCount[2];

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

[[noreturn]] void Fail(const char* pWhy, uint64_t value, bool hex = true) {
    Say(hex ? "%s call %u: failed: %s: %s %#llx\n" : "%s call %u: failed: %s: %s %llu\n", s_pCall->pLabel, s_pCall->number,
        PhaseName(s_Phase), pWhy, (unsigned long long)value);
    s_pShared->outcome = uint32_t(Outcome::Failed);
    _exit(2);
}

bool Protected(uint64_t a) {
    for (int i = 0; i < s_pCall->rangeCount; i++)
        if (a - s_pCall->pRanges[i].base < s_pCall->pRanges[i].size) return true;
    return false;
}

bool Skipped(uint64_t a) {
    for (int i = 0; i < s_pCall->skipCount; i++)
        if (a - s_pCall->pSkips[i].base < s_pCall->pSkips[i].size) return true;
    for (int i = 0; i < s_pCall->hostCount; i++)
        if (a - s_pCall->pHosts[i].base < s_pCall->pHosts[i].size) return true;
    return false;
}

uint32_t Find(uint64_t page, bool add) {
    uint32_t h = uint32_t((page >> 12) * 0x9E3779B1u) & (2 * kMaxPages - 1);
    for (;; h = (h + 1) & (2 * kMaxPages - 1)) {
        if (s_pSlots[h] == 0) {
            if (!add) return kNone;
            if (s_PageCount == kMaxPages) Fail("wrote more pages than a twin keeps", kMaxPages);
            const uint32_t i = s_PageCount++;
            s_pPages[i] = {page, 0};
            std::memcpy(s_pBefore + uint64_t(i) * kPage, reinterpret_cast<void*>(page), kPage);
            s_pSlots[h] = i + 1;
            return i;
        }
        if (s_pPages[s_pSlots[h] - 1].address == page) return s_pSlots[h] - 1;
    }
}

void OnSignal(int signal, siginfo_t* pInfo, void*) {
    const uint64_t a = reinterpret_cast<uint64_t>(pInfo->si_addr);
    if (signal == SIGSEGV && pInfo->si_code == SEGV_ACCERR && (s_Phase == 1 || s_Phase == 2) && Protected(a)) {
        // (a write to a protected page: kept as it was, then written)
        const uint64_t page = a & ~(kPage - 1);
        const uint32_t i = Find(page, true);
        s_pPages[i].wrote |= uint8_t(s_Phase);
        if (mprotect(reinterpret_cast<void*>(page), kPage, PROT_READ | PROT_WRITE) != 0) Fail("mprotect", page);
        return;
    }
    if (signal == SIGSYS) Fail("made the system call", uint64_t(pInfo->si_syscall), false);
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
                                        SYS_gettid, SYS_getpid, SYS_tgkill, SYS_sched_yield};
    static const uint32_t kWrites[] = {SYS_write, SYS_writev, SYS_pwrite64, SYS_pwritev};
    sock_filter f[64];
    unsigned n = 0;
    f[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch));
    f[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, kArch, 1, 0);
    f[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
    f[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr));
    for (uint32_t nr : kAllowed) {
        f[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, nr, 0, 1);
        f[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
    }
    for (uint32_t nr : kWrites) {
        f[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, nr, 0, 1);
        f[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EBADF);
    }
    f[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_futex, 0, 4);
    f[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args) + 8);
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

/// where a byte is: from an argument's pointer (the field of the object), in the game's data, else its address
void Name(uint64_t a, char* pOut, size_t size) {
    int best = -1;
    uint64_t off = 0;
    for (int r = 0; r < 8; r++) {
        const uint64_t base = X(r);
        if (base >= 0x10000 && a >= base && a - base < 0x10000 && (best < 0 || a - base < off)) best = r, off = a - base;
    }
    const Call& c = *s_pCall;
    if (best >= 0) snprintf(pOut, size, "x%d+%#llx", best, (unsigned long long)off);
    else if (a - c.imageHost < c.imageSize) snprintf(pOut, size, "g_%08llx", (unsigned long long)(c.imageGuest + (a - c.imageHost)));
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

bool OnStack(uint64_t a) {   // (the guest's stack below the call's SP, or a thread's call stack: the skips)
    for (int i = 0; i < s_pCall->skipCount; i++)
        if (a - s_pCall->pSkips[i].base < s_pCall->pSkips[i].size) return true;
    return false;
}

/// two GPU calls: 0 the same, 1 a float 2 ulps or fewer from the other's (rounding), 2 different. Two pointers into
/// stacks are the same: the game's locals are on the guest's stack, the port's on the host's (their bytes are not read)
int CompareGpu(const GpuCall& a, const GpuCall& b) {
    if (std::strcmp(a.pName, b.pName) != 0 || a.count != b.count || a.known != b.known) return 2;
    int worst = 0;
    for (int i = 0; i < a.count; i++) {
        const uint64_t x = a.values[i], y = b.values[i];
        if (x == y) continue;
        if (a.kinds[i] == Arg::Ptr && ((a.local & b.local) >> i) & 1) continue;
        if (a.kinds[i] != Arg::F32 || !IsNumber(uint32_t(x)) || !IsNumber(uint32_t(y)) || Ulps(uint32_t(x), uint32_t(y)) > 2) return 2;
        worst = 1;
    }
    return worst;
}

void SayGpu(const GpuCall* p) {
    if (p == nullptr) {
        Say("none");
        return;
    }
    Say("%s(", p->pName);
    for (int i = 0; i < p->count; i++) {
        const char* pSep = i ? ", " : "";
        if (p->kinds[i] == Arg::I32) {
            Say("%s%d", pSep, int32_t(uint32_t(p->values[i])));
        } else if (p->kinds[i] == Arg::F32) {
            const uint32_t bits = uint32_t(p->values[i]);
            float f;
            std::memcpy(&f, &bits, 4);
            Say("%s%.9g", pSep, double(f));
        } else {
            Say("%s%#llx%s", pSep, (unsigned long long)p->values[i], (p->local >> i) & 1 ? " (a local)" : "");
        }
    }
    Say(p->known ? ")" : ", ...)");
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

[[noreturn]] void Child(const Call& c) {
    s_InChild = true;
    s_pCall = &c;
    s_Phase = 0;
    // (the pages' bytes: kept in memory of the child's own, committed as it is touched)
    const size_t store = size_t(kMaxPages) * kPage;
    const size_t pageTables = size_t(kMaxPages) * (sizeof(Page) + 2 * sizeof(uint32_t) + sizeof(uint32_t));
    void* pMemory = mmap(nullptr, 2 * store + pageTables + 2 * size_t(kMaxGpuCalls) * sizeof(GpuCall), PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (pMemory == MAP_FAILED) Fail("mmap", uint64_t(errno));
    s_pBefore = static_cast<unsigned char*>(pMemory);
    s_pGame = s_pBefore + store;
    s_pPages = reinterpret_cast<Page*>(s_pGame + store);
    s_pSlots = reinterpret_cast<uint32_t*>(s_pPages + kMaxPages);
    uint32_t* pOrder = s_pSlots + 2 * kMaxPages;
    s_pGpu[0] = reinterpret_cast<GpuCall*>(static_cast<unsigned char*>(pMemory) + 2 * store + pageTables);
    s_pGpu[1] = s_pGpu[0] + kMaxGpuCalls;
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
    Filter();
    for (int i = 0; i < c.rangeCount; i++)
        if (mprotect(reinterpret_cast<void*>(c.pRanges[i].base), c.pRanges[i].size, PROT_READ) != 0) Fail("mprotect of a range", c.pRanges[i].base);

    // (the game's body)
    s_Phase = 1;
    s_pShared->phase = 1;
    c.pGame(c.pContext);
    // (the host-side fields as the game's body left them: named below when the port leaves them otherwise)
    constexpr int kHosts = 8;
    unsigned char hosts[kHosts][64];
    const int hostCount = c.hostCount < kHosts ? c.hostCount : kHosts;
    for (int i = 0; i < hostCount; i++)
        std::memcpy(hosts[i], reinterpret_cast<const void*>(c.pHosts[i].base), c.pHosts[i].size < 64 ? c.pHosts[i].size : 64);
    unsigned char result[2][16];
    std::memcpy(result[0], reinterpret_cast<unsigned char*>(c.pContext) + (c.result.reg == 'v' ? HOS_CTX_V : HOS_CTX_X), 16);
    s_Phase = 0;
    uint32_t game = 0;
    for (uint32_t i = 0; i < s_PageCount; i++) {
        void* pPage = reinterpret_cast<void*>(s_pPages[i].address);
        std::memcpy(s_pGame + uint64_t(i) * kPage, pPage, kPage);
        std::memcpy(pPage, s_pBefore + uint64_t(i) * kPage, kPage);
        if (mprotect(pPage, kPage, PROT_READ) != 0) Fail("mprotect", s_pPages[i].address);
        game++;
    }
    std::memcpy(c.pContext, s_Context, c.contextSize);

    // (libs' port, from the same state)
    s_Phase = 2;
    s_pShared->phase = 2;
    c.pPort(c.pContext);
    std::memcpy(result[1], reinterpret_cast<unsigned char*>(c.pContext) + (c.result.reg == 'v' ? HOS_CTX_V : HOS_CTX_X), 16);
    s_Phase = 3;
    s_pShared->phase = 3;

    // (the comparison: every page either wrote, the game's bytes against the port's; the stack below SP left out)
    uint32_t port = 0;
    for (uint32_t i = 0; i < s_PageCount; i++) {
        pOrder[i] = i;
        port += (s_pPages[i].wrote & 2) != 0;
    }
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
    // (the GPU-facing calls the two made, in order: StandIn)
    const uint32_t gpuGame = s_GpuCount[0], gpuPort = s_GpuCount[1];
    const uint32_t gpuMost = gpuGame > gpuPort ? gpuGame : gpuPort, gpuKept = gpuMost < kMaxGpuCalls ? gpuMost : kMaxGpuCalls;
    uint32_t gpuRuns = 0;
    for (uint32_t i = 0; i < gpuKept; i++) {
        const int k = i < gpuGame && i < gpuPort ? CompareGpu(s_pGpu[0][i], s_pGpu[1][i]) : 2;
        gpuRuns += k != 0;
        rounding &= k != 2;
    }
    char gpu[96] = "";
    if (gpuMost) snprintf(gpu, sizeof gpu, "; %u GPU calls by the game, %u by the port", gpuGame, gpuPort);
    uint32_t runs = 0, bytes = 0;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            const Outcome outcome = runs == 0 && !resultDiffers && gpuRuns == 0 ? Outcome::Same : rounding ? Outcome::Rounding : Outcome::Differs;
            if (outcome == Outcome::Same)
                Say("%s call %u: same (%u pages by the game, %u by the port%s)\n", c.pLabel, c.number, game, port, gpu);
            else
                Say("%s call %u: %s: %u runs, %u bytes%s%s (%u pages by the game, %u by the port%s)\n", c.pLabel, c.number,
                    OutcomeName(outcome), runs, bytes, resultDiffers ? ", the result" : "", gpuRuns ? ", GPU calls" : "", game, port, gpu);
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
            const uint32_t i = pOrder[k];
            const uint64_t page = s_pPages[i].address;
            const unsigned char* g = (s_pPages[i].wrote & 1) ? s_pGame + uint64_t(i) * kPage : s_pBefore + uint64_t(i) * kPage;
            const unsigned char* p = reinterpret_cast<const unsigned char*>(page);
            if (std::memcmp(g, p, kPage) == 0) continue;
            auto differs = [&](uint32_t at) { return g[at] != p[at] && !Skipped(page + at); };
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
                }
                at = last + 1;
            }
        }
    }
    if (runs > kShownRuns) Say("  (%u more runs)\n", runs - kShownRuns);
    for (uint32_t i = 0, shown = 0; i < gpuKept && gpuRuns; i++) {
        const GpuCall* pGame = i < gpuGame ? &s_pGpu[0][i] : nullptr;
        const GpuCall* pPort = i < gpuPort ? &s_pGpu[1][i] : nullptr;
        const int k = pGame && pPort ? CompareGpu(*pGame, *pPort) : 2;
        if (k == 0) continue;
        if (shown++ == kShownGpuCalls) {
            Say("  (more GPU calls differ: %u in all)\n", gpuRuns);
            break;
        }
        Say("  GPU call %u%s: game ", i + 1, k == 1 ? " (rounding)" : "");
        SayGpu(pGame);
        Say(", port ");
        SayGpu(pPort);
        Say("\n");
    }
    if (gpuMost > kMaxGpuCalls) Say("  (%u GPU calls: the first %u compared)\n", gpuMost, kMaxGpuCalls);
    for (int i = 0; i < hostCount; i++) {
        const HostField& h = c.pHosts[i];
        if (std::memcmp(hosts[i], reinterpret_cast<const void*>(h.base), h.size < 64 ? h.size : 64) == 0) continue;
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

uint64_t StandIn(const char* pName, const Arg* pArgs, int count, const GuestContext* pContext) {
    if (!s_InChild || (s_Phase != 1 && s_Phase != 2)) return 0;
    const int side = s_Phase - 1;
    const uint32_t n = s_GpuCount[side]++;
    if (n < kMaxGpuCalls) {
        GpuCall& g = s_pGpu[side][n];
        g = {};
        g.pName = pName;
        g.known = pArgs != nullptr;
        g.count = uint8_t(pArgs == nullptr ? 1 : count < 8 ? count : 8);
        const unsigned char* pBytes = reinterpret_cast<const unsigned char*>(pContext);
        // (the port's locals: on this thread's host stack, above this frame)
        const uint64_t here = reinterpret_cast<uint64_t>(__builtin_frame_address(0));
        int x = 0, v = 0;
        for (int i = 0; i < g.count; i++) {
            const Arg k = pArgs ? pArgs[i] : Arg::Ptr;
            uint64_t value = 0;
            if (k == Arg::F32) {
                uint32_t bits;
                std::memcpy(&bits, pBytes + HOS_CTX_V + 16 * v++, 4);
                value = bits;
            } else {
                std::memcpy(&value, pBytes + HOS_CTX_X + 8 * x++, 8);
                if (k == Arg::I32) value = uint32_t(value);
            }
            if (k == Arg::Ptr && (OnStack(value) || value - here < (8u << 20))) g.local |= uint8_t(1u << i);
            g.kinds[i] = k;
            g.values[i] = value;
        }
    }
    // (the n-th call's result on either side: nonzero, so a bool is true)
    return 0x7e57000000000001ull | (uint64_t(n) << 8);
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

}  // namespace hrhost::twin
