/* Game patch: what the CPU reads back from the GPU (docs/graphics/seam/frame-spine.md): with hr.spine, libs' functions
   instead of the game's. Off: the game's own functions. With hr.spine_check=1 both run from the same state and what they
   write is compared (spine_check.h) */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include <string.h>
#include "image_symbols.h"
#include "spine_check.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

/* (a line at the first call and at each 10,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 10000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

/* a block's member 0 in its current copy (agl::UniformBlock: +0x10 the layout, its members' offset +4; +0x18 the copy) */
static uint64_t member_0(uint64_t block) { return G64(block + 0x18) + G32(G64(G64(block + 0x10)) + 4); }

/* (the frames the GPU wrote into the two slots' data) */
static uint64_t grid_stamps(uint64_t buffer) {
    return (uint64_t)G32(member_0(buffer + 0x2bb0) + 0x1540) << 32 | G32(member_0(buffer + 0x2bb0 + 0x90) + 0x1540);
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
    const int checked = spine_check_state_begin();
    uint64_t stamps = 0;
    if (checked) {
        stamps = grid_stamps(buffer);
        spine_check_state_add("flags", buffer + 0x8, 0x14);
        spine_check_state_add("grid's camera", buffer + 0x2ce0, 0x240);
        spine_check_state_add("samples", G64(buffer + 0x2cd8), G32(buffer + 0x2cd0) * 8);
        guest_orig(orig, buffer);
        spine_check_state_libs();
    }
    api->spine_depth_read_grid(GP(buffer));
    /* (a frame the GPU finished between the two: libs may read a later one than the game did) */
    if (checked) spine_check_state_end(grid_stamps(buffer) == stamps ? "depth grid's read" : "depth grid's read, the GPU wrote meanwhile");
}
