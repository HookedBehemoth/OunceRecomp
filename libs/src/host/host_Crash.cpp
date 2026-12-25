#include "host/host_Crash.h"

#include <atomic>
#include <cstdio>
#include <cstring>

#include "host/host_Clock.h"
#include "host/host_Fault.h"
#include "host/host_File.h"
#include "host/host_Log.h"
#include "host/host_Module.h"
#include "host/host_Mutex.h"
#include "host/host_Process.h"
#include "host/host_Thread.h"

namespace host {

namespace {

constinit CrashSource s_Source{};
constinit std::atomic<bool> s_IsReporting{false};
constinit std::atomic<int> s_OtherCrashes{0};
constinit thread_local bool t_IsReporter = false;

/// Ends a process whose report does not come to its end. Its thread is made beforehand and takes no lock
class Deadline {
public:
    void Start(int64_t deadlineNs) {
        m_DeadlineNs = deadlineNs;
        if (!m_IsStarted.exchange(true)) ThreadRef::Start([](void* pSelf) { static_cast<Deadline*>(pSelf)->Run(); }, this, size_t{64} << 10, "crash deadline");
    }
    /// A report begins: what it is about, for the line that says it was cut
    void Begin(const char* pWhat, uintptr_t pc) {
        std::snprintf(m_What, sizeof(m_What), "%s", pWhat);
        m_Pc = pc;
        m_Begin.Set();
    }

private:
    void Run() {
        m_Begin.Wait();
        SleepNs(m_DeadlineNs);
        char line[320];
        std::snprintf(line, sizeof(line), "\n[hos host] CRASH: %s at %#llx: the report hung and was cut\n", m_What, static_cast<unsigned long long>(m_Pc));
        EndProcessNow(3, line);
    }

    std::atomic<bool> m_IsStarted{false};
    int64_t m_DeadlineNs = 0;
    Event m_Begin;
    char m_What[200] = "";
    uintptr_t m_Pc = 0;
};
constinit Deadline s_Deadline;

/// An address as its module's file name and the offset in it ("?" and the address itself in no module)
struct Place {
    explicit Place(uintptr_t address) {
        base = FindModule(reinterpret_cast<const void*>(address), path, sizeof(path));
        if (base == 0) std::snprintf(path, sizeof(path), "?");
        const char* pSlash = std::strrchr(path, '/');
        pName = pSlash ? pSlash + 1 : path;
        offset = static_cast<unsigned long long>(address - base);
    }

    char path[kPathMax] = "?";
    const char* pName;
    uintptr_t base;
    unsigned long long offset;
};

void LogBacktrace() {   // (the report's own frames first)
    constexpr int kFrames = 48;
    void* frames[kFrames];
    const int count = CaptureBacktrace(frames, kFrames);
    char line[2048];
    int length = std::snprintf(line, sizeof(line), "CRASH: host backtrace:");
    for (int i = 0; i < count && length < static_cast<int>(sizeof(line)) - 48; ++i) {
        const Place place(reinterpret_cast<uintptr_t>(frames[i]));
        length += std::snprintf(line + length, sizeof(line) - static_cast<size_t>(length), " %s+%#llx", place.pName, place.offset);
    }
    Log("%s", line);
}

const char* GetName(FaultKind kind) {
    switch (kind) {
        case FaultKind::Access: return "access violation";
        case FaultKind::IllegalInstruction: return "illegal instruction";
        case FaultKind::DivideByZero: return "division by zero";
        case FaultKind::Trap: return "trap";
        case FaultKind::Abort: return "abort";
    }
    return "?";
}

}  // namespace

/// The last fault handler: ounce debug stops here (ounce/builder/src/debug.rs)
FaultAnswer ReportCrash(const Fault& fault, uintptr_t /*data*/) {
    char what[160];
    if (fault.kind == FaultKind::Access) {
        std::snprintf(what, sizeof(what), "%s (%s %#llx)", GetName(fault.kind), fault.isWrite ? "write" : "read",
                      static_cast<unsigned long long>(fault.address));
    } else if (fault.kind == FaultKind::Abort) {
        std::snprintf(what, sizeof(what),
                      "abort (std::abort or abort() with no message before it: the host backtrace and crash.txt name the caller)");
    } else {
        std::snprintf(what, sizeof(what), "%s", GetName(fault.kind));
    }
    if (BeginCrashReport(what, fault.pc)) WriteCrashReport(what, fault.pc);
    return FaultAnswer::Pass;
}

void SetCrashSource(const CrashSource& source) { s_Source = source; }

void InstallCrashReport(int64_t deadlineNs) {
    s_Deadline.Start(deadlineNs);
    // (the first backtrace allocates, to load the unwinder: in a report it would wait for ever for a crashed thread that holds
    // the allocator's lock)
    void* pFrame;
    CaptureBacktrace(&pFrame, 1);
    SetLastFaultHandler(ReportCrash, 0);
}

bool BeginCrashReport(const char* pWhat, uintptr_t pc) {
    if (t_IsReporter) return false;
    if (s_IsReporting.exchange(true, std::memory_order_acq_rel)) {
        s_OtherCrashes.fetch_add(1, std::memory_order_seq_cst);
        for (;;) SleepNs(1000000000);
    }
    t_IsReporter = true;
    s_Deadline.Begin(pWhat, pc);
    return true;
}

void WriteCrashReport(const char* pWhat, uintptr_t pc) {
    // (no unwinding from an address in no module, a call through a bad pointer: the unwinder reads the code there and faults,
    // which would end the report)
    bool canUnwind = true;
    if (pc != 0) {
        const Place place(pc);
        Log("CRASH: %s at %s+%#llx", pWhat, place.pName, place.offset);
        canUnwind = place.base != 0;
        if (!canUnwind && s_Source.explainAddress) s_Source.explainAddress(pc);
    } else {
        Log("CRASH: %s", pWhat);
    }
    if (canUnwind) {
        LogBacktrace();
    } else {
        Log("CRASH: host backtrace: ?+%#llx", static_cast<unsigned long long>(pc));
    }
    if (s_Source.reportThread) s_Source.reportThread();
    Log("CRASH: end of the report (%d other threads crashed while it was written)", s_OtherCrashes.load(std::memory_order_acquire));
    FlushLog();
    if (s_Source.afterReport) s_Source.afterReport();
}

void ReportFatal(const char* pWhy, const char* pDetail) {
    if (!BeginCrashReport(pWhy, 0)) EndProcessNow(3, "");
    char head[160];
    char line[1400];
    FlushLog();
    FormatLogHead(head, sizeof(head));
    head[std::strlen(head) - 2] = 0;   // (its "] ")
    std::snprintf(line, sizeof(line), "%s] FATAL: %s%s\n", head, pWhy, pDetail);
    std::fputs(line, stderr);
    std::fflush(stderr);
    WriteCrashReport("fatal error (the FATAL: line above)", 0);
    ExitProcess(3);
}

}  // namespace host
