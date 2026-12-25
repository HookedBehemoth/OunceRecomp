#pragma once

#include "engine/engine_Boundary.h"
#include "guest/guest_Context.h"

/// A C++ exception of the game's ends the process, loudly. Unwinding through lifted code cannot work: the guest unwinder's
/// resume returns into the PC's frames instead of a landing pad (docs/lifter-output.md, "Fibers and C++ exceptions"), so a
/// throw that went on would continue somewhere wrong. No run has thrown. Main's one catch (f_823b01c0, a catch (...) that
/// destroys a vector's elements and throws again) is reached only from libc++'s length errors
namespace guest {

/// std::type_info: a vtable, then the name
struct TypeInfo {
    const void* pVtable;
    const char* pName;
};

GUEST_REPLACE_SDK(__cxa_throw) void StopThrow(void* pObject, const TypeInfo* pType, void* pDestructor, ReturnAddress caller);
GUEST_REPLACE_SDK(__cxa_rethrow) void StopRethrow(ReturnAddress caller);
GUEST_REPLACE_SDK(_Unwind_RaiseException) void StopRaiseException(ReturnAddress caller);
GUEST_REPLACE_SDK(_Unwind_ForcedUnwind) void StopForcedUnwind(ReturnAddress caller);

}  // namespace guest
