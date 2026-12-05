/* Game patch: the foliage (docs/graphics/seam/nvn-ownership.md, section E): with hr.spine, libs' functions instead of the
   game's. Off: the game's own functions. */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "image_symbols.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

/* (gsys::StorageBlockList: +0xc the copies, +0x10 the current one, +0x20 the blocks: the one that will be current) */
static uint64_t next_block(uint64_t list) {
    const uint32_t cur = G32(list + 0x10), next = G32(list + 0xc) > 1 ? 1 - cur : cur;
    return G64(list + 0x20) + 0x90 * (uint64_t)(next < G32(list + 0x18) ? next : 0);
}

/* ---- the foliage's frame start (gsys::FoliageCullContext): the scene, the GPU lists, the views' constants, the gather
   query's result */
PATCH_FUNC(0x805879e0, word(0xd503237f), body(0x5ed4ff0e5a85294b), aapcs, none, spine_foliage_frame_begin, orig, as(x0, context), as(x1, views), as(w2, count)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, context, views, count);
        return;
    }
    static volatile int32_t n, cuts;
    const int32_t k = os_atomic_inc(&n);
    if (k % 10000 == 1) hos_log("frame spine: cull_frame_begin: %d calls by libs", k);
    const uint64_t cut = next_block(G64(context + 0x338) + 0x58);
    const uint32_t cut_count = G32(G64(cut + 0x18) + G32(G64(G64(cut + 0x10)) + 4 * 12 + 4));
    api->spine_foliage_frame_begin(GP(context), views ? GP(views) : NULL, (int32_t)count);
    if (cut_count && os_atomic_inc(&cuts) <= 20) hos_log("frame spine: the grass cut record: %u cuts read back", cut_count);
}
