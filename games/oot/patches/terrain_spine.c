/* Game patch: the terrain of the translated frame (libs/docs/tera.md): with hr.spine, libs' code (libs/src/tera) draws it
   instead of the game's. Off: the game's own functions */
#include "hos.h"
#include "patches.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

/* A shape of the terrain's model in a render job */
PATCH_FUNC(0x80435bc0, word(0xd503237f), body(0x38d38aeb92ea969d), aapcs, none, terrain_draw, orig, sp, as(x0, drawable), as(x1, view), as(x2, args)) {
    const hr_host_api *api = frame_spine();
    if (api) api->spine_terrain_draw(GP(drawable), (uint32_t)view, GP(args));
    else guest_orig(orig, drawable, view, args);
}
