#pragma once
// A twin build's patch entries (ounce tool boundary --twin, docs/twin.md): a replaced function's entry runs libs' port,
// and at a sampled call first the twin: the game's body and the port from the same state, in a child process
// (twin_core.h), what they wrote compared and logged (twin: lines). Only the twin build links this

#include <atomic>
#include <cstdint>

#include "twin_core.h"

namespace hrhost {

/// One replaced function: its label, its result, and its calls and samples so far
struct TwinSite {
    const char* pLabel;
    twin::ResultSpec result;
    /// the bytes of its arguments on the guest's stack at the call's SP (AAPCS64's stage C)
    uint32_t stackSize = 0;
    std::atomic<uint32_t> calls{0};
    std::atomic<uint32_t> samples{0};
    /// a sampled call came while another thread's twin ran: the next call is sampled instead
    std::atomic<bool> pending{false};
    /// debug.twin names it: -1 not read yet, 0 no, 1 yes
    std::atomic<int8_t> chosen{-1};
};

/// the entry of a replaced function in a twin build: the twin on a sampled call, then the port
void Twin(TwinSite& site, GuestContext* pContext, void (*pGame)(GuestContext*), void (*pPort)(GuestContext*));

}  // namespace hrhost
