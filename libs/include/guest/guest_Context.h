#pragma once

#include <cstdint>

struct GuestContext;

/// The guest: the game's program as the lifter translated it, running in this process
namespace guest {

/// What a guest thread or fiber has beside its registers, which are values of the lifted code: its thread pointers, its
/// floating-point mode, its exclusive monitor. Its layout is the lifted code's (third_party/a64-kit/rt/a64.h)
using Context = ::GuestContext;

/// A guest function's code, a host function: its address alone. guest::Entry (guest_Call.h) gives it its type
using Code = void (*)();

/// The last parameter of a patch that wants to know its caller: the guest address the call returns to (x30)
enum class ReturnAddress : uint64_t {};

}  // namespace guest
