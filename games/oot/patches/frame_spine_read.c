/* Game patch: what the CPU reads back from the GPU (docs/graphics/seam/frame-spine.md): libs' functions
   instead of the game's */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "image_symbols.h"
#include "../../../hrhost/hr_host.h"


/* (a line at the first call and at each 10,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 10000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

/* ---- the depth grid (agl::DepthBufferEx): the flags, the grid's camera and its samples */

/* ---- the local lights' visibility (gsys::LocalShadowManager): each light's mean, and the sum the GPU counted, set to 0 */

/* ---- the exposure's light sums (gsys::SceneShadingAnalyzer): the averages, the sums set to 0, the tint's and the light's blocks */
PATCH_FUNC(0x80357060, word(0xd503237f), body(0x913d2f9eccdb34d6), aapcs, none, spine_exposure_read, as(x0, analyzer), as(x1, flags)) {
    static volatile int32_t n;
    count_call(&n, "exposure_light_readback");
    hr_host_spine_exposure_read(GP(analyzer), (uint32_t)flags, GP(g_scene_owner));
}


