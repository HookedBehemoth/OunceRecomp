// Where the lifted code cannot go on, or skips what it cannot do: it calls these by name (ounce/lift)
#include "guest/guest_Stops.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>

#include "guest/guest_Thread.h"
#include "guest_Lifted.h"
#include "host/host_Crash.h"
#include "host/host_Log.h"

namespace guest {

namespace {

using Hex = unsigned long long;

void LogSkipped(const Context* pContext, uint64_t site, const char* pWhat) {
    static constinit std::atomic<int> s_Logged{0};
    if (s_Logged.fetch_add(1, std::memory_order_relaxed) >= 8) return;
    host::Log("skipped an indirect %s to 0 at %#llx (lr %#llx, thread %s)", pWhat, static_cast<Hex>(site), static_cast<Hex>(pContext->x[30]),
              Thread::Current()->GetName());
}

}  // namespace

void FatalAt(uint64_t address, const char* pFormat, ...) {
    char why[1024], detail[80] = "";
    va_list arguments;
    va_start(arguments, pFormat);
    std::vsnprintf(why, sizeof(why), pFormat, arguments);
    va_end(arguments);
    if (address != 0) std::snprintf(detail, sizeof(detail), " (lr %#llx)", static_cast<Hex>(address));
    host::ReportFatal(why, detail);
}

}  // namespace guest

extern "C" {

/// A BLR or BR of the null pointer (the lifted code's only test before an indirect call): a callback table's entry that was
/// zeroed at run time. OoT's UpdateTextBoxTextureThread reaches its text release trampoline with a null function pointer at
/// the same cutscene point every session. 0 is never a function: the call is skipped, and the tail call is a plain return.
/// Any other code pointer is called as it is: one that is no host function faults there (guest_Crash.cpp explains it)
void hos_null_call(GuestContext* pContext, uint64_t site) { guest::LogSkipped(pContext, site, "call"); }
void hos_null_jump(GuestContext* pContext, uint64_t site) { guest::LogSkipped(pContext, site, "jump"); }

/// An OS-facing import that the host neither replaces (GUEST_REPLACE_SDK, HLE) nor answers (GUEST_ANSWER_SDK, PATCH_ANSWER):
/// the generated stub (ounce/lift/src/gen.rs) comes here. A direct call of the stub is lifted as one that does not return
[[noreturn]] void hos_import_stop(GuestContext*, const char* pSymbol, const char* pName) {
    host::Fatal("the game called %s (%s), which the host neither implements nor answers", pName, pSymbol);
}

/// An svc that no GUEST_SVC declares; for the lifter, the end of the code after it
[[noreturn]] void hos_svc_stop(uint32_t number, uint64_t pc) {
    guest::FatalAt(pc, "svc %#x is not implemented (no GUEST_SVC declaration in guest_SupervisorCalls.h) at %#llx", number, static_cast<guest::Hex>(pc));
}

/// a64_rt.c's traps: BRK, HLT, UDF, words that are no code, calls of what is no function
void a64_on_trap(GuestContext*, uint64_t pc, uint32_t instruction, const char* pWhy) {
    host::Fatal("%s at %#llx (insn %08x)", pWhy, static_cast<guest::Hex>(pc), instruction);
}

}  // extern "C"
