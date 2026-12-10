/* The window, the sound, the microphones and the controllers on SDL3 (hos_sdl.h): the pinned SDL 3.4.20 that ounce build
   links into the executable (ounce/builder/src/sdl.rs; on Windows SDL3.dll beside the game, through its import library). */
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include "hos.h"
#include "hos_sdl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "os.h"

static void start_run(void *arg) {
    (void)arg;
    hos_log("sdl: SDL %d.%d.%d", SDL_VERSIONNUM_MAJOR(SDL_GetVersion()), SDL_VERSIONNUM_MINOR(SDL_GetVersion()),
            SDL_VERSIONNUM_MICRO(SDL_GetVersion()));
    /* (with no window nothing reads SDL's quit event: SDL's own SIGINT/SIGTERM handlers turned a SIGTERM into that event
       and the run went on until SIGKILL. The hint before SDL's first init (the audio's, before the controllers' in
       pad_sdl.c): SDL3's audio init starts its events and with them those handlers) */
    if (setting_bool(SET_HEADLESS)) SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
}
void hos_sdl_start(void) {
    static os_once once = OS_ONCE_INIT;
    os_once_run(&once, start_run, NULL);
}

int hos_sdl_init(uint32_t subsystems) {
    hos_sdl_start();
    return SDL_InitSubSystem(subsystems);
}
void hos_sdl_hint(const char *name, const char *value) {
    hos_sdl_start();
    SDL_SetHint(name, value);
}
void hos_sdl_identity(const char *name, const char *app_id) {
    hos_sdl_start();
    SDL_SetAppMetadata(name, NULL, app_id);
}
const char *hos_sdl_error(void) { return SDL_GetError(); }
void hos_sdl_message_box(const char *title, const char *text) {
    fprintf(stderr, "%s: %s\n", title, text);
    hos_sdl_start();
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, text, NULL);
}

