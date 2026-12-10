/* Game patch: the translated frame (hrhost/, docs/graphics/hr-in-process.md), statically linked */
#include "hos.h"
#include "patches.h"
#include "upscale.h"
#include "../../../hrhost/hr_host.h"

extern volatile int64_t hos_present_count;   /* (display.c) */

/* (hr_host.h HR_HOST_EXE_IMPORTS: what hrhost/ calls in the executable) */
void hr_host_log(const char *line) { hos_log("%s", line); }
int64_t hr_host_setting_int(uint32_t id) { return setting_int((setting_id)id); }
void hr_host_setting_write_int(uint32_t id, int64_t value) { setting_write_int((setting_id)id, value); }
uint32_t hr_host_upscaler_allows(uint32_t kind, float scale) { return hos_upscaler_allows((hos_upscaler)kind, scale) != 0; }
uint32_t hr_host_upscaler_get(void) { return (uint32_t)hos_upscaler_get(); }
void hr_host_upscaler_set(uint32_t kind) { hos_upscaler_set((hos_upscaler)kind); }
float hos_render_scale_chosen(void);   /* (frame_rate.c: render_scale's value) */
float hr_host_render_scale_chosen(void) { return hos_render_scale_chosen(); }

/* (hooks.c game_frame, at each present) the calls back into the game counted */
void hr_host_frame(void) {
    hr_host_spine_frame(hos_present_count);
}
