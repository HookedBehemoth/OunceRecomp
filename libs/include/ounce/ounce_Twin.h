#pragma once
// A twin build's patch entries (ounce tool boundary --twin, docs/twin.md): a replaced function's entry runs libs' port,
// and at a sampled call first the twin: the game's body and the port from the same state, in a child process
// (ounce_TwinCore.h), what they wrote compared and logged (twin: lines). Only the twin build links this

#include <atomic>
#include <cstdint>

#include "ounce/ounce_TwinCore.h"

namespace ounce {

/// The kinds of call a function has, each a bit of what pGet gives for a call's x0 to x7 (ounce_TwinCases.cpp)
struct TwinCases {
    const char* pLabel;
    const char* const* pNames;
    uint32_t (*pGet)(const uint64_t* pArgs);
};
/// A function's cases, or null
const TwinCases* FindTwinCases(const char* pLabel);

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
    /// debug.orig names it (its game body runs in the frames code game asks for): -1 not read yet, 0 no, 1 yes
    std::atomic<int8_t> orig{-1};
    /// its samples of each case (debug.twin_cases)
    std::atomic<uint32_t> caseSamples[32] = {};
};

/// the entry of a replaced function in a twin build: the twin on a sampled call, then the port; in a frame of game code
/// (hos_code_game, a scenario's code game) the game's body instead, for a function debug.orig names
/// `registers`: the call's, and what it returns; `game` and `port`: guest functions
void Twin(TwinSite& site, twin::Registers& registers, uint64_t game, uint64_t port);

}  // namespace ounce
