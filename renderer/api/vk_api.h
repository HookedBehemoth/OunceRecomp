/* The direct back end (ounce_renderer.so) and the game executable: what each gives the other.

   The executable records the game's NVN command buffers (runtime/nvn_native.c) and calls the back end through the rx_*
   functions (renderer/api/rx_nvn.h). runtime/rx_backend.c loads the library, hands it the host functions below and routes the
   rx_* calls to the table it returns. The executable and renderer are built and deployed together. */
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

/* what the executable gives the back end */
typedef struct MkwVkHost {
    void (*log)(const char *line);
    /* CPU memory (native host pointers) and NVN logical GPU addresses (39-bit address space) */
    int (*cpu_mapped)(const void *data, uint64_t size);
    uint8_t *(*nvn_cpu_ptr)(uint64_t gpu, uint64_t *avail);
    int (*nvn_read)(uint64_t gpu, void *dst, uint64_t n);
    int (*nvn_write)(uint64_t gpu, const void *src, uint64_t n);
    uint64_t (*nvn_address_limit)(void);
    void (*free_pages)(uint32_t *pages);
    /* clocks: the guest tick (31.25 MHz from the start), host ns */
    uint64_t (*ticks)(void);
    int64_t (*now_ns)(void);
    /* NVN texture layouts (nvn_tex.c) */
    void (*tex_layout)(const nvn_texdesc *d, nvn_texlayout *o);
    uint64_t (*tex_level_offset)(const nvn_texdesc *d, unsigned level);
    int (*fmt_bpb)(int format, int *bw, int *bh);
    void (*tex_level_tiles)(const nvn_texdesc *d, unsigned level, unsigned *tile_h, unsigned *tile_d);
    uint32_t (*tex_linear_stride)(const nvn_texdesc *d);
    int (*depth_minus_w)(void);
    /* the logical processors kept from the game's threads, for the replay thread (0: none) */
    uint64_t (*reserved_cpus)(void);
    /* (renderer) the gamepads' inputs held now (1 << HOS_PAD_*), whatever they are bound to: the Insert menu's
       (runtime/nn_hid.c) */
    uint32_t (*pad_raw)(void);
    /* (renderer) the controls, for the Insert menu's Controls page. button: the Switch's, HOS_SW_*; set HOS_BIND_PAD:
       the gamepad input that presses it (a HOS_PAD_* position, -1 none; slot 0 only); set HOS_BIND_KEY: the keys that
       do (Windows key codes, 0 none; slots 0 and 1; a mouse button's too, and HOS_KEY_* past the Switch's buttons).
       bind with button -1: all back to their defaults */
    int (*binding)(int set, int button, int slot);
    void (*bind)(int set, int button, int slot, int code);
    /// Display aspect of the presented picture, after crop: the camera aspect applied at startup.
    /// Zero means no override; the renderer then fits the cropped texture's pixel aspect.
    float (*aspect_ratio)(void);
    int (*take_key_press)(int key);
    /* (renderer) the free mouse (MkwVkPointer), read and its presses and wheel cleared: 1 when the cursor is over the
       window and the window has the focus. The Insert menu releases the mouse while it is open: WM_APP + 8 to the
       window, wParam 1 open, 0 closed (the capture it had then comes back) */
    int (*pointer)(MkwVkPointer *out);
    /* (renderer) the microphones for the game's input streams (runtime/nn_audio_in.c), for the Insert menu's Microphone row:
       how many there are (listing them again), one's name, and the row's choice: mode 0 off, 1 the system's default, 2 the
       microphone of that name (index: its place in the list, -1 while it is not plugged in) */
    int (*mic_count)(void);
    const char *(*mic_name)(int index);
    void (*mic_select)(int mode, const char *name, int index);
    /* (renderer) the controllers' motion sensors, for the Insert menu's Motion controls row (runtime/media/pad_sdl.c): 0 no
       controller, 1 controllers with no gyroscope, 2 one with a gyroscope */
    int (*gyro_status)(void);
    /* (renderer) the log lines queued so far written out now (runtime/hos_thread.c log_queue): before the back end ends
       the process itself (replay_fatal), so a device lost's report is not lost with it */
    void (*log_flush)(void);
    /* (renderer) the controller face of the button prompts the game was given at its start (games/oot/patches/prompts.c): HOS_PROMPT_*;
       -1 none (the game's own icons), or not chosen yet */
    int (*prompt_face)(void);
    /* (renderer) the game's romfs folder (--romfs, or romfs beside the executable): the overlays read the game's own menu font
       from it (gpu/legacy/vk/vk_imgui.cpp), in memory only */
    const char *(*romfs_dir)(void);
    /* (version 16) the settings (renderer/api/settings.h: setting_id), for renderer/vk_settings.cpp's accessors */
    int64_t (*setting_int)(int id);
    double (*setting_float)(int id);
    const char *(*setting_str)(int id);
    int (*setting_given)(int id);
    /* (version 18) the guest's call of nvnTextureInitialize on this thread, for the texture the back end is told of now:
       its return address and its caller's (0 for a texture told of later) */
    void (*texture_site)(uint64_t out[2]);
    /* (version 19, debug.drawlog) the guest's frame chain on this thread now: x30, then the return addresses up the x29
       chain, at most n; the count written (0: no guest context) */
    int (*guest_frames)(uint64_t *out, int n);
} MkwVkHost;

