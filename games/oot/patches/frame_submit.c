/* Game patch: what the CPU submits to the NVN queues (docs/graphics/seam/nvn-ownership.md, section A): libs' functions (libs/src/agl/agl_GpuJobs.cpp) instead of the game's. Off: the game's own functions */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "image_symbols.h"
#include <string.h>
#include "../../../hrhost/hr_host.h"

extern volatile int64_t hos_present_count;

/* (a line at the first call and at each 10,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 10000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

/* (each 300 presents: how often each way of submitting ran so far) */
static void log_counts(void) {
    static volatile int32_t logged;
    const int32_t now = (int32_t)(hos_present_count / 300);
    if (os_atomic_xchg(&logged, now) == now) return;
    uint32_t c[12];
    hr_host_spine_submit_counts(c);
    hos_log("frame spine: submits so far: at once %u, fenced %u, fence waits %u, put on the waiting list %u, sorted submits %u (%u lists, %u at most, %u without the lock), layer lists %u, holder %u, flushes %u, finishes %u",
            c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11]);
}

/* ---- a list ends: it waits for the frame's submit or is submitted now */
PATCH_FUNC(0x806668b0, word(0xd503237f), body(0xa327128f2da66741), aapcs, none, submit_end_compute_list, as(x0, holder)) {
    static volatile int32_t n;
    count_call(&n, "frame_list_end_submit");
    log_counts();
    hr_host_spine_submit_end_compute_list(GP(holder));
}

/* ---- submits */

/* ---- primary gate, single list submit, events, window & present (sections A & B) */

