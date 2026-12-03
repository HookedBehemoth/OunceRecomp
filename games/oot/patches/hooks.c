/* The game's side of the runtime's hook points (runtime/game_hooks.h): each hook calls the patches that take part
   there. */
#include "patches.h"
#include "rx_nvn.h"
#include "os.h"
#include "image_symbols.h"

const target_patch_hooks *target_patch;   /* (set before main: rt_slots.c) */
void dta_frame(void);   /* frame_spine_draw.c */
volatile int64_t nvn_texture_inits_dta;   /* (the textures agl's DynamicTextureAllocator made) */

void game_frame(void) {
    dta_frame();
    if (target_patch) target_patch->frame();
    patches_frame();   /* (the patches' lines) */
    hr_host_frame();   /* (hr_host.c, hr.host: hr's module loaded at the first present, its state every 600 presents) */
    determinism_present(hos_vi_present_number());   /* (debug.seed: the fluids' update counts at the dumped present) */
}

/* (agl's DynamicTextureAllocator::alloc, the game's (f_8005ed00 .. its end) or libs': the transient render targets' textures) */
int dta_allocating(void);   /* frame_spine.c */
static int dta_caller(uint64_t lr) { return dta_allocating() || (lr >= 0x8005ed00ull && lr < 0x80062b6cull); }

void game_texture_initializing(uint64_t obj, uint64_t gpu, const void *desc, uint64_t lr) {
    if (dta_caller(lr)) os_atomic_inc(&nvn_texture_inits_dta);
    /* (a texture in the transient slots, from any caller: its slot's bytes go to the back end first) */
    if (target_patch) target_patch->before_init(obj, gpu, desc, dta_caller(lr));
}

void game_texture_initialized(const void *nvn_texture) {
    /* (assets.c: a terrain tile given before its texture) */
    if (assets_tiles_pending || assets_tilelog) assets_texture_init(nvn_texture);
}

void game_pool_finalized(uint64_t gpu, uint64_t size) {
    assets_pool_finalized(gpu, size);   /* (assets.c: terrain tile bytes kept for that storage) */
}

/* ---- the benchmark (runtime/bench.c) ---- */
/* the engine's worker threads wait for work in sead's message-queue receive (f_834a3060; w1 0: a blocking receive),
   one receive a message taken */
PATCH_AT(0x834a3060, word(0xd503237f), before, none, bench_msg_taken, w1) {
    if (!w1) hos_bench_message();
}
int game_textures_settled(void) {
    const uint64_t mgr = (uint64_t)(uintptr_t)g_texture_data_mgr;   /* (+0x338 its Replace thread's "work pending") */
    return mgr && !*(const uint8_t *)GP(mgr + 0x338);
}

/* ---- the module bounds check of nnMain ---- */
/* __nnmusl_init_dso checks that nnMain lies in main's [base, end) (0x850565b0..0x850565bc): after its load of nnMain's
   address from the GOT slot 0x85e29e28 (sys_nn_main), x12 is nnMain's code in the image, the module the bounds are of
   (the slot holds nnMain's host function pointer, which lies outside it) */
PATCH_AT(0x850565b0, word(0xf947158c), after, x12, nnmusl_main_in_module) {   /* ldr x12, [x12, #0xe28] */
    return (uint64_t)(uintptr_t)g_sys_nn_main_code;
}
