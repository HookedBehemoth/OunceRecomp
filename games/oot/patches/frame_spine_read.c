/* Game patch: what the CPU reads back from the GPU (docs/graphics/seam/frame-spine.md): with hr.spine, libs' functions
   instead of the game's. Off: the game's own functions. */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "image_symbols.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

/* (a line at the first call and at each 10,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 10000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

/* ---- the depth grid (agl::DepthBufferEx): the flags, the grid's camera and its samples */
PATCH_FUNC(0x80365f00, word(0xd503237f), body(0x7f2d99cdf2bfd4bf), aapcs, none, spine_depth_grid_read, orig, as(x0, buffer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "report_reader_a");
    api->spine_depth_read_grid(GP(buffer));
}

/* ---- the local lights' visibility (gsys::LocalShadowManager): each light's mean, and the sum the GPU counted, set to 0 */
PATCH_FUNC(0x80354060, word(0x39703008), body(0x716da3baefb584c3), aapcs, none, spine_light_visibility_read, orig, as(x0, manager)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, manager);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "render_light_visibility_readback");
    api->spine_light_visibility_read(GP(manager));
}

/* ---- the exposure's light sums (gsys::SceneShadingAnalyzer): the averages, the sums set to 0, the tint's and the light's blocks */
PATCH_FUNC(0x80357060, word(0xd503237f), body(0x913d2f9eccdb34d6), aapcs, none, spine_exposure_read, orig, as(x0, analyzer), as(x1, flags)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, analyzer, flags);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "exposure_light_readback");
    api->spine_exposure_read(GP(analyzer), (uint32_t)flags, GP(g_scene_owner));
}

/* ---- a visibility query of game logic (agl::VisibilityQuery): the three slots, the result */
PATCH_FUNC(0x80825460, word(0xd503237f), body(0x64eaf40405afb767), aapcs, none, spine_visibility_read, orig, as(x0, query)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, query);
        return;
    }
    static volatile int32_t n, results;
    count_call(&n, "occl_query_result_read");
    api->spine_visibility_read(GP(query));
    if ((*(const uint8_t *)GP(query + 0x20) & 1) && os_atomic_inc(&results) <= 5) hos_log("frame spine: a visibility query's result: %llu samples", (unsigned long long)G64(query + 0x18));
}

/* ---- the depth analysis (agl::DepthBufferEx): the cells', the picture's and the ranges' depths */
PATCH_FUNC(0x80652a80, word(0x79402008), body(0xb31c578f5ac4fad1), aapcs, none, spine_depth_work_read, orig, as(x0, buffer), as(x1, view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer, view);
        return;
    }
    static volatile int32_t n, on;
    count_call(&n, "depth_grid_result_read");
    if ((G32(buffer + 8) >> 7 & 1) && os_atomic_inc(&on) == 1) hos_log("frame spine: the depth analysis is on");
    api->spine_depth_work_read(GP(buffer), (uint32_t)view);
}
