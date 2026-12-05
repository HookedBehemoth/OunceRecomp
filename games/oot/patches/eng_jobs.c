/* The render-job recorder f_80084de0(ctx, drawctx, cmdpool, key, job, &range, stats) replaced for the direct back end.
   State and list tracking live in libs/src/ounce/ounce_RenderLists.cpp. */
#include "eng_jobs.h"
#include "patches.h"
#include "ounce/ounce_RenderLists.h"

int spine_render_job(uint64_t queue, uint64_t holder, uint64_t pool, uint64_t key, uint64_t pass, uint64_t range,
                     uint64_t arg);   /* frame_spine.c */

PATCH_FUNC(0x80084de0, word(0xd503237f), body(0x961fa51430550d71), aapcs, x0, eng_jobs_record,
           orig, as(x0, ctx), as(x1, drawctx), as(x2, pool), as(x3, key), as(x4, pass), as(x5, range),
           as(x6, arg)) {
    if (ounce_eng_jobs_active()) return guest_orig(orig);
    if (passes_recorder(key)) return ctx;
    ounce_eng_jobs_enter(ctx, drawctx, key, pass);
    const int spine = spine_render_job(ctx, drawctx, pool, key, pass, range, arg);
    const uint64_t r = spine ? ctx : guest_orig(orig);
    ounce_eng_jobs_exit();
    return r;
}

PATCH_AT(0x80085334, word(0xf9400108), after, none, eng_jobs_view, as(x25, view)) { eng_jobs_set_view(view); }
