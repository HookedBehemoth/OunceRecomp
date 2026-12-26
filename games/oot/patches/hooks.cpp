// The game's side of the runtime's hook points (runtime/game_hooks.h)
#include "hos.h"
#include "image_symbols.h"
#include "patches.h"

void game_frame(void) { rand_present(hos_vi_present_number()); }

int game_textures_settled(void) {
    constexpr uint64_t kReplacePending = 0x338;   // (of agl::TextureDataMgr: its Replace thread has work)
    const uint64_t manager = *reinterpret_cast<const uint64_t*>(g_texture_data_mgr);
    return manager != 0 && At<uint8_t>(manager + kReplacePending) == 0;
}

// __nnmusl_init_dso checks that nnMain lies in the module's bounds. The slot that it reads holds nnMain's host function, which is outside
// the image: it gets nnMain's place in the image
PATCH_AT(0x850565b0, word(0xf947158c), after, x12, nnmusl_main_in_module) { return reinterpret_cast<uint64_t>(g_sys_nn_main_code); }
