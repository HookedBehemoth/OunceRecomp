// The game's side of the runtime's hook points (runtime/game_hooks.h)
#include "hos.h"
#include "image_symbols.h"
#include "patches.h"

// The game has one xorshift128 generator for whatever has none of its own, and its code has the draws inlined: 322 sites load the
// variable's address from the GOT slot, 104 reach it by adrp + add. Each looks for the sead::Random* in this cell first: the address of
// one, or 0: the variable (always, with debug.rand off). libs' actor steps fill it (game::ActorRandomScope,
// DEVIATION(rand-actor-streams))
PATCH_REDIRECT(0x84e9f788, 8, rand_stream_cell, slots(0x84c9df08), "the global sead::Random*: an actor's own generator with debug.rand=actor");

int game_textures_settled(void) {
    constexpr uint64_t kReplacePending = 0x338;   // (of agl::TextureDataMgr: its Replace thread has work)
    const uint64_t manager = *reinterpret_cast<const uint64_t*>(g_texture_data_mgr);
    return manager != 0 && At<uint8_t>(manager + kReplacePending) == 0;
}

// __nnmusl_init_dso checks that nnMain lies in the module's bounds. The slot that it reads holds nnMain's host function, which is outside
// the image: it gets nnMain's place in the image
PATCH_AT(0x850565b0, word(0xf947158c), after, x12, nnmusl_main_in_module) { return reinterpret_cast<uint64_t>(g_sys_nn_main_code); }
