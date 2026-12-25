/* The game's frame loop and the clock: its present's event poll and its calc jobs' waits slept the host's way, and its
   frame-end clock read, which names the graphics module (libs/src/guest/guest_Clock.cpp: its sleeps and ticks). */
#include "hos.h"
#include "os.h"
#include <stdlib.h>
#include <string.h>

void hos_sleep_logged(int64_t ns, uint64_t lr);   /* (guest/hos_guest.h) */
uint64_t hos_tick_read(uint64_t lr);             /* (guest/hos_guest.h) */
extern volatile uint64_t hos_gfx_module;         /* (frame_rate.c) */
void hos_load_woken(void);                       /* (libs/include/ounce/ounce_LoadHold.h: a test run's OnThreadWoken) */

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
    hos_load_woken();
}
PATCH_AT_SITE(0x8009afec, word(0x94ef1f7d), instead, none, hos_oot_calc_sleep, x0, k(0x8009aff0));
PATCH_AT_SITE(0x8009b230, word(0x94ef1eec), instead, none, hos_oot_calc_sleep, x0, k(0x8009b234));

/* (frame_body's frame-end clock read, its GetSystemTick call at 0x8348c76c: libs' agl::DisplayFrame::RunFrameBody, which
   replaces it, asks through frame_spine.c; the graphics module, for frame_rate.c's real-time step) the tick, as GetSystemTick */
uint64_t oot_frame_end_tick(uint64_t module) {
    hos_gfx_module = module;
    return hos_tick_read(0x8348c770);
}

/* OptimizeChangeBanc's loop f_8002f7a0 walks the area's placed objects in rounds: the next at once, or after a sleep of 16 ms
   when nothing was left to do, so how many a frame saw followed the PC. In a test run it takes a fixed number a frame
   (libs/include/ounce/ounce_LoadHold.h, DEVIATION(load-hold)) */
void hos_load_round(void);
int hos_load_rounds_end(void);
int hos_load_look(void);
PATCH_AT(0x8002f8d8, word(0xb9402e68), after, none, hos_oot_banc_round) { hos_load_round(); }   /* ldr w8, [x19, #0x2c] */
PATCH_AT(0x80032f24, word(0x94f0bfaf), instead, none, hos_oot_banc_sleep, as(x0, ns), as(k(0x80032f28), lr)) {   /* bl os_sleep_thread */
    if (!hos_load_rounds_end()) hos_sleep_logged((int64_t)ns, lr);
}

/* Loaders that look for work and sleep when they find none, so their loads came as the clock did: the PreActorModelCompose
   threads (actor_preactor_compose_job), for models to load and to build, every 100 ms; the terrain's (tera::FileResourceMgr),
   for its tiles' files to be there, every 16 ms (f_80bed5e0), and for what a tile's job waits for, every 5, 16 or 33 ms
   (f_807d8730). In a test run they look while the frame is held. In place of the conversion of the sleep's ticks to its
   time, before each one's sleep (0x8068de60, 0x80bed710, 0x807d93a8) */
PATCH_AT(0x8068de3c, word(0x94d75169), instead, x0, hos_oot_look_sleep, as(x0, ticks)) {   /* bl os_convert_to_time_span */
    return hos_load_look() ? 0 : ticks * (1000000000ULL / HOS_TICK_HZ);
}
PATCH_AT_SITE(0x80bed70c, word(0x94c1d335), instead, x0, hos_oot_look_sleep, x0);   /* bl os_convert_to_time_span */
PATCH_AT_SITE(0x807d93a4, word(0x94d2240f), instead, x0, hos_oot_look_sleep, x0);   /* bl os_convert_to_time_span */
