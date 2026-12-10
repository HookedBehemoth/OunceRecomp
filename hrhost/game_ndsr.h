#pragma once
// agl's NDSR networks as the game builds them (games/oot/patches/ndsr.c): each one logged with its kind and its ratios

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace gsys {
struct UpscaleNetwork;
}  // namespace gsys

namespace hrhost {

/// A network's ratio table, as ndsr_network_build takes it
struct NdsrRatios {
    f32 ratios[16] = {};
    u32 count = 0;   // +0x40
};
static_assert(NN_OFFSETOF(NdsrRatios, count) == 0x40);

/// What else ndsr_network_build takes, passed on as it is: four words of the pack's description (ndsr_network_setup's,
/// in the order w3, w4, w1, w2) and one for its memory (f_80f6d4e0's)
using NdsrWord = u64;

/// ndsr_network_build(ratios, ...): the game's network, logged
GUEST_WRAP(ndsr_network_build) gsys::UpscaleNetwork* BuildUpscaleNetwork(
    NdsrRatios* pRatios, NdsrWord w1, NdsrWord w2, NdsrWord w3, NdsrWord w4, NdsrWord memory,
    engine::Original<gsys::UpscaleNetwork*(NdsrRatios*, NdsrWord, NdsrWord, NdsrWord, NdsrWord, NdsrWord)> original);

}  // namespace hrhost
