#pragma once

#include <cstdint>

/// NVN for the game's own code, in a twin and a coverage build alone. libs has every function of the game's that called NVN, so in a
/// normal build no code that runs does, and the game's slots of its 735 procs stay empty. These two builds fill them: a body of
/// the game's that a twin or debug.orig runs calls through them, and a coverage build counts who does. The device's questions are
/// answered (vk_Device.h); any other call stops the game with the proc's name, unless the hook has answered it
namespace ounce {

/// A call of a proc: x0 to x8, x0 its answer too, and the address it returns to
struct NvnProcCall {
    uint64_t x[9];
    uint64_t lr;
};

/// Asked at each call of a proc, before anything else: true, the call is answered. pName is one pointer a name. For a
/// twin's child (ounce_Twin.cpp) and a coverage build's count (ounce_Coverage.cpp)
using NvnProcHook = bool (*)(const char* pName, NvnProcCall& call);
void SetNvnProcHook(NvnProcHook hook);

}  // namespace ounce
