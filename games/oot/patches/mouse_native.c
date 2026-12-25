/* (patch) Native mouse look (mouse_camera=native, off by default):
   the captured mouse turns the player camera's own yaw and pitch, in degrees, with no dead zone, no response curve, no
   smoothing and no top speed, in place of the mouse as the right stick (ounce_MouseStick.h).

   Where the angles are: the player camera's update, f_80644c80 (a virtual method, the camera in x0), calls
   hos_mouse_camera first (the lifter's At probe after its first instruction, PATCH_AT declarations, runtime/patch.h), on the game's thread,
   once a frame while that camera runs. The camera holds its pitch limits at +0x178 ({-85, 89} in the field), its pitch at +0x18c and its yaw at +0x1a4.
   The game turns them by the right stick in f_80649c10 (yaw, wrapped at 180) and f_8064b770 (pitch, within the limits),
   which f_80644c80 calls only while the stick is out of its dead zone (found with hardware write watchpoints on the two
   angles in Kokiri Forest). Yaw falls as the view turns right and pitch rises as it tilts down.

   The camera's state at +0x204 is 3 while it follows Link by itself, and then it eases the pitch back to its rest over a
   couple of seconds; the right stick makes it 4 (the player's), where a pitch stays where it was put. The mouse leaves the
   state as it is: written there from here the game puts it back and the angles with it the next frame. So a pitch the
   mouse chose eases back as one the game chose does, while yaw stays.

   The motion is added before the camera reads its input, so the game's own collision, lock-on and scripted cameras still
   follow. While the hook has run in the last 150 ms the mouse's motion is the camera's (game_mouse_camera gives 1: the
   right stick is left alone); otherwise (the pause menu, cutscenes with another camera, a build the patch did not find
   its place in) it is the right stick as before.

   The sensitivity is the mouse's (the menu's Mouse sensitivity, - and =): 0.1 degrees a count at 1. mouse_invert_y
   or the menu's Invert mouse vertical flips up and down. */
#include "hos.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "os.h"

int hos_mouse_take(int32_t *dx, int32_t *dy);                                   /* libs/src/host/media/host_MediaApi.cpp */
void hos_mouse_give_back(int32_t dx, int32_t dy);                               /* libs/src/host/media/host_MediaApi.cpp */
int hos_input_mouse_camera(int32_t *dx, int32_t *dy);                           /* ounce_PlayerInput.cpp: recorded, replayed */
extern double hos_mouse_sens;

/* the player camera, the fields used here (may_alias: the lifted code reaches them through other types, and the host's C
   is built with strict aliasing) */
typedef struct __attribute__((may_alias)) {
    uint8_t _0[0x178];
    float pitch_limit[2];   /* +0x178: {-85, 89} in the field */
    uint8_t _1[0x18c - 0x180];
    float pitch;            /* +0x18c: rises as the view tilts down */
    uint8_t _2[0x1a4 - 0x190];
    float yaw;              /* +0x1a4: falls as the view turns right */
    uint8_t _3[0x204 - 0x1a8];
    uint32_t state;         /* +0x204: 3 following Link, 4 turned by the player */
} OotPlayerCamera;
_Static_assert(offsetof(OotPlayerCamera, pitch_limit) == 0x178 && offsetof(OotPlayerCamera, pitch) == 0x18c &&
               offsetof(OotPlayerCamera, yaw) == 0x1a4 && offsetof(OotPlayerCamera, state) == 0x204, "camera");
#define LIVE_NS 150000000LL   /* (the hook ran this recently: the camera takes the mouse) */
#define DEG_PER_COUNT 0.1

static volatile int64_t last_hook_ns;
static volatile int64_t last_camera;
static volatile int64_t state_camera;   /* (the player camera last updated, native or not) */
static long long applied, cameras_seen;

/* mouse_camera set to native */
static int native_on(void) { return setting_int(SET_MOUSE_CAMERA) == 1; }

static int invert_y(void) { return setting_bool(SET_MOUSE_INVERT_Y); }

/* a camera's angles as the game keeps them: limits in order within +-90, angles finite */
static int looks_like_camera(const OotPlayerCamera *cam) {
    const float lo = cam->pitch_limit[0], hi = cam->pitch_limit[1], p = cam->pitch, y = cam->yaw;
    return isfinite(lo) && isfinite(hi) && lo < hi && lo >= -90.0f && hi <= 90.0f && isfinite(p) && isfinite(y) &&
           fabsf(y) <= 360.0f;
}

