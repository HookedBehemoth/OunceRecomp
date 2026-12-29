// Where the lifted code cannot go on: it calls these by name (ounce/lift)
#include "guest/guest_Stops.h"

#include <cstdarg>
#include <cstdio>

#include "guest_Lifted.h"
#include "host/host_Crash.h"
#include "host/host_Log.h"

namespace guest {

namespace {

using Hex = unsigned long long;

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

/// An OS-facing import that the host neither replaces (GUEST_REPLACE_SDK, HLE) nor answers (GUEST_ANSWER_SDK, PATCH_ANSWER):
/// the generated stub (ounce/lift/src/gen.rs) comes here
[[noreturn]] void hos_import_stop(const char* pSymbol, const char* pName) {
    host::Fatal("the game called %s (%s), which the host neither implements nor answers", pName, pSymbol);
}

/// An svc that no GUEST_SVC declares; for the lifter, the end of the code after it
[[noreturn]] void hos_svc_stop(uint32_t number, uint64_t pc) {
    guest::FatalAt(pc, "svc %#x is not implemented (no GUEST_SVC declaration in guest_SupervisorCalls.h) at %#llx", number, static_cast<guest::Hex>(pc));
}

/// a64_rt.c's traps: BRK, HLT, UDF, words that are no code, calls of what is no function
void a64_on_trap(uint64_t pc, uint32_t instruction, const char* pWhy) {
    host::Fatal("%s at %#llx (insn %08x)", pWhy, static_cast<guest::Hex>(pc), instruction);
}

}  // extern "C"
