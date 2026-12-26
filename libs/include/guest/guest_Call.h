#pragma once

#include <cstdint>
#include <span>

#include "guest/hos_guest.h"

/// The host's calls of the game's functions. The boundary's generated code (guest_BoundaryCode.h) and runtime/patch.h's typed
/// stubs make them; a call that is written by hand is a GUEST_CALL declaration (docs/boundary.md)
namespace guest {

/// The registers a call sets (by bit: `xs`, `vs`), and those the callee leaves
using CallArguments = ::HosGuestArgs;
using CallResults = ::HosGuestRet;

/// Runs the function `code` (a host function's pointer; anything else ends the process) on the calling thread's context, from
/// anywhere on a guest thread. The lifted caller keeps its values as SSA values across it, so every register is afterwards as
/// it was: x0-x30, SP, NZCV, V0-V31. SP is a stack of the call's own with the stack's arguments at it (`stackSize` bytes, a
/// multiple of 16), LR 0. `pLabel` names the call when it ends the process
void Call(const char* pLabel, uint64_t code, const CallArguments& arguments, const void* pStack, uint32_t stackSize, CallResults* pResults);

/// The same with register arguments alone on the stack at `sp`: for a thread of the guest's whose function has returned, on its
/// own stack
void CallOnStack(const char* pLabel, uint64_t code, const CallArguments& arguments, uint64_t sp, CallResults* pResults);

/// A display-list capture's issuers (hos_guest.h, hos_issuer_armed): whether the patches' entries push their labels
void KeepIssuers(bool keeps);
/// The calling thread's: the labels innermost first (null: no more), and the guest's frames, at most *pFrameCount, set to their number
void CopyIssuers(std::span<const char*> labels, uint64_t* pFrames, int* pFrameCount);

}  // namespace guest