/* ---- the window ---- */
void *hos_sdl_window(const char *title, int width, int height) {
    SDL_Window *w = SDL_CreateWindow(title, width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_VULKAN);
    if (w) SDL_SetWindowPosition(w, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    return w;
}
void hos_sdl_fullscreen(void *window, int on) { SDL_SetWindowFullscreen((SDL_Window *)window, on != 0); }
void hos_sdl_relative_mouse(void *window, int on) { SDL_SetWindowRelativeMouseMode((SDL_Window *)window, on != 0); }
int hos_sdl_desktop_size(int *width, int *height) {
    /* (the mode's size in screen units, times its pixel density: in pixels) */
    const SDL_DisplayMode *m = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    if (!m) return 0;
    const float density = m->pixel_density > 0 ? m->pixel_density : 1;
    *width = (int)(m->w * density + 0.5f), *height = (int)(m->h * density + 0.5f);
    return 1;
}
int hos_sdl_refresh_mhz(void *window) {
    if (!window) return 0;
    const SDL_DisplayID id = SDL_GetDisplayForWindow((SDL_Window *)window);
    const SDL_DisplayMode *m = id ? SDL_GetCurrentDisplayMode(id) : NULL;
    const float hz = m ? m->refresh_rate : 0;
    return hz > 1 && hz < 1000 ? (int)(hz * 1000 + 0.5f) : 0;
}
int hos_sdl_vulkan_surface(void *window, void *instance, void *surface_out) {
    return SDL_Vulkan_CreateSurface((SDL_Window *)window, (VkInstance)instance, NULL, (VkSurfaceKHR *)surface_out);
}
void hos_sdl_pixel_size(void *window, int *width, int *height) { SDL_GetWindowSizeInPixels((SDL_Window *)window, width, height); }
const uint8_t *hos_sdl_keys(int *count) {   /* (a bool each: a byte) */
    return (const uint8_t *)SDL_GetKeyboardState(count);
}
void hos_sdl_icon(void *window, const char *bmp) {
    SDL_Surface *icon = SDL_LoadBMP(bmp);
    if (!icon) {
        hos_log("display: no window icon: %s: %s", bmp, hos_sdl_error());
        return;
    }
    SDL_SetWindowIcon((SDL_Window *)window, icon);
    SDL_DestroySurface(icon);
}
uint32_t hos_sdl_mouse_buttons(void) { return SDL_GetMouseState(NULL, NULL); }
void hos_sdl_window_size(void *window, int *width, int *height) { SDL_GetWindowSize((SDL_Window *)window, width, height); }

/* ---- events ---- */
static void read_event(const SDL_Event *ev, HosSdlEvent *e) {
    memset(e, 0, sizeof *e);
    switch (ev->type) {
    case SDL_EVENT_QUIT: e->type = HOS_SDL_EV_QUIT; break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: e->type = HOS_SDL_EV_RESIZED; break;
    case SDL_EVENT_WINDOW_MOUSE_ENTER: e->type = HOS_SDL_EV_MOUSE_ENTER; break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: e->type = HOS_SDL_EV_MOUSE_LEAVE; break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: e->type = HOS_SDL_EV_FOCUS_GAINED; break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: e->type = HOS_SDL_EV_FOCUS_LOST; break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: e->type = HOS_SDL_EV_CLOSE; break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        e->type = ev->type == SDL_EVENT_KEY_DOWN ? HOS_SDL_EV_KEY_DOWN : HOS_SDL_EV_KEY_UP;
        e->scancode = (int)ev->key.scancode, e->mod = ev->key.mod, e->repeat = ev->key.repeat;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        e->type = HOS_SDL_EV_MOUSE_MOTION;
        e->x = ev->motion.x, e->y = ev->motion.y, e->dx = ev->motion.xrel, e->dy = ev->motion.yrel;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        e->type = ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN ? HOS_SDL_EV_MOUSE_DOWN : HOS_SDL_EV_MOUSE_UP;
        e->button = ev->button.button, e->x = ev->button.x, e->y = ev->button.y;
        break;
    case SDL_EVENT_TEXT_INPUT:
        e->type = HOS_SDL_EV_TEXT;
        snprintf(e->text, sizeof e->text, "%s", ev->text.text ? ev->text.text : "");
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        e->type = HOS_SDL_EV_MOUSE_WHEEL;
        e->wheel = ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -ev->wheel.y : ev->wheel.y;
        break;
    default: break;
    }
}
void hos_sdl_text_input(void *window, int on) {
    if (on) SDL_StartTextInput((SDL_Window *)window);
    else SDL_StopTextInput((SDL_Window *)window);
}
int hos_sdl_wait_event(HosSdlEvent *e, int timeout_ms) {
    SDL_Event ev;
    const int got = SDL_WaitEventTimeout(&ev, timeout_ms);
    if (got) read_event(&ev, e);
    return got;
}
int hos_sdl_poll_event(HosSdlEvent *e) {
    SDL_Event ev;
    const int got = SDL_PollEvent(&ev);
    if (got) read_event(&ev, e);
    return got;
}

/* ---- sound ---- */
typedef struct {
    void (*pull)(void *user, uint8_t *out, int len);
    void *user;
    int frame;   /* bytes a sample frame (all channels) */
} Pull;
static void SDLCALL pull_more(void *p, SDL_AudioStream *stream, int want, int total) {   /* (a stream asks for want more bytes) */
    (void)total;
    const Pull *s = (const Pull *)p;
    uint8_t buf[4096];
    /* whole sample frames at a time: SDL3 takes no part of one (4096 bytes is not whole 5.1 frames, 12 bytes each:
       every piece was refused and 5.1 played silence) */
    const int most = (int)sizeof buf / s->frame * s->frame;
    for (int n; want > 0; want -= n) {
        n = want < most ? want : most;
        s->pull(s->user, buf, n);
        SDL_PutAudioStreamData(stream, buf, n);
    }
}
int hos_sdl_audio_open(int freq, int channels, int s16, void (*pull)(void *user, uint8_t *out, int len), void *user) {
    /* (the device's buffer: the mixer's frame, 480 samples, unless the environment names another) */
    if (!getenv("SDL_AUDIO_DEVICE_SAMPLE_FRAMES")) hos_sdl_hint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "480");
    if (!hos_sdl_init(SDL_INIT_AUDIO)) return 0;
    Pull *p = (Pull *)calloc(1, sizeof *p);
    p->pull = pull, p->user = user, p->frame = channels * (s16 ? 2 : 4);
    const SDL_AudioSpec spec = {s16 ? SDL_AUDIO_S16LE : SDL_AUDIO_F32LE, channels, freq};
    SDL_AudioStream *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, pull_more, p);
    if (stream && SDL_ResumeAudioStreamDevice(stream)) return 1;
    free(p);
    return 0;
}
/* the default output's channels */
int hos_sdl_audio_channels(void) {
    if (!hos_sdl_init(SDL_INIT_AUDIO)) return 2;
    SDL_AudioSpec spec = {0, 0, 0};
    int frames = 0;
    const int n = SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &frames) ? spec.channels : 0;
    return n > 0 ? n : 2;
}

/* ---- (runtime) microphones: SDL3's recording devices, a stream each opened, in the format asked for, read as the game
   asks ---- */
