#pragma once
// A call of the host program from hrhost (CALL_HOST). A call of a game function is a GUEST_CALL declaration, of a
// game object's virtual function a GUEST_VIRTUAL one, of a code pointer a GUEST_CODE one (guest_BoundaryCode.h, docs/boundary.md)

#include <cstdint>

#include "engine/engine_Calls.h"
#include "hos.h"
#include "hr_host.h"
#include "image_symbols.h"
#include "patch.h"
#include "guest/guest_CallCounts.h"

namespace hrhost {

/// Calls a function of the host program itself (the game's patches, hr_host.h; the runtime's, hos.h), counted
#define CALL_HOST(function, ...) (::guest::CountCall(::guest::CallKind::System, #function, 0), function(__VA_ARGS__))

}  // namespace hrhost
