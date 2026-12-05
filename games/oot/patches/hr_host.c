/* Game patch: the translated frame (hrhost/, docs/graphics/hr-in-process.md), statically linked */
#include "hos.h"
#include "patches.h"
#include "../../../hrhost/hr_host.h"

extern volatile int64_t hos_present_count;   /* (display.c) */
int frame_spine_started(void);               /* (frame_spine.c) 0: not started yet */

/* (hr_host.h HR_HOST_EXE_IMPORTS: what hrhost/ calls in the executable) */
void hr_host_log(const char *line) { hos_log("%s", line); }

/* (hooks.c game_frame, at each present) the calls back into the game counted */
void hr_host_frame(void) {
    if (frame_spine_started()) hr_host_spine_frame(hos_present_count);
}
