/* The game's frame loop and the clock: its frame-end clock read, which names the graphics module, and the pace of a loader
   that works in rounds (libs/src/guest/guest_Clock.cpp: the game's sleeps and ticks). */
#include "hos.h"

void hos_sleep_logged(int64_t ns, uint64_t lr);   /* (guest/hos_guest.h) */
uint64_t hos_tick_read(uint64_t lr);             /* (guest/hos_guest.h) */
extern volatile uint64_t hos_gfx_module;         /* (frame_rate.c) */

/* (agl::DisplayFrame::RunFrameBody's frame-end clock read, its GetSystemTick call at 0x8348c76c: libs' agl::DisplayFrame::RunFrameBody, which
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
PATCH_AT(0x8002f8d8, word(0xb9402e68), after, none, hos_oot_banc_round) { hos_load_round(); }   /* ldr w8, [x19, #0x2c] */
PATCH_AT(0x80032f24, word(0x94f0bfaf), instead, none, hos_oot_banc_sleep, as(x0, ns), as(k(0x80032f28), lr)) {   /* bl os_sleep_thread */
    if (!hos_load_rounds_end()) hos_sleep_logged((int64_t)ns, lr);
}
