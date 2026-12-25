#pragma once

#include <cstdint>

struct GuestContext;

/// The guest: the game's program as the lifter translated it, running in this process
namespace guest {

/// The registers of a guest thread or fiber. Its layout is the lifted code's (third_party/a64-kit/rt/a64.h)
using Context = ::GuestContext;

/// A guest function's code: a host function that runs it on a context
using Code = void (*)(Context* pContext);

/// The last parameter of a patch that wants to know its caller: the guest address the call returns to (x30)
enum class ReturnAddress : uint64_t {};

/// The same, of a GUEST_REPLACE_SDK that wants the callers above it too: the return address, and the caller's frame record,
/// the first of the chain that x29 leads up
struct CallFrames {
    uint64_t returnAddress;
    uint64_t framePointer;
};
static_assert(sizeof(CallFrames) == 16);

}  // namespace guest
