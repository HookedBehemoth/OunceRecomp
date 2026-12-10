/* Game patch: the uniform and storage blocks of the views and the environment (docs/graphics/seam/gpu-memory.md): libs' functions write them instead of the game's */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "../../../hrhost/hr_host.h"


/* (a line at the first call and at each 10,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 10000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}













PATCH_FUNC(0x8034cea0, word(0x394a4008), body(0x517389c5da3767f0), aapcs, none, blocks_water_volumes, as(x0, volumes), as(w1, view), as(x2, frustum)) {
    static volatile int32_t n;
    count_call(&n, "water_volume_view_list_build");
    hr_host_spine_water_volumes(GP(volumes), (uint32_t)view, GP(frustum));
}










/* ---- the environment's lights. The lists and what a light tells of itself are the game's; the blocks' copies and what goes
   into them are libs' (a light at a time: the lists call the second function) */

/* ---- the fluid's and the water surface's grids */
PATCH_FUNC(0x8048b8a0, word(0x3940c008), body(0xfec4fb4f1e470427), aapcs, none, blocks_fluid, as(x0, fluid), as(x1, scene), as(x2, view)) {
    static volatile int32_t n;
    count_call(&n, "fluid_update");
    const uint64_t random = G64(determinism_fluid_slot(*(uint64_t *)IMG_PTR(0x84c9df08), fluid));
    hr_host_spine_fluid(GP(fluid), GP(scene), GP(view), GP(random));
}







