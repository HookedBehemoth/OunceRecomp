#pragma once

#include "nn/types.h"

namespace ounce {

void CountStep(s32 step);
void CountVfx(s32 count, s64 amount, const char* pEffect);
void DeviationRan(const char* pId);
// A message one of the game's threads waited for and took (the benchmarks' scene counts them: runtime/bench.c)
void CountSceneMessage();

// Test-only (debug.rand=actor, DEVIATION(rand-vfx-seeds)): an emitter set's seed and its emitters' system seeds from
// the set's name, its rank among the sets of that name made so far and the count of the set's emitters seeded so far,
// in place of the draws from the system's one generator (*pSeed, left as it is with the setting off), whose order
// follows the threads that make the sets
void StableVfxSetSeed(const void* pSet, const char* pName, u32* pSeed);
void StableVfxModuleSeed(const void* pSet, u32* pSeed);

// Test-only (the scenario's freeze, DEVIATION(world-freeze)): whether the world stands still this frame
// (game_frozen_frames), and the GPU's work submitted so far done, its reports copied into memory (nn::gfx::Queue::Finish's)
bool WorldFrozen();
// Test-only (debug.still_env, DEVIATION(still-env)): whether what the environment moves by the time since the load
// stands still
bool EnvironmentStandsStill();
void FinishGpu();

}  // namespace ounce
