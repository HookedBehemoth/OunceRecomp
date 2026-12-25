/* What the game's patch files share: their calls of each other, over the runtime's renderer.h and its hook points
   (game_hooks.h, which hooks.c fills). */
#pragma once
#include "renderer.h"
#include "game_hooks.h"

/* determinism.c: MurmurHash3_x86_32 (also GameData's member hashes, seed 0) */
uint32_t murmur3_32(const char *key, size_t len, uint32_t seed);
#include "nvn_texels.h"
/* nvn_native.c nvnTextureInitialize, after the back end made its image: terrain tiles given for its storage before it */
extern volatile long assets_tiles_pending;
extern volatile long assets_tilelog;   /* (debug.tilelog, a diagnosis) */
void assets_texture_init(const void *nvn_texture);   /* (an nvn_tex) */
void assets_pool_finalized(uint64_t gpu, uint64_t size);
void assets_tiles_log(void);
/* patch_log.c: the game patches' counters, every 600 presents (nvn_native.c's present, direct mode) */
void patches_frame(void);

/* graphics.c: the local lights' shadow resolution scale (local_shadow_resolution: 0.5, 1, 2 or 4) */
float oot_local_shadow_scale(void);
/* determinism.c: debug.seed: at debug.blockdump's present, the fluids' update counts logged */
void determinism_present(long long present);
/* The slot of the sead::Random* the fluid draws from: `slot`, or with debug.seed its own */
uint64_t determinism_fluid_slot(uint64_t slot, uint64_t fluid);
/* rand_streams.c: debug.rand=actor: the actor streams' epoch at the anchor, their count logged at the dlist window's end */
void rand_present(long long present);
