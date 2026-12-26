#pragma once

#include <optional>

#include "nn/types.h"

namespace sead {
class Random;
}

namespace ounce {

void CountVfx(s32 count, s64 amount, const char* pEffect);
void DeviationRan(const char* pId);
// A message one of the game's threads waited for and took (the benchmarks' scene counts them: libs/src/ounce/ounce_Scene.h)
void CountSceneMessage();
/// The text boxes' glyphs: a character plotted, a texture that got its texels. The log has them every 600 presents (ounce test's glyph_up)
void CountGlyphCell();
void CountGlyphUpload();
void ReportGlyphs(s64 present);

/// Test-only (debug.seed): the seed of a deterministic run, for each sead::Random that the game seeds from the tick; none in another
std::optional<u32> GetDebugSeed();
/// What the fluid draws from: the game's, or in a deterministic run one of its own, whose draws no other user shifts
sead::Random& GetFluidRandom(sead::Random& game);

/// Test-only (debug.rand=actor, game::ActorRandomScope): debug.seed or 0; none with the setting off
std::optional<u32> GetActorRandomSeed();

// Test-only (debug.rand=actor, DEVIATION(rand-vfx-seeds)): an emitter set's seed and its emitters' system seeds from
// the set's name, its rank among the sets of that name made so far and the count of the set's emitters seeded so far,
// in place of the draws from the system's one generator (*pSeed, left as it is with the setting off), whose order
// follows the threads that make the sets
void StableVfxSetSeed(const void* pSet, const char* pName, u32* pSeed);
void StableVfxModuleSeed(const void* pSet, u32* pSeed);

// Test-only (the scenario's freeze, DEVIATION(world-freeze)): whether the world stands still this frame
// (game_frozen_frames), and the GPU's work submitted so far done, its reports copied into memory (nn::gfx::Queue::Finish's)
bool WorldFrozen();
void FinishGpu();
/// Test-only (DEVIATION(load-hold)), the main thread at the end of a frame whose loads are held, its present submitted: what
/// the CPU reads of the GPU's answers from now on is this frame's
void MarkGpuAnswers();
/// Any thread, before it reads one: the marked frame's GPU work is waited for. In another run nothing is marked
void WaitGpuAnswers();

}  // namespace ounce
