/* The direct back end (renderer/, linked statically into the game executable) and the host: what each gives the other.

   The executable records the game's NVN command buffers (runtime/nvn_native.c) and calls the back end's functions by
   name: the mkwvk_* below, rx_nvn.h's rx_*, vk_list_api.h's and gpu_cmd_api.h's gpu_*. The back end calls the host's
   by name too (host.h). */
#pragma once

#include <stdint.h>

#include "rx_nvn.h"   /* (the NVN objects and command records: C) */

#ifdef __cplusplus
extern "C" {
#endif

/* (renderer) the controls' names (runtime/nn_hid.c, runtime/media/pad_sdl.c, the pad_ and key_ lines of ounce_options.ini):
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

/* (renderer) the mouse over the window while it is free (not captured): the Insert menu's (runtime/display.c,
   runtime/media/display_sdl.c). x and y: the cursor in the window's pixels, of a window width x height pixels (the
   swapchain's, as a rule); held: the buttons down now, pressed: those pressed since the last read (1 left, 2 right,
   4 middle); wheel: the wheel's notches since then, away from the player positive */
enum { HOS_MOUSE_LEFT = 1, HOS_MOUSE_RIGHT = 2, HOS_MOUSE_MIDDLE = 4 };
typedef struct MkwVkPointer {
    int32_t x, y, width, height;
    uint32_t held, pressed;
    int32_t wheel;
} MkwVkPointer;

/* (renderer) the display-list viewer's panel (renderer/vk_overlay.cpp, docs/dlist.md). F9 opens the viewer, which holds the
   next whole frame, and closes it. While it is open (mkwvk_overlay_open) the window's mouse and keys go to the panel:
   x, y the cursor in the window's pixels; button 1 left, 2 middle, 3 right (SDL's numbers), down 1 pressed; wheel:
   notches, away from the player positive; scancode: SDL's (USB HID usage), mod: SDL's modifier bits; text: typed
   characters, UTF-8 */
enum { MKWVK_OVL_MOTION, MKWVK_OVL_BUTTON, MKWVK_OVL_WHEEL, MKWVK_OVL_KEY, MKWVK_OVL_TEXT, MKWVK_OVL_LEAVE };
typedef struct MkwVkOverlayEvent {
    int kind;
    float x, y, wheel;
    int button, down, scancode;
    uint16_t mod;
    char text[32];
} MkwVkOverlayEvent;
int mkwvk_overlay_toggle(void);   /* 1: open now */
int mkwvk_overlay_open(void);
void mkwvk_overlay_event(const MkwVkOverlayEvent *e);

/* The back end's functions the host calls (besides rx_nvn.h's rx_*, vk_list_api.h's and gpu_cmd_api.h's gpu_*); the
   host's the back end calls are in host.h */
/* the device: 1; 0 when Vulkan is not usable (renderer/vk_main.cpp) */
int mkwvk_init(void);
/* the game's --precompile: the device, then the shader pack's programs into the caches (renderer/vk_precompile.cpp) */
int mkwvk_precompile(void (*progress)(int done, int of, int made, int kept, int failed));
/* the presents' target: the window's surface (window 1: host.h's hos_window_*), else an image of its own; 1 when
   started */
int mkwvk_start(int window);
/* the window's new size (noted; the next present makes the swapchain or image) */
void mkwvk_resize(int width, int height);
/* draws recorded and draws skipped for a shader not ready, since the start; shader jobs queued or running now */
void mkwvk_stats(int64_t *draws, int64_t *skipped, int64_t *pipelines);

#ifdef __cplusplus
}
#endif