int hos_sdl_mic_list(uint32_t *ids, char (*names)[128], int max) {
    if (!hos_sdl_init(SDL_INIT_AUDIO)) return 0;
    int count = 0, n = 0;
    SDL_AudioDeviceID *all = SDL_GetAudioRecordingDevices(&count);
    for (int i = 0; all && i < count && n < max; i++, n++) {
        const char *name = SDL_GetAudioDeviceName(all[i]);
        ids[n] = all[i];
        snprintf(names[n], 128, "%s", name ? name : "Microphone");
    }
    SDL_free(all);
    return n;
}
void *hos_sdl_mic_open(uint32_t id, int freq, int channels, uint16_t sdl_format) {
    if (!hos_sdl_init(SDL_INIT_AUDIO)) return NULL;
    const SDL_AudioSpec spec = {(SDL_AudioFormat)sdl_format, channels, freq};
    SDL_AudioStream *s = SDL_OpenAudioDeviceStream(id ? id : SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec, NULL, NULL);
    if (s && !SDL_ResumeAudioStreamDevice(s)) {   /* (one that does not start did not open) */
        SDL_DestroyAudioStream(s);
        s = NULL;
    }
    return s;   /* (none: the caller says so, once: hos_sdl_error) */
}
int hos_sdl_mic_available(void *mic) { return mic ? SDL_GetAudioStreamAvailable((SDL_AudioStream *)mic) : 0; }
int hos_sdl_mic_read(void *mic, void *dst, int bytes) {
    if (!mic || bytes <= 0) return 0;
    const int n = SDL_GetAudioStreamData((SDL_AudioStream *)mic, dst, bytes);
    return n > 0 ? n : 0;
}
void hos_sdl_mic_clear(void *mic) {
    if (mic) SDL_ClearAudioStream((SDL_AudioStream *)mic);
}
void hos_sdl_mic_close(void *mic) {
    if (mic) SDL_DestroyAudioStream((SDL_AudioStream *)mic);
}

/* ---- controllers ---- */
int hos_sdl_pads_list(int32_t *ids, int max) {
    int count = 0, n = 0;
    SDL_JoystickID *got = SDL_GetGamepads(&count);
    for (int i = 0; got && i < count && n < max; i++) ids[n++] = (int32_t)got[i];
    SDL_free(got);
    return n;
}
void *hos_sdl_pad_open(int32_t id) { return SDL_OpenGamepad((SDL_JoystickID)id); }
void hos_sdl_pad_close(void *pad) { SDL_CloseGamepad((SDL_Gamepad *)pad); }
int hos_sdl_pad_connected(void *pad) { return SDL_GamepadConnected((SDL_Gamepad *)pad); }
void hos_sdl_pads_update(void) { SDL_UpdateGamepads(); }
int hos_sdl_pad_button(void *pad, int button) { return SDL_GetGamepadButton((SDL_Gamepad *)pad, (SDL_GamepadButton)button); }
int16_t hos_sdl_pad_axis(void *pad, int axis) { return SDL_GetGamepadAxis((SDL_Gamepad *)pad, (SDL_GamepadAxis)axis); }
const char *hos_sdl_pad_name(void *pad) {
    const char *n = SDL_GetGamepadName((SDL_Gamepad *)pad);
    return n ? n : "?";
}
int32_t hos_sdl_pad_id(void *pad) { return (int32_t)SDL_GetGamepadID((SDL_Gamepad *)pad); }
void hos_sdl_pad_rumble(void *pad, uint16_t low, uint16_t high, uint32_t ms) { SDL_RumbleGamepad((SDL_Gamepad *)pad, low, high, ms); }
int hos_sdl_pad_type(void *pad) { return (int)SDL_GetGamepadType((SDL_Gamepad *)pad); }
int hos_sdl_pad_effect(void *pad, const void *data, int size) { return SDL_SendGamepadEffect((SDL_Gamepad *)pad, data, size); }
int hos_sdl_pad_has_sensor(void *pad, int type) { return SDL_GamepadHasSensor((SDL_Gamepad *)pad, (SDL_SensorType)type); }
int hos_sdl_pad_sensor_enable(void *pad, int type, int on) {
    return SDL_SetGamepadSensorEnabled((SDL_Gamepad *)pad, (SDL_SensorType)type, on != 0);
}
int hos_sdl_pad_sensor(void *pad, int type, float *data, int n) {
    return SDL_GetGamepadSensorData((SDL_Gamepad *)pad, (SDL_SensorType)type, data, n);
}
