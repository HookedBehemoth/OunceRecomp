#pragma once
// The twin run's core (docs/twin.md): at a sampled call of a function libs replaces, a child process runs the game's
// body and libs' port from the same state and compares what each wrote. POSIX and Linux only; nothing of the runtime,
// so ounce/tests' fixture builds it alone (ounce_Twin.cpp is the game's side: the sampling, the guest's ranges, the log)

#include <cstddef>
#include <cstdint>

#include "guest/hos_guest.h"

namespace ounce::twin {

/// A call's registers: its arguments, and what it returned
struct Registers {
    uint64_t x[9];
    hos_v v[8];
    uint64_t sp, lr;
    uint64_t result[2];   ///< x0 and x1, or v0 (Call::result)
};

/// the result a twin compares: the low `bytes` of x0 ('x') or v0 ('v'); reg 0 for none (void, or in memory at x8)
struct ResultSpec {
    char reg;
    uint8_t bytes;
};

/// [base, base + size): guest memory, write-protected in the child and compared
struct Range {
    uint64_t base, size;
};

/// A field where libs keeps a value of the host's and the game another (docs/twin.md, "Host-side fields"): left out of
/// the compare, and named in the report when the two differ there
struct HostField {
    uint64_t base, size;   // (at most 64 bytes)
    const char* pWhat;
};

/// One sampled call
struct Call {
    const char* pLabel;
    uint32_t number;                       // the call's number, 1 the first
    Registers registers;                   // the call's: each of the two runs gets them
    void (*pRun)(uint64_t code, ResultSpec result, Registers& registers);   // runs either of them
    uint64_t game;                         // the game's body (hos_orig_<address>)
    uint64_t port;                         // libs' port
    ResultSpec result;
    uint32_t stackSize;                    // the bytes of the call's arguments on the stack at its SP, which the body's stack gets
    const Range* pRanges;
    int rangeCount;
    /// memory the process shares with the GPU, page-aligned (a Vulkan mapping the game uses as a pool's memory): a fork
    /// shares it too, so the child makes it its own, a page at a time as either side first touches it, the port given the
    /// bytes the game's body was given; then compared as the guest's is
    const Range* pShared;
    int sharedCount;
    const Range* pSkips;                   // not compared: the guest stack below the call's SP, the thread's call stacks
    int skipCount;
    const HostField* pHosts;
    int hostCount;
    uint64_t imageHost, imageGuest, imageSize;   // the image's data, named g_<the game's address>
    void (*pChildStart)();                 // in the child, before the game's body: the hooks that refuse GPU calls set (null: none)
};

/// In the child, while the game's body or the port runs: the side makes a call that reaches the GPU (pWhat names it). A
/// twin does not compare those: the sample fails with a report that says so. Does not return there; elsewhere it does nothing
void RefuseGpu(const char* pWhat);

enum class Outcome { Same, Rounding, Differs, Failed };

/// the outcome's word in the report's first line: same, rounding, differs, failed
const char* OutcomeName(Outcome outcome);

/// Forks; the child runs both from the call's state (the game's body in a process of its own, forked from the child's)
/// and compares, then exits. The parent waits for it (5 s at most)
/// and returns what it found; its report (lines, the first the summary) is in pOut. The calling thread only
Outcome Run(const Call& call, char* pOut, size_t outSize);

/// true in the child (a twin's functions that reach a replaced function run its port: no twin of a twin)
bool InChild();

}  // namespace ounce::twin
