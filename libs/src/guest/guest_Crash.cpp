#include "guest/guest_Crash.h"

#include <cstdio>

#include "guest/guest_Memory.h"
#include "guest/guest_Thread.h"
#include "guest_Image.h"
#include "guest_Lifted.h"
#include "host/host_Crash.h"
#include "host/host_Log.h"

namespace guest {

namespace {

using Hex = unsigned long long;

/// 0 outside the guest's memory: a crash report must not fault
uint64_t Peek(uint64_t address) { return GetMemory().Contains(address, sizeof(uint64_t)) ? At<uint64_t>(address) : 0; }

/// "<head> <lr> <the return addresses up the chain>"
struct BacktraceLine {
    char text[1024];

    BacktraceLine(const Context& context, const char* pHead) {
        uint64_t chain[41];
        const int count = GetCallFrames(context).Copy(chain, 41);
        size_t length = static_cast<size_t>(std::snprintf(text, sizeof(text), "%s", pHead));
        for (int i = 0; i < count && length < sizeof(text) - 24; ++i) {
            length += static_cast<size_t>(std::snprintf(text + length, sizeof(text) - length, " %#llx", static_cast<Hex>(chain[i])));
        }
    }
};

void LogMemoryAt(const Context& context, int reg) {
    const uint64_t base = context.x[reg];
    if (base < 0x100000 || (Peek(base) == 0 && Peek(base + 8) == 0 && Peek(base + 0x100) == 0)) return;
    for (uint32_t row = 0; row < 0x120; row += 32) {
        host::Log("CRASH: [x%d+%#05x] %016llx %016llx %016llx %016llx", reg, row, static_cast<Hex>(Peek(base + row)), static_cast<Hex>(Peek(base + row + 8)),
                  static_cast<Hex>(Peek(base + row + 16)), static_cast<Hex>(Peek(base + row + 24)));
    }
}

}  // namespace

void ExplainCrashAddress(uintptr_t pc) {
    if (static_cast<uint64_t>(pc) >> 32 != 0) return;   // (the lifted BLR and BR call a code pointer as it is)
    host::Log("CRASH: the host jumped to %#llx, a code pointer that is no host function (a guest address: a code pointer the lift did not translate "
              "where it was made); the guest lr below is the call's return",
              static_cast<Hex>(pc));
}

void LogCrashedThread() {
    const Thread* pSelf = Thread::Current();
    const Context* pContext = Thread::CurrentContext();
    if (!pContext) {
        host::Log("CRASH: thread host, no guest state (a host thread)");
        return;
    }
    const uint64_t* x = pContext->x;
    host::Log("CRASH: thread %s, sp %#llx", pSelf->GetName(), static_cast<Hex>(x[31]));
    for (int i = 0; i < 31; i += 4) {
        host::Log("CRASH:   x%-2d %016llx  x%-2d %016llx  x%-2d %016llx  x%-2d %016llx", i, static_cast<Hex>(x[i]), i + 1, static_cast<Hex>(x[i + 1]), i + 2,
                  static_cast<Hex>(x[i + 2]), i + 3, i + 3 < 31 ? static_cast<Hex>(x[i + 3]) : 0);
    }
    for (int i = 0; i < 31; ++i) {   // (a code pointer is a host function's: the guest function it stands for)
        if (x[i] >> 32 != 0 && a64_guest_of(x[i]) != x[i]) {
            host::Log("CRASH:   x%d is the code pointer of f_%08llx", i, static_cast<Hex>(a64_guest_of(x[i])));
        }
    }
    host::Log("%s", BacktraceLine(*pContext, "CRASH: guest backtrace: lr").text);
    for (const int reg : {0, 1, 19}) LogMemoryAt(*pContext, reg);
}

void EndByFatal(const char* pWhy) {
    char detail[80] = "";
    if (const Context* pContext = Thread::CurrentContext()) {
        std::snprintf(detail, sizeof(detail), " (lr %#llx sp %#llx)", static_cast<Hex>(pContext->x[30]), static_cast<Hex>(pContext->x[31]));
    }
    host::ReportFatal(pWhy, detail);
}

void PrintBacktrace() {
    const Context* pContext = Thread::CurrentContext();
    if (!pContext) return;
    std::fprintf(stderr, "[hos] %s\n", BacktraceLine(*pContext, "guest backtrace: lr").text);
    std::fflush(stderr);
}

}  // namespace guest
