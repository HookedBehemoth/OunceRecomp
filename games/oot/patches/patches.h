/* What the game's patch files share: their calls of each other, over the runtime's renderer.h and its hook points
   (game_hooks.h, which hooks.c fills). */
#pragma once
#include "renderer.h"
#include "game_hooks.h"

/* rand_streams.c: MurmurHash3_x86_32 (also GameData's member hashes, seed 0) */
uint32_t murmur3_32(const char *key, size_t len, uint32_t seed);
/* graphics.c: the local lights' shadow resolution scale (local_shadow_resolution: 0.5, 1, 2 or 4) */
float oot_local_shadow_scale(void);
/* rand_streams.c: debug.rand=actor: the actor streams' epoch at the anchor, their count logged at the dlist window's end */
void rand_present(long long present);
