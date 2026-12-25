/* The direct back end (libs/src/vk/, linked statically into the game executable) and the host: what each gives the other.

   The executable records the game's NVN command buffers (runtime/nvn_native.c) and calls the back end's functions by
   name: the renderer_* below, rx_nvn.h's rx_*, vk_list_api.h's gpu_* and gpu_cmd_api.h's vk::*. The back end calls the host's
   by name too (host.h). */
#pragma once

#include <stdint.h>

#include "rx_nvn.h"   /* (the NVN objects and command records: C) */

#ifdef __cplusplus
extern "C" {
#endif

/* (renderer) the controls' names (runtime/nn_hid.c, libs/src/host/media/host_Gamepads.cpp, the pad_ and key_ lines of ounce_options.ini):
   the Switch's buttons in nn::hid's bit order, and a gamepad's inputs by position, SDL's order (the bottom face
   button first: A on an Xbox pad, cross on a DualSense) */
enum { HOS_SW_A, HOS_SW_B, HOS_SW_X, HOS_SW_Y, HOS_SW_LS, HOS_SW_RS, HOS_SW_L, HOS_SW_R, HOS_SW_ZL, HOS_SW_ZR,
       HOS_SW_PLUS, HOS_SW_MINUS, HOS_SW_LEFT, HOS_SW_UP, HOS_SW_RIGHT, HOS_SW_DOWN, HOS_SW_N };
enum { HOS_PAD_SOUTH, HOS_PAD_EAST, HOS_PAD_WEST, HOS_PAD_NORTH, HOS_PAD_BACK, HOS_PAD_GUIDE, HOS_PAD_START,
       HOS_PAD_LSTICK, HOS_PAD_RSTICK, HOS_PAD_LSHOULDER, HOS_PAD_RSHOULDER, HOS_PAD_UP, HOS_PAD_DOWN, HOS_PAD_LEFT,
       HOS_PAD_RIGHT, HOS_PAD_LTRIGGER, HOS_PAD_RTRIGGER, HOS_PAD_N };
enum { HOS_BIND_PAD, HOS_BIND_KEY };
/* (renderer) the controller faces of the button prompts (games/oot/patches/prompts.c): the Switch, then tools/prompts/prompt_faces.py FACES' order;
   the Button prompts row's value is one more (0 Auto) */
enum { HOS_PROMPT_SWITCH, HOS_PROMPT_XBOX, HOS_PROMPT_PS4, HOS_PROMPT_PS5, HOS_PROMPT_STEAMDECK, HOS_PROMPT_N };
/* keys only (HOS_BIND_KEY), after the Switch's buttons: the left stick's and the camera's directions */
enum { HOS_KEY_MOVE_UP = HOS_SW_N, HOS_KEY_MOVE_DOWN, HOS_KEY_MOVE_LEFT, HOS_KEY_MOVE_RIGHT, HOS_KEY_CAM_UP,
       HOS_KEY_CAM_DOWN, HOS_KEY_CAM_LEFT, HOS_KEY_CAM_RIGHT, HOS_KEY_N };

/* (renderer) the display-list viewer's panel (libs/src/vk/vk_overlay.cpp, docs/dlist.md). F9 opens the viewer, which holds the
   next whole frame, and closes it. While it is open (renderer_overlay_open) the window's mouse and keys go to the panel:
   x, y the cursor in the window's pixels; button 1 left, 2 middle, 3 right (SDL's numbers), down 1 pressed; wheel:
   notches, away from the player positive; scancode: SDL's (USB HID usage), mod: SDL's modifier bits; text: typed
   characters, UTF-8 */
enum { RENDERER_OVL_MOTION, RENDERER_OVL_BUTTON, RENDERER_OVL_WHEEL, RENDERER_OVL_KEY, RENDERER_OVL_TEXT, RENDERER_OVL_LEAVE };
typedef struct RendererOverlayEvent {
    int kind;
    float x, y, wheel;
    int button, down, scancode;
    uint16_t mod;
    char text[32];
} RendererOverlayEvent;
int renderer_overlay_toggle(void);   /* 1: open now */
int renderer_overlay_open(void);
void renderer_overlay_event(const RendererOverlayEvent *e);

/* The back end's functions the host calls (besides rx_nvn.h's rx_*, vk_list_api.h's gpu_* and gpu_cmd_api.h's vk::*); the
   host's the back end calls are in host.h */
/* the device: 1; 0 when Vulkan is not usable (libs/src/vk/vk_main.cpp) */
int renderer_init(void);
/* the game's --precompile: the device, then the shader pack's programs into the caches (libs/src/vk/vk_precompile.cpp) */
int renderer_precompile(void);
/* the presents' target: the window's surface (window 1: host.h's hos_window_*), else an image of its own; 1 when
   started */
int renderer_start(int window);
/* the window's new size (noted; the next present makes the swapchain or image) */
void renderer_resize(int width, int height);
/* draws recorded and draws skipped for a shader not ready, since the start; shader jobs queued or running now */
void renderer_stats(int64_t *draws, int64_t *skipped, int64_t *pipelines);
/* waits until no shader job is queued or running; 0 when some still are after timeout_ns */
int renderer_wait_jobs(int64_t timeout_ns);

#ifdef __cplusplus
}
#endif
