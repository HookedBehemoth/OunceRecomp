#pragma once

#include <cstdint>

namespace host {

enum class FaultKind : int {
    Access = 1,
    IllegalInstruction,
    DivideByZero,
    Trap,
    Abort,   ///< abort(): only the last handler is asked, and nothing resumes it
};
struct Fault {
    FaultKind kind;
    bool isWrite;        ///< (Access)
    uintptr_t address;   ///< (Access)
    uintptr_t pc;
};
enum class FaultAnswer : int {
    Pass = 0,     ///< not mine
    Resume = 1,   ///< handled: run on
};
/// `data` is what it was added with
using FaultHandler = FaultAnswer (*)(const Fault& fault, uintptr_t data);

enum class FaultOrder { First, Last };
/// Asked in order until one resumes
void AddFaultHandler(FaultHandler handler, uintptr_t data, FaultOrder order);
/// Asked when none resumed: a crash report
void SetLastFaultHandler(FaultHandler handler, uintptr_t data);

/// From a handler that resumes an access fault: the faulting instruction runs alone, then done(pArgument) is called on that
/// thread, in the signal's context: async-signal-safe work only. False: no single step here (only Linux on x86-64 has it)
bool StepAfterFault(void (*done)(void* pArgument), void* pArgument);

}  // namespace host
