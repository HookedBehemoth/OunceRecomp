/* The game's frame loop and the clock: its present's event poll and its calc jobs' waits slept the host's way, and its
   frame-end clock read, which names the graphics module (libs/src/guest/guest_Clock.cpp: its sleeps and ticks). */
#include "hos.h"
#include "os.h"
#include <stdlib.h>
#include <string.h>

void hos_sleep_logged(int64_t ns, uint64_t lr);   /* (guest/hos_guest.h) */
uint64_t hos_tick_read(uint64_t lr);             /* (guest/hos_guest.h) */
extern volatile uint64_t hos_gfx_module;         /* (frame_rate.c) */

/* The calc jobs' runner f_800998a0 (label job_calc_runner: main and ModuleSystemWorker1-5 in calc stage C,
   docs/direct/frame-loop.md) waits for its sub-stages by SleepThread(20 us) and looking again, at three
   sites, ~30 times a frame on each of its six threads: the five others wait while one thread builds the occlusion grid
   (~0.5 ms) and while the last shape items finish. A sleep under a millisecond was yield-spun to its time (hos_sleep_ns), so
   the six threads stayed on the CPU for the whole phase: 4 of its 10 ms of CPU a frame (market, uncapped). Here it is
   a timed sleep with a 1 us timer slack (the thread's slack is set once; Linux's default 50 us would stretch each
   look): the phase keeps its wall time and uses ~3.9 ms less CPU a frame. Linux only
   (Windows' timers are ~0.5 ms coarse). The three SleepThread calls (bl at 0x8009a474,
   0x8009afec, 0x8009b230) are replaced by At rows (PATCH_AT ... instead, below) calling hos_oot_calc_sleep: SleepThread
   itself is the same for every caller */
static int calc_poll_nap(int64_t ns) {
    if (ns <= 0 || ns >= 1000000) return 0;
    os_sleep_ns(ns);   /* (os.h: the thread's timer slack is 1 ns) */
    return 1;
}

/* (At rows in place of f_800998a0 job_calc_runner's three SleepThread calls: x0 the time; lr the call's return address,
   for log.sleep) */
PATCH_AT(0x8009a474, word(0x94ef225b), instead, none, hos_oot_calc_sleep, as(x0, ns), as(k(0x8009a478), lr)) {
    if (!calc_poll_nap(ns)) hos_sleep_logged(ns, lr);
}
PATCH_AT_SITE(0x8009afec, word(0x94ef1f7d), instead, none, hos_oot_calc_sleep, x0, k(0x8009aff0));
PATCH_AT_SITE(0x8009b230, word(0x94ef1eec), instead, none, hos_oot_calc_sleep, x0, k(0x8009b234));

/* (frame_body's frame-end clock read, its GetSystemTick call at 0x8348c76c: libs' agl::DisplayFrame::RunFrameBody, which
   replaces it, asks through frame_spine.c; the graphics module, for frame_rate.c's real-time step) the tick, as GetSystemTick */
uint64_t oot_frame_end_tick(uint64_t module) {
    hos_gfx_module = module;
    return hos_tick_read(0x8348c770);
}
