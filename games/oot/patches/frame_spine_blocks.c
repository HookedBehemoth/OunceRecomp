/* Game patch: the uniform and storage blocks of the views and the environment: libs' functions write them instead of the game's */
#include "hos.h"
#include "patches.h"
#include "../../../hrhost/hr_host.h"

/* ---- the fluid's and the water surface's grids */
PATCH_FUNC(0x8048b8a0, word(0x3940c008), body(0xfec4fb4f1e470427), aapcs, none, blocks_fluid, as(x0, fluid), as(x1, scene), as(x2, view)) {
    const uint64_t random = G64(determinism_fluid_slot(*(uint64_t *)IMG_PTR(0x84c9df08)));
    hr_host_spine_fluid(GP(fluid), GP(scene), GP(view), GP(random));
}

