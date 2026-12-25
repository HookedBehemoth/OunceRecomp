#pragma once

#include "guest/guest_Context.h"

/// What is left of NVN for the game's code. libs has every function of the game's that called it, so no proc has an
/// implementation. The game's slots of them are filled all the same: a body of the game's that a twin or debug.orig runs
/// calls through them, and stops the game with the proc's name
namespace ounce {

/// The proc of the name, as the game calls it. The device's questions are answered (vk_Device.h); any other call stops the
/// game with the name, unless the hook has answered it. The name is copied
guest::Code GetNvnProc(const char* pName);

/// Asked at each call of a proc, before anything else: true, the call is answered. pName is one pointer a name. For a
/// twin's child (ounce_Twin.cpp) and a coverage build's count (ounce_Coverage.cpp)
using NvnProcHook = bool (*)(const char* pName, guest::Context* pContext);
void SetNvnProcHook(NvnProcHook hook);

}  // namespace ounce
