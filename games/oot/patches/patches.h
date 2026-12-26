/* What the game's patch files share: their calls of each other, over the runtime's hook points (game_hooks.h) */
#pragma once
#include "game_hooks.h"
#include "renderer.h"

#ifdef __cplusplus
extern "C" {
#endif
/* rand_streams.c: MurmurHash3_x86_32 (also GameData's member hashes, seed 0) */
uint32_t murmur3_32(const char *key, size_t len, uint32_t seed);
/* rand_streams.c: debug.rand=actor: the actor streams' epoch at the anchor, their count logged at the dlist window's end */
void rand_present(long long present);
/* rand_streams.c: the actor streams count from the next frame on */
void rand_anchor_next_frame(void);
#ifdef __cplusplus
}

/* A value in the guest's memory */
template <typename T>
T& At(uint64_t address) { return *reinterpret_cast<T*>(A64_PTR(address)); }

/* (scenario.cpp) each update of the player: a command that a scenario passed on runs here, `sp` the game's stack */
void RunScenarioCommands(uint64_t player, uint64_t sp, bool isInPlay);
#endif
