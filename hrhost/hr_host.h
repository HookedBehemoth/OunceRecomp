/* The translated frame's interface in the game's process (docs/graphics/hr-in-process.md), all of it linked into the game's
   executable: the functions of hrhost/ (C++) that the game's patches (C: games/oot/patches/frame_spine*.c, ...) call, and
   below them the functions of the game's patches that hrhost/ calls. Plain C with no runtime or libs/src/vk/ types. */
#ifndef HR_HOST_H
#define HR_HOST_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* ---- the translated frame (libs, docs/graphics/seam/frame-spine.md): called instead of the game's functions, on the
   game's threads and objects. The NVN functions are the renderer's, as the game calls them */
#ifdef __cplusplus
namespace engine { struct Addresses; }
typedef engine::Addresses spine_addresses;
#else
typedef struct spine_addresses spine_addresses;
#endif
void hr_host_spine_setup(const spine_addresses *addresses);
void hr_host_spine_record_frame(uint32_t parts);
uint32_t hr_host_spine_vfx_handle_is_alive(const void *handle);
void hr_host_spine_frame(int64_t present);   /* (each present: guest_CallCounts.cpp) */

/* ---- what hrhost/ calls in the game's patches (C; hrhost/game_call.h CALL_HOST counts each call). The settings, the log
   and the runtime's own functions it calls directly (hos.h, settings.h, upscale.h; engine_Calls.h's hr_engine_*) */
float hr_host_fixed_render_scale(void);
void hr_host_dynamic_resolution_ran(void);
uint64_t hr_host_picture_size(void);
uint32_t hr_host_display_refresh_wanted(void *settings);
uint64_t hr_host_window_frame_size(void);
void hr_host_scale_rt_pool(void *task);
float hr_host_sun_shadow_scale(void);
float hr_host_global_step(float base, float quotient);   /* (libs' agl::DisplayFrame::RunFrame) */
uint64_t hr_host_frame_end_tick(void *module);           /* (libs' agl::DisplayFrame::RunFrameBody) */
void hr_host_adjust_viewport(int32_t *x, int32_t *y, uint32_t *width, uint32_t *height);
float hr_host_local_shadow_scale(void);
float hos_render_scale_chosen(void);   /* (the render scale setting's value, as the game patches' frame rate code reads it) */

#ifdef __cplusplus
}
#endif
#endif