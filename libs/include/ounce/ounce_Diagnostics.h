#pragma once

#include "nn/types.h"

namespace ounce {

void CountStep(s32 step);
void CountVfx(s32 count, s64 amount, const char* pEffect);
void DeviationRan(const char* pId);

// Test-only (debug.rand=actor, DEVIATION(rand-vfx-seeds)): an emitter set's seed and its emitters' system seeds from
// the set's name, its rank among the sets of that name made so far and the count of the set's emitters seeded so far,
// in place of the draws from the system's one generator (*pSeed, left as it is with the setting off), whose order
// follows the threads that make the sets
void StableVfxSetSeed(const void* pSet, const char* pName, u32* pSeed);
void StableVfxModuleSeed(const void* pSet, u32* pSeed);

}  // namespace ounce
