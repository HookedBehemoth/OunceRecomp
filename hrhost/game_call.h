#pragma once
// A call of the host program from the module (CALL_HOST). A call of a game function is a GUEST_CALL declaration, of a
// game object's virtual function a GUEST_VIRTUAL one, of a code pointer a GUEST_CODE one (guest_call.h, docs/boundary.md)

#include <cstdint>

#include "engine/engine_Calls.h"
#include "hr_host.h"
#include "image_symbols.h"
#include "patch.h"
#include "spine_calls.h"

// (the executable's: weak in a DSO module, strong when statically linked)
#ifdef HR_HOST_STATIC
#define HR_HOST_IMPORT_(ret, name, params, args) extern "C" ret name params;
#else
#define HR_HOST_IMPORT_(ret, name, params, args) extern "C" __attribute__((weak)) ret name params;
#endif
HR_HOST_EXE_IMPORTS(HR_HOST_IMPORT_)
#undef HR_HOST_IMPORT_

namespace hrhost {

/// Calls a function of the host program itself (hr_host.h HR_HOST_EXE_IMPORTS): hr_host_<name>
#define CALL_HOST(name, ...) (hrhost::CountCall(hrhost::CallKind::System, #name, 0), hr_host_##name(__VA_ARGS__))

}  // namespace hrhost
