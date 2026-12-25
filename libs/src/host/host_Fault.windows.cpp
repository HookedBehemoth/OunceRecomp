#include "host/host_Fault.h"

#include "host/host_Mutex.h"
#include "host_FaultHandlers.h"
#include "host_SignalStack.h"
#include "host_Windows.h"

// A vectored handler for AddFaultHandler's, the unhandled-exception filter for the last one: an exception that a library
// raises and catches itself never reaches the crash report.
namespace host {

namespace {

constinit FaultHandlers s_Handlers;
LPTOP_LEVEL_EXCEPTION_FILTER s_PreviousFilter = nullptr;

/// False: no hardware fault (a C++ throw, a debugger's message)
bool ReadFault(const EXCEPTION_POINTERS& exception, Fault* pOut) {
    const EXCEPTION_RECORD& record = *exception.ExceptionRecord;
    *pOut = {FaultKind::Access, false, 0, static_cast<uintptr_t>(exception.ContextRecord->Rip)};
    switch (record.ExceptionCode) {
        case EXCEPTION_STACK_OVERFLOW: return true;
        case EXCEPTION_ACCESS_VIOLATION:
        case EXCEPTION_IN_PAGE_ERROR:
        case EXCEPTION_GUARD_PAGE:
        case EXCEPTION_DATATYPE_MISALIGNMENT:
            if (record.NumberParameters >= 2) {
                pOut->isWrite = record.ExceptionInformation[0] == 1;
                pOut->address = static_cast<uintptr_t>(record.ExceptionInformation[1]);
            }
            return true;
        case EXCEPTION_ILLEGAL_INSTRUCTION:
        case EXCEPTION_PRIV_INSTRUCTION: pOut->kind = FaultKind::IllegalInstruction; return true;
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
        case EXCEPTION_INT_OVERFLOW: pOut->kind = FaultKind::DivideByZero; return true;
        case EXCEPTION_BREAKPOINT:
        case EXCEPTION_SINGLE_STEP: pOut->kind = FaultKind::Trap; return true;
        default: return false;
    }
}

LONG CALLBACK OnVectored(EXCEPTION_POINTERS* pException) {
    Fault fault;
    if (!ReadFault(*pException, &fault)) return EXCEPTION_CONTINUE_SEARCH;
    return s_Handlers.Ask(fault) == FaultAnswer::Resume ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}

LONG WINAPI OnUnhandled(EXCEPTION_POINTERS* pException) {
    Fault fault;
    if (ReadFault(*pException, &fault) && s_Handlers.AskLast(fault) == FaultAnswer::Resume) return EXCEPTION_CONTINUE_EXECUTION;
    return s_PreviousFilter ? s_PreviousFilter(pException) : EXCEPTION_CONTINUE_SEARCH;
}

void Install() {
    static constinit Once s_Once;
    s_Once.Run([] {
        InstallSignalStack();
        AddVectoredExceptionHandler(1, OnVectored);
        s_PreviousFilter = SetUnhandledExceptionFilter(OnUnhandled);
    });
}

}  // namespace

void AddFaultHandler(FaultHandler handler, uintptr_t data, FaultOrder order) {
    Install();
    s_Handlers.Add(handler, data, order);
}

void SetLastFaultHandler(FaultHandler handler, uintptr_t data) {
    Install();
    s_Handlers.SetLast(handler, data);
}

bool StepAfterFault(void (* /*done*/)(void* pArgument), void* /*pArgument*/) { return false; }

}  // namespace host
