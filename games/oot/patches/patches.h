/* What the game's patch files share: their calls of each other, over the runtime's hook points (game_hooks.h) */
#pragma once
#include "game_hooks.h"
#include "renderer.h"

#ifdef __cplusplus
/* A value in the guest's memory */
template <typename T>
T& At(uint64_t address) { return *reinterpret_cast<T*>(A64_PTR(address)); }

/* (scenario.cpp) each update of the player: a command that a scenario passed on runs here, `sp` the game's stack */
void RunScenarioCommands(uint64_t player, uint64_t sp, bool isInPlay);
#endif