/* after f_80644c80's first instruction (x0: the player camera), on the game's thread */
PATCH_AT(0x80644c80, word(0xd503237f), after, none, hos_mouse_camera, as(x0, camera)) {   /* hint #27 (PACIBSP) */
    OotPlayerCamera *cam = camera ? (OotPlayerCamera *)A64_PTR(camera) : NULL;
    if (cam && looks_like_camera(cam)) os_atomic_store(&state_camera, (int64_t)camera);   /* (game_state_text) */
    if (!cam || !native_on() || !looks_like_camera(cam)) return;
    /* Only while it is the view: following Link (3) or turned by the player (4). Aiming the slingshot in first person
       leaves this camera updating with its state 0 while another one draws (traced at Hyrule Castle); shops are reported
       the same. In any other state the mouse is the right stick, which those views turn by (the hook counts as not
       run, so game_mouse_camera gives -1) */
    const uint32_t state = cam->state;
    if (state != 3 && state != 4) {
        /* (at once: the stick takes the next motion, not one burst once the 150 ms run out) */
        os_atomic_store(&last_hook_ns, 0);
        /* (each state seen leaving the mouse to the stick, once: what another view, Z-targeting, climbing or swimming,
           is, to add here if one of them should turn with the mouse) */
        static uint32_t said[8];
        static int nsaid;
        int seen = 0;
        for (int i = 0; i < nsaid; i++) seen |= said[i] == state;
        if (!seen && nsaid < 8) {
            said[nsaid++] = state;
            hos_log("mouse native: camera state %u: the mouse is the right stick", state);
        }
        return;
    }
    os_atomic_store(&last_hook_ns, hos_now_ns());
    if (os_atomic_xchg(&last_camera, (int64_t)camera) != (int64_t)camera && cameras_seen++ < 8)
        hos_log("mouse native: the player camera at %#llx turns with the mouse", (unsigned long long)camera);
    int32_t dx, dy;
    if (!hos_input_mouse_camera(&dx, &dy) || (!dx && !dy)) return;
    const double k = DEG_PER_COUNT * hos_mouse_sens;
    float y = cam->yaw - (float)(dx * k), p = cam->pitch + (float)((invert_y() ? -dy : dy) * k);
    const float lo = cam->pitch_limit[0], hi = cam->pitch_limit[1];
    while (y > 180.0f) y -= 360.0f;
    while (y < -180.0f) y += 360.0f;
    if (p < lo) p = lo;
    if (p > hi) p = hi;
    cam->yaw = y, cam->pitch = p;
    if ((++applied & 4095) == 1)
        hos_log("mouse native: %lld moves applied; pitch %.2f yaw %.2f", applied, p, y);
}

/* With each read of the controller (ounce_PlayerInput.cpp, the game's threads): 0 if the mouse is not captured, 1 if the camera takes
   its motion (hos_mouse_camera), -1 if no player camera runs now (the right stick takes it) */
int game_mouse_camera(void) {
    static int said;
    if (!said) said = 1, hos_log("mouse native: on (the menu's Mouse camera, or mouse_camera=native)");
    if (hos_now_ns() - os_atomic_load(&last_hook_ns) >= LIVE_NS) return -1;
    int32_t dx, dy;
    const int captured = hos_mouse_take(&dx, &dy);   /* (only to know the capture: the motion is the camera's) */
    if (dx || dy) hos_mouse_give_back(dx, dy);
    return captured ? 1 : 0;
}

/* (runtime/game_hooks.h) the game's state for an input recording's checks: the player camera's yaw and pitch, which the
   check compares, then after a '|' the sum of its other floats of a plausible size (its eye, target and the rest, which
   follow Link; a word of a guest address is no such float), reported only: one of them differed between two replays
   from their start; 0 before a player camera ran */
int game_state_text(char *out, size_t cap) {
    const uint64_t camera = (uint64_t)os_atomic_load(&state_camera);
    if (!camera || !hos_guest_range(camera, 0x300)) return 0;
    const OotPlayerCamera *cam = (const OotPlayerCamera *)A64_PTR(camera);
    const float *f = (const float *)cam;
    double sum = 0;
    for (int i = 0; i < 0x300 / 4; i++) {
        const float v = f[i], a = fabsf(v);
        if (isfinite(v) && a > 1e-3f && a < 1e5f) sum += v;
    }
    snprintf(out, cap, "camera yaw %.4f pitch %.4f | sum %.4f", (double)cam->yaw, (double)cam->pitch, sum);
    return 1;
}
