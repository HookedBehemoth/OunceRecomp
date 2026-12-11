#pragma once
// The twin run's core (docs/twin.md): at a sampled call of a function libs replaces, a child process runs the game's
// body and libs' port from the same state and compares what each wrote. POSIX and Linux only; nothing of the runtime,
// so ounce/tests' fixture builds it alone (twin.cpp is the game's side: the sampling, the guest's ranges, the log)

#include <cstddef>
#include <cstdint>

struct GuestContext;

namespace hrhost::twin {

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
    GuestContext* pContext;                // the call's registers, put back as they were before each of the two runs
    size_t contextSize;
    void (*pGame)(GuestContext*);          // the game's body (hos_orig_<label>)
    void (*pPort)(GuestContext*);          // libs' port (the normal entry)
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
    void (*pChildStart)();                 // in the child, before the game's body: the stand-ins set up (null: none)
};

/// an argument of a GPU-facing call, as the twin compares it: an integer (its low 4 bytes, or 8), a pointer, a float
enum class Arg : uint8_t { I32, I64, Ptr, F32 };

/// In the child, while the game's body or the port runs: a GPU-facing call that the twin stands in for (twin.cpp: an
/// NVN proc). The call is not made but kept: its name and the arguments pArgs says (count of them: the integers and
/// pointers from x0 on, the floats from v0 on; pArgs null: x0 alone). After both ran, the two sides' calls are compared
/// in order. Returns the stand-in's result, the same for the n-th call of either side
uint64_t StandIn(const char* pName, const Arg* pArgs, int count, const GuestContext* pContext);

enum class Outcome { Same, Rounding, Differs, Failed };

/// the outcome's word in the report's first line: same, rounding, differs, failed
const char* OutcomeName(Outcome outcome);

/// Forks; the child runs both from the call's state (the game's body in a process of its own, forked from the child's)
/// and compares, then exits. The parent waits for it (5 s at most)
/// and returns what it found; its report (lines, the first the summary) is in pOut. The calling thread only
Outcome Run(const Call& call, char* pOut, size_t outSize);

/// true in the child (a twin's functions that reach a replaced function run its port: no twin of a twin)
bool InChild();

}  // namespace hrhost::twin
