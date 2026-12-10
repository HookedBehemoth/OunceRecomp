/* Game patch: the terrain of the translated frame (libs/docs/tera.md): libs' code (libs/src/tera) draws it
   instead of the game's. Off: the game's own functions */
#include "hos.h"
#include "patches.h"
#include "os.h"
#include "../../../hrhost/hr_host.h"

/* A shape of the terrain's model in a render job */
PATCH_FUNC(0x80435bc0, word(0xd503237f), body(0x38d38aeb92ea969d), aapcs, none, terrain_draw, as(x0, drawable), as(x1, view), as(x2, args)) {
    static volatile int32_t n;
    if (os_atomic_inc(&n) == 1) hos_log("terrain: libs' drawer runs");
    hr_host_spine_terrain_draw(GP(drawable), (uint32_t)view, GP(args));
}