/* what the back end gives the executable: the rx_* functions (renderer/api/rx_nvn.h, rx_core) */
typedef struct MkwVkRenderer {
    int (*start)(void *hwnd);
    void (*resize)(int width, int height);
    const char *(*describe)(void);
    void (*stats)(int64_t *draws, int64_t *skipped, int64_t *pipelines);   /* draws recorded and draws skipped for a shader not ready, since the start; shader jobs queued or running now */
    uint64_t (*nvn_fence)(void);
    uint64_t (*nvn_pushed)(void);
    uint64_t (*nvn_replayed)(void);
    int (*nvn_wait)(uint64_t fence, uint64_t timeout_ns);
    void (*wait_writebacks_reading)(const void *p, uint64_t n);
    void (*nvn_finish)(void);
    void (*nvn_present)(const nvn_tex *t, const int crop[4]);
    void (*nvn_register_texture)(int id, const nvn_tex *t, const nvn_view *v);
    void (*nvn_register_sampler)(int id, const nvn_samp_par *p);
    void (*nvn_set_texture_pool_size)(int n);
    void (*nvn_texture_released)(const nvn_tex *t);
    void (*nvn_program_released)(const nvn_prog *p);
    void (*nvn_read_texels)(const nvn_tex *t, unsigned level, unsigned layer0, const NVNcopyRegion *r, uint8_t *dst,
                            uint64_t row_pitch, uint64_t image_pitch);
    void (*nvn_write_texels)(const nvn_tex *t, unsigned level, unsigned layer0, const NVNcopyRegion *r,
                             const uint8_t *src, uint64_t row_pitch, uint64_t image_pitch);
    void (*nvn_invalidate)(uint64_t gpu, uint64_t size);
    void (*nvn_pool_created)(uint64_t gpu, uint64_t size);   /* a memory pool made (non-virtual) */
    /* a texture initialized (its storage: whether the CPU's reads of a range may need a texture's texels) */
    void (*nvn_texture_created)(const nvn_tex *t);
    /* the CPU set an event's value: in order with the submits (the GPU's waits on it) */
    void (*nvn_event_signal)(uint64_t gpu, uint32_t value);
    /* (renderer) a fence of one queue: the value its own last submission signals (nvnQueueFenceSync) */
    uint64_t (*nvn_fence_q)(uint64_t queue);
    /* (native-vk, version 13) a program's stages set (nvnProgramSetShaders[Ext], InitializeFromBuilder), on the game's thread:
       queued for the shader objects' prefetch (vk_shader_object.cpp), nothing done here */
    void (*nvn_program_set)(const nvn_prog *p);
    /* the memory pools (renderer/vk_memory.cpp, renderer/api/nvn_pool_role.h), not virtual ones:
       - nvn_pool_create, at nvnMemoryPoolInitialize: the pool's class from its flags and role (fatal when no rule covers
         them, the message naming the pool and by, the role's patch), its Vulkan memory for the classes that have it, and
         the CPU pointer nvnMemoryPoolMap returns from then on: the storage, a mapped class's Vulkan mapping (seeded
         from the storage), or NULL (VRAM). *cls: the class;
       - nvn_pool_upload: [gpu, gpu + size) of an UPLOADED pool copied from its storage before the next submission's work
         (a file read into it, the game's flush of it); ignored for the other classes;
       - nvn_pool_destroy, at nvnMemoryPoolFinalize: a mapped pool's bytes copied back into its storage, its memory
         released once the GPU work that may use it completed. */
    void *(*nvn_pool_create)(uint64_t gpu, void *storage, uint64_t size, uint32_t flags, int role, const char *by,
                             int *cls);
    void (*nvn_pool_upload)(uint64_t gpu, uint64_t size);
    void (*nvn_pool_destroy)(uint64_t gpu, uint64_t size);
} MkwVkRenderer;

/* what the back end exports (Windows exports only what is marked; elsewhere the library is built hidden). The
   executable links the library (a needed library beside it; on Windows its import library) and calls these directly */
#if defined(_WIN32) && defined(MKWVK_BUILDING)
#define MKWVK_EXPORT __declspec(dllexport)
#elif defined(_WIN32)
#define MKWVK_EXPORT
#else
#define MKWVK_EXPORT __attribute__((visibility("default")))
#endif

/* the back end's table: null when Vulkan is not usable */
MKWVK_EXPORT const MkwVkRenderer *mkwvk_init(const MkwVkHost *host);
/* the game's --precompile (renderer/vk_precompile.cpp) */
MKWVK_EXPORT int mkwvk_precompile(const MkwVkHost *h, void (*progress)(int done, int of, int made, int kept, int failed));

/* (linux) what start() is given in place of a window handle (runtime/media/display_sdl.c): the window makes the
   surface (SDL_Vulkan_CreateSurface: X11 or Wayland) and says its size in pixels */
#define MKWVK_WINDOW_VERSION 2
typedef struct MkwVkWindow {
    uint32_t version;   /* MKWVK_WINDOW_VERSION */
    int (*create_surface)(void *window, void *instance, void *surface_out);   /* (VkInstance, VkSurfaceKHR *): 1 if made */
    void (*drawable_size)(void *window, int *width, int *height);
    void *window;
    /* (version 2) the refresh rate of the display the window is on, in mHz; 0 when not known (frame generation's Auto) */
    int (*refresh_mhz)(void *window);
} MkwVkWindow;

#ifdef __cplusplus
}
#endif
