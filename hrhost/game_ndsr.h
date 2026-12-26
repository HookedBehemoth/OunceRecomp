#pragma once
// agl's NDSR networks as the game builds them (games/oot/patches/ndsr.c): each one logged with its kind and its ratios

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace gsys {
struct UpscaleNetwork;
struct UpscaleRatios;
}  // namespace gsys

namespace hrhost {

/// What else hrhost::BuildUpscaleNetwork takes, passed on as it is: four words of the pack's description
/// (gsys::SmaaNetwork::Setup's, in the order w3, w4, w1, w2) and one for its memory (f_80f6d4e0's)
using NdsrWord = u64;

/// hrhost::BuildUpscaleNetwork(ratios, ...): the game's network, logged
GUEST_WRAP() gsys::UpscaleNetwork* BuildUpscaleNetwork(
    gsys::UpscaleRatios* pRatios, NdsrWord w1, NdsrWord w2, NdsrWord w3, NdsrWord w4, NdsrWord memory,
    engine::Original<gsys::UpscaleNetwork*(gsys::UpscaleRatios*, NdsrWord, NdsrWord, NdsrWord, NdsrWord, NdsrWord)> original);

}  // namespace hrhost
