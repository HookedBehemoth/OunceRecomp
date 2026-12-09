/* nn::hid: one Pro Controller (FullKey style) on Npad No.1, from every SDL gamepad and the keyboard and mouse at
   once. Buttons map by position (the Xbox bottom face button is the Switch's bottom one, B).

   (runtime) What presses each button, on a gamepad and on the keyboard, is the player's: the pad_ and key_ settings
   (binds_load). The defaults:
   Keyboard (totk-pc-recomp's layout): WASD left stick, arrows or IJKL right stick (camera), Space X (jump), E A
   (action), Shift B (run/cancel), Q L (abilities), R R, Z ZL, X or F ZR (bow), Ctrl left-stick click (crouch), C
   right-stick click (first person), Tab or Enter Plus, M Minus (map), 1 2 3 4 d-pad left, up, right, down. Only
   while the game's window is in front.
   Mouse (after a click in the window, display.c; Esc releases): its motion is the right stick (mouse panning,
   mouse_stick), or with mouse_camera set to native turns the camera itself (mouse_native.c); left button Y (attack),
   right button ZL (shield, lock on). - and = change its sensitivity (x0.8 / x1.25, shown in the title bar, kept as
   mouse_sensitivity); mouse_invert_y flips up/down.

   Controllers count only while the game's window is in front, like the keyboard, unless pads_in_background is on: then a
   game streamed from a screen of its own, or left running behind another window, still follows the pad. The keyboard
   and mouse stay with the window in front either way.

   input.script (test runs): timed presses added to the input, "<seconds>:<button>[+<button>...][/<ms held>],..."
   with buttons A B X Y L R ZL ZR PLUS MINUS LS RS LEFT UP RIGHT DOWN and the stick directions LUP LDOWN LLEFT
   LRIGHT RUP RDOWN RLEFT RRIGHT; held 200 ms unless given. Example: "50:A,52:A,80:LUP/4000".

   Npad states share one layout (NpadCommonState): { s64 sampling; u64 buttons; s32 lx, ly; s32 rx, ry; u32 attributes;
   pad } = 0x28 bytes. */
#include "hos.h"
#include "game_hooks.h"
#include "hos_paths.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "os.h"
#include "hos_keys.h"
#include "hos_sdl.h"
#include "vk_api.h"   /* (the controls' names: HOS_SW_*, HOS_PAD_*) */
#include "hos_motion.h"

enum { B_A = 0, B_B, B_X, B_Y, B_LS, B_RS, B_L, B_R, B_ZL, B_ZR, B_PLUS, B_MINUS, B_LEFT, B_UP, B_RIGHT, B_DOWN };
#define STATE_SIZE 0x28
#define NPAD_NO1 0
#define STYLE_FULLKEY 1u
#define ATTR_CONNECTED 1u

static int64_t sampling;

static int key(int vk) { return hos_key_down(vk); }

int hos_mouse_take(int32_t *dx, int32_t *dy);   /* display.c */

/* The captured mouse's sensitivity (mouse_stick below), the mouse_sensitivity setting: - and = change it (x0.8, x1.25),
   kept in the options file */
double hos_mouse_sens = 0;   /* (display.c shows it in the title) */

static void mouse_sens_keys(void) {
    static int prev_minus, prev_plus;
    hos_mouse_sens = setting_float(SET_MOUSE_SENSITIVITY);
    const int minus = key(VK_OEM_MINUS) || key(VK_SUBTRACT), plus = key(VK_OEM_PLUS) || key(VK_ADD);
    if ((minus && !prev_minus) || (plus && !prev_plus)) {
        double v = hos_mouse_sens * (minus && !prev_minus ? 0.8 : 1.25);
        v = v < 0.1 ? 0.1 : v > 5 ? 5 : v;
        setting_write_float(SET_MOUSE_SENSITIVITY, v);
        hos_mouse_sens = v;
    }
    prev_minus = minus;
    prev_plus = plus;
}

/* The mouse as the right stick, "mouse panning" as MacNativeGames does it (games/totk/runtime/mouse_look.h,
   github.com/ly05010419/MacNativeGames, MIT; the idea is yuzu's): every movement adds to a held deflection, and a
   tick every 10 ms shows it to the game and then lets it decay. The camera keeps turning while the mouse moves and
   settles smoothly when it stops, whatever the mouse's report rate, the game's frame rate or how often it reads the
   pad (the old speed-per-8-ms stick jumped between reads). The decay grows with the deflection (1 - length^2 *
   decay), at least min_decay a tick; the held length is cut to 1.5 (past the stick's edge, so a steady turn is easy
   to hold) and shown at most 1. A movement that leaves less than 20% is lifted to 20%, past the game's dead zone.
   MacNativeGames' decay (18%, at least 6%) suits a trackpad: with a mouse the camera drifted on for 0.4 s after it
   stopped. Here 30%, at least 20%: it stops within ~0.1 s, and one
   raw count moves the stick by sensitivity * 0.03, so at 1 the deflection follows 100-700 counts/s (0.2 to ~0.9)
   and is full from ~1000. */
enum { MOUSE_TICK_NS = 10000000 };
static double look_x, look_y;   /* (the held deflection, stick units, y up) */

static void mouse_look_move(double dx, double dy) {
    const double k = hos_mouse_sens * 0.03;
    look_x += dx * k;
    look_y += dy * k;
    const double length = sqrt(look_x * look_x + look_y * look_y), least = 0.2;
    if (length > 0 && length < least) look_x *= least / length, look_y *= least / length;
}

static void mouse_look_tick(void) {
    static double decay_rate = -1, min_decay;
    if (decay_rate < 0) {
        decay_rate = 0.30;
        min_decay = 0.20;
    }
    double length = sqrt(look_x * look_x + look_y * look_y);
    if (length > 1.5) look_x *= 1.5 / length, look_y *= 1.5 / length, length = 1.5;
    const double c = length < 1 ? length : 1, decay = 1 - c * c * decay_rate, most = 1 - min_decay;
    const double keep = decay < most ? (decay > 0 ? decay : 0) : most;
    look_x *= keep;
    look_y *= keep;
    if (fabs(look_x) < 1e-6 && fabs(look_y) < 1e-6) look_x = look_y = 0;
}

/* While the ability wheel is open (L held, Q on the keyboard), the mouse points instead of panning (MacNativeGames
   2d0f0f0, MIT): the wheel picks the ability the right stick points at, and with panning the stick settled back to
   the centre as soon as the mouse stopped, taking the pick with it. The stick starts at the centre, stays where the
   mouse puts it (cut to length 1) and is centred again when L is let go, so the camera does not turn by itself after
   the wheel closes. */
static int invert;
static int mouse_stick(int32_t *rx, int32_t *ry, int pointing) {
    static int64_t next_tick;
    static int32_t shown[2];
    static int captured, was_pointing;
    mouse_sens_keys();
    invert = setting_bool(SET_MOUSE_INVERT_Y);
    const int64_t now = hos_now_ns();
    if (now >= next_tick) {
        int32_t dx, dy;
        captured = hos_mouse_take(&dx, &dy);
        if (pointing != was_pointing) look_x = look_y = 0, was_pointing = pointing;
        if (!captured) look_x = look_y = 0;
        else if (pointing) {
            const double k = hos_mouse_sens * 0.03;
            look_x += dx * k;
            look_y += (invert ? dy : -dy) * k;
            const double length = sqrt(look_x * look_x + look_y * look_y);
            if (length > 1) look_x /= length, look_y /= length;
        } else if (dx || dy) mouse_look_move(dx, invert ? dy : -dy);
        /* (the ticks since the last read: the first shows the deflection, the rest only decay it; at most 10, a
           read after a pause starts afresh) */
        const int64_t ticks = next_tick ? (now - next_tick) / MOUSE_TICK_NS + 1 : 1;
        double ox = look_x, oy = look_y;
        const double shown_length = sqrt(ox * ox + oy * oy);
        if (shown_length > 1) ox /= shown_length, oy /= shown_length;
        shown[0] = (int32_t)lround(ox * 32767);
        shown[1] = (int32_t)lround(oy * 32767);
        if (!pointing)
            for (int64_t i = 0; i < (ticks < 10 ? ticks : 10); i++) mouse_look_tick();
        next_tick = (next_tick && ticks <= 10 ? next_tick + ticks * MOUSE_TICK_NS : now + MOUSE_TICK_NS);
    }
    if (!captured) return 0;
    *rx = shown[0];
    *ry = shown[1];
    return 1;
}

/* A bound key is down: Enter held with Alt is no button (Alt+Enter is fullscreen, runtime/media/display_sdl.c). (the check input::alt_enter) */
static int kmap_down(int vk, int (*down)(int)) { return down(vk) && !(vk == VK_RETURN && down(VK_MENU)); }

static int game_in_front(void) {
    const int front = hos_window_focused() != 0;
    static int was_front = 1;
    if (front != was_front) {
        hos_log("hid: game window %s", front ? "in front" : "not in front");
        was_front = front;
    }
    return front;
}

/* input.script, and input.live=<file>: lines appended to that file while the game runs are presses in the
   script's syntax, their times counted from when the line is read ("0:LUP/2000,2:A"): a test can steer the game
   by looking at its screenshots. */
typedef struct { int64_t start_ms, end_ms; uint64_t buttons; int32_t stick[4]; int8_t gyro[2]; } Press;
#define MAX_PRESSES 1024
static Press presses[MAX_PRESSES];
static int npresses = -1;
static int64_t script_t0, script_end_ms;
static int script_frame_clock;
static int64_t script_frame0;
extern volatile int64_t hos_present_count;   /* native game presents, not generated frames or HID polls */
/* input.frame_clock: the existing script seconds/millisecond holds advance at 60 native frames per second;
   =game: by the game's own clock (game_hooks.h game_clock, in 1/60 s), so a press lands at the same moment of game
   time at any frame rate. Live-file polling and HID diagnostics keep their wall clocks. Default/0/empty retains
   wall-clock scripts. */
static double script_clock0;
static int64_t script_elapsed_ms(int64_t now) {
    if (!script_frame_clock) return (now - script_t0) / 1000000;
    if (script_frame_clock == 2) return (int64_t)((game_clock() - script_clock0) * 1000.0 / 60.0);
    const int64_t frames = os_atomic_load(&hos_present_count) - script_frame0;
    return frames * 1000 / 60;
}

static int parse_presses(const char *s, int64_t base_ms, int live);

static void parse_script(void) {
    {   /* start SDL's controller thread now: pads are open by the time the game window comes to the front */
        int hos_sdl_pads(uint64_t *buttons, int32_t stick[4]);
        uint64_t b = 0;
        int32_t st[4] = {0};
        hos_sdl_pads(&b, st);
    }
    npresses = 0;
    script_t0 = hos_now_ns();
    {
        script_frame_clock = (int)setting_int(SET_INPUT_FRAME_CLOCK);   /* (0 off, 1 presents, 2 the game clock) */
        if (script_frame_clock) script_frame0 = os_atomic_load(&hos_present_count), script_clock0 = game_clock();
    }
    parse_presses(setting_str(SET_INPUT_SCRIPT), 0, 0);
    if (npresses)
        hos_log("hid: input script of %d presses (last at %.0f s; the player's devices count too)", npresses,
                script_end_ms / 1000.0);
}

static void live_input(void) {
    static const char *path;
    static int64_t next_check, offset;
    static int looked;
    if (!looked) { looked = 1; path = *setting_str(SET_INPUT_LIVE) ? setting_str(SET_INPUT_LIVE) : NULL; }
    if (!path) return;
    const int64_t now = hos_now_ns();
    if (now < next_check) return;
    next_check = now + 30000000;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    if (fseek(f, (long)offset, SEEK_SET) == 0) {
        char line[4096];
        while (fgets(line, sizeof line, f)) {
            const size_t n = strlen(line);
            if (!n || line[n - 1] != '\n') break;   /* a line still being written: read it next time */
            offset += (int64_t)n;
            const int64_t at = script_elapsed_ms(now);
            if (line[0] == '!') {   /* commands: !synclog */
                extern volatile int hos_nvn_sync_log_on;   /* nvn_native.c: "!synclog" */
                if (!strncmp(line, "!synclog", 8)) hos_nvn_sync_log_on = 1;
                hos_log("hid: live command at %.1f s: %.*s", at / 1000.0, (int)(n > 1 ? n - 1 : 0), line);
                continue;
            }
            const int got = parse_presses(line, at, 1);
            hos_log("hid: live input at %.1f s: %d presses (%.*s)", at / 1000.0, got, (int)(n > 1 ? n - 1 : 0), line);
        }
    }
    fclose(f);
}

/* the script's names: buttons (their bit), sticks pushed to an edge (b -1: the axis and its direction) and the
   synthetic gyroscope (b -2) */
static const struct { const char *name; int b; int axis; int dir; } names[] = {
    {"A", B_A}, {"B", B_B}, {"X", B_X}, {"Y", B_Y}, {"LS", B_LS}, {"RS", B_RS}, {"L", B_L}, {"R", B_R},
    {"ZL", B_ZL}, {"ZR", B_ZR}, {"PLUS", B_PLUS}, {"MINUS", B_MINUS}, {"LEFT", B_LEFT}, {"UP", B_UP},
    {"RIGHT", B_RIGHT}, {"DOWN", B_DOWN}, {"LUP", -1, 1, 1}, {"LDOWN", -1, 1, -1}, {"LLEFT", -1, 0, -1},
    {"LRIGHT", -1, 0, 1}, {"RUP", -1, 3, 1}, {"RDOWN", -1, 3, -1}, {"RLEFT", -1, 2, -1}, {"RRIGHT", -1, 2, 1},
    /* (a pad's gyroscope turned, synthetic_motion below: about the up axis, and tilted) */
    {"GYL", -2, 0, 1}, {"GYR", -2, 0, -1}, {"GYU", -2, 1, 1}, {"GYD", -2, 1, -1}};

/* a button's bit by its name (the first n characters of name), -1 for none (also a scenario's, scenario.c) */
int hos_hid_button(const char *name, size_t n) {
    for (unsigned i = 0; i < sizeof names / sizeof *names; i++)
        if (names[i].b >= 0 && strlen(names[i].name) == n && !strncmp(name, names[i].name, n)) return names[i].b;
    return -1;
}

static int parse_presses(const char *s, int64_t base_ms, int live) {
    int got = 0;
    const int64_t now_ms = script_elapsed_ms(hos_now_ns());
    while (s && *s) {
        while (*s == ' ' || *s == '\t') s++;
        Press p;
        memset(&p, 0, sizeof p);
        char *end;
        double t = strtod(s, &end);
        if (end == s || *end != ':') break;
        s = end + 1;
        int64_t hold = 200;
        for (;;) {
            size_t n = strcspn(s, "+/,\r\n");
            for (unsigned i = 0; i < sizeof names / sizeof *names; i++)
                if (strlen(names[i].name) == n && !strncmp(s, names[i].name, n)) {
                    if (names[i].b >= 0) p.buttons |= 1ULL << names[i].b;
                    else if (names[i].b == -2) p.gyro[names[i].axis] = (int8_t)names[i].dir;
                    else p.stick[names[i].axis] = names[i].dir * 32767;
                }
            s += n;
            if (*s != '+') break;
            s++;
        }
        if (*s == '/') hold = strtol(s + 1, (char **)&s, 10);
        p.start_ms = base_ms + (int64_t)(t * 1000);
        p.end_ms = p.start_ms + hold;
        int slot = npresses < MAX_PRESSES ? npresses : -1;
        if (slot < 0)   /* full: reuse a press that is over */
            for (int i = 0; i < MAX_PRESSES && slot < 0; i++)
                if (presses[i].end_ms < now_ms) slot = i;
        if (slot < 0) break;
        if (!live && p.end_ms > script_end_ms) script_end_ms = p.end_ms;
        presses[slot] = p;
        if (slot == npresses) npresses++;
        got++;
        if (*s == ',') s++;
    }
    return got;
}

static int scenario_running;   /* (a scenario drives the game: the player's devices count for nothing) */
static void scripted_input(uint64_t *buttons, int32_t stick[4]) {
    if (npresses < 0) parse_script();
    scenario_running = hos_scenario_input(buttons, stick);
    live_input();
    const int64_t ms = script_elapsed_ms(hos_now_ns());
    for (int i = 0; i < npresses; i++)
        if (ms >= presses[i].start_ms && ms < presses[i].end_ms) {
            *buttons |= presses[i].buttons;
            for (int k = 0; k < 4; k++)
                if (presses[i].stick[k]) stick[k] = presses[i].stick[k];
        }
}

/* the gyroscope's turn the script asks for now, in half turns a second (GYL/GYR about the up axis, GYU/GYD tilted); 0
   when no such press is held */
static int scripted_gyro(float rate[2]) {
    if (npresses < 0) parse_script();
    const int64_t ms = script_elapsed_ms(hos_now_ns());
    int on = 0;
    rate[0] = rate[1] = 0;
    for (int i = 0; i < npresses; i++)
        if ((presses[i].gyro[0] || presses[i].gyro[1]) && ms >= presses[i].start_ms && ms < presses[i].end_ms) {
            for (int k = 0; k < 2; k++)
                if (presses[i].gyro[k]) rate[k] = 0.5f * presses[i].gyro[k];
            on = 1;
        }
    return on;
}

static void stick_max(int32_t stick[4], const int32_t v[4]) {
    for (int i = 0; i < 4; i++)
        if ((v[i] < 0 ? -v[i] : v[i]) > (stick[i] < 0 ? -stick[i] : stick[i])) stick[i] = v[i];
}

/* ---- (runtime) the controls: the gamepad input (by position) and the keys that press each Switch button, the pad_<button>
   and key_<button> settings (renderer/api/settings.h; key codes are Windows', 0 none). Read once, at the first use; what
   is not set keeps its default. Keys only, after the Switch's buttons (HOS_KEY_*): the left stick's and the camera's
   directions. A key can be a mouse button (1 2 4 5 6: left, right, middle, 4, 5), which counts only while the mouse is
   captured ---- */
_Static_assert(SET_PAD_DOWN - SET_PAD_A + 1 == HOS_SW_N && SET_KEY_CAM_RIGHT - SET_KEY_A + 1 == HOS_KEY_N, "the controls' settings");
static const signed char pad_default[HOS_SW_N] = {
    HOS_PAD_EAST, HOS_PAD_SOUTH, HOS_PAD_NORTH, HOS_PAD_WEST, HOS_PAD_LSTICK, HOS_PAD_RSTICK, HOS_PAD_LSHOULDER,
    HOS_PAD_RSHOULDER, HOS_PAD_LTRIGGER, HOS_PAD_RTRIGGER, HOS_PAD_START, HOS_PAD_BACK, HOS_PAD_LEFT, HOS_PAD_UP,
    HOS_PAD_RIGHT, HOS_PAD_DOWN};
/* (the keys of totk-pc-recomp's docs/controls.md, github.com/valentderah/totk-pc-recomp, MIT; plus Enter for Plus; the
   mouse's left button Y, attack, and right button ZL, shield and lock-on, as before; WASD the left stick, the arrows or
   IJKL the camera) */
static const unsigned char key_default[HOS_KEY_N][2] = {
    {'E'}, {VK_SHIFT}, {VK_SPACE}, {VK_LBUTTON}, {VK_CONTROL}, {'C'}, {'Q'}, {'R'}, {'Z', VK_RBUTTON}, {'X', 'F'},
    {VK_TAB, VK_RETURN}, {'M'}, {'1'}, {'2'}, {'3'}, {'4'}, {'W'}, {'S'}, {'A'}, {'D'}, {VK_UP, 'I'}, {VK_DOWN, 'K'},
    {VK_LEFT, 'J'}, {VK_RIGHT, 'L'}};
static volatile int32_t pad_bind[HOS_SW_N], key_bind[HOS_KEY_N][2];   /* (the menu changes them as the game reads them) */

static void binds_default(void) {
    for (int i = 0; i < HOS_KEY_N; i++) {
        if (i < HOS_SW_N) os_atomic_xchg(&pad_bind[i], pad_default[i]);
        for (int k = 0; k < 2; k++) os_atomic_xchg(&key_bind[i][k], key_default[i][k]);
    }
}

static void binds_read(void *arg) {
    (void)arg;
    binds_default();
    int changed = 0;
    for (int i = 0; i < HOS_KEY_N; i++) {
        if (i < HOS_SW_N && setting_int((setting_id)(SET_PAD_A + i)) != -2) {
            const int v = (int)setting_int((setting_id)(SET_PAD_A + i));
            pad_bind[i] = v >= 0 && v < HOS_PAD_N ? v : -1;
            changed++;
        }
        const char *k = setting_str((setting_id)(SET_KEY_A + i));
        if (*k) {
            const char *comma = strchr(k, ',');
            const int a = atoi(k), b = comma ? atoi(comma + 1) : 0;
            key_bind[i][0] = a > 0 && a < 256 ? a : 0;
            key_bind[i][1] = b > 0 && b < 256 ? b : 0;
            changed++;
        }
    }
    if (changed) hos_log("hid: %d controls from the options file", changed);
}
static void binds_load(void) {
    static os_once once = OS_ONCE_INIT;
    os_once_run(&once, binds_read, NULL);
}
int hos_binding(int set, int button, int slot) {
    binds_load();
    if (button < 0 || button >= (set == HOS_BIND_PAD ? HOS_SW_N : HOS_KEY_N) || slot < 0 || slot > 1)
        return set == HOS_BIND_PAD ? -1 : 0;
    return set == HOS_BIND_PAD ? (slot ? -1 : (int)pad_bind[button]) : (int)key_bind[button][slot];
}
/* A gamepad input moved to another button gives that one this button's old input (one button an input, none left
   without); a key moved to it is taken from the others */
void hos_bind(int set, int button, int slot, int code) {
    binds_load();
    if (button < 0) {
        binds_default();
        return;
    }
    if (button >= (set == HOS_BIND_PAD ? HOS_SW_N : HOS_KEY_N) || slot < 0 || slot > 1) return;
    if (set == HOS_BIND_PAD) {
        if (slot || code < -1 || code >= HOS_PAD_N) return;
        const int32_t old = pad_bind[button];
        for (int i = 0; i < HOS_SW_N; i++)
            if (i != button && code >= 0 && pad_bind[i] == code) os_atomic_xchg(&pad_bind[i], old);
        os_atomic_store(&pad_bind[button], code);
    } else {
        if (code < 0 || code > 255) return;
        for (int i = 0; i < HOS_KEY_N; i++)
            for (int k = 0; k < 2; k++)
                if (code && key_bind[i][k] == code) os_atomic_xchg(&key_bind[i][k], 0);
        os_atomic_store(&key_bind[button][slot], code);
    }
}

static volatile int32_t pad_raw_now;   /* the gamepads' inputs at the last read, 1 << HOS_PAD_* */
uint32_t hos_pad_raw(void) { return (uint32_t)pad_raw_now; }

/* A stick axis cut at the dead zone (pad_sdl.c): zone 0 is 7849 (~24%, XInput's own), 1 to 5 5%, 10%, 15%, 20%, 30%.
   Per axis: the game's own dead zone still follows */
int32_t hos_stick_axis(int16_t v, int zone) {
    static const int32_t cut[6] = {7849, 1638, 3277, 4915, 6553, 9830};
    const int32_t a = v < -32767 ? -32767 : v, t = cut[(unsigned)zone < 6 ? zone : 0];
    return (a > t || a < -t) ? a : 0;
}

static void pads_read(uint64_t *buttons, int32_t stick[4]) {
    static int64_t next_read;
    static uint64_t cached_buttons;
    static int32_t cached_stick[4];
    const int64_t now = hos_now_ns();
    if (now < next_read) {
        *buttons |= cached_buttons;
        stick_max(stick, cached_stick);
        return;
    }
    next_read = now + 2000000;
    uint64_t raw = 0;   /* (by position: 1 << HOS_PAD_*) */
    int32_t s[4] = {0};
    {   /* every controller SDL knows (DualSense, DualShock 4, Switch Pro, ...: hos/pad_sdl.c) */
        int hos_sdl_pads(uint64_t *buttons, int32_t stick[4]);
        static int was;
        const int n = hos_sdl_pads(&raw, s);
        if (n != was) hos_log("hid: %d controller%s through SDL", n, n == 1 ? "" : "s");
        was = n;
    }
    os_atomic_store(&pad_raw_now, (int32_t)raw);
    /* Back and Start together open the Insert menu (gpu/legacy/vk/vk_menu.cpp, for pads whose Home button the system
       keeps): they reach the game only one at a time */
    const uint64_t chord = 1ULL << HOS_PAD_BACK | 1ULL << HOS_PAD_START;
    if ((raw & chord) == chord) raw &= ~chord;
    binds_load();
    uint64_t b = 0;
    for (int i = 0; i < HOS_SW_N; i++)
        if (pad_bind[i] >= 0 && (raw >> pad_bind[i] & 1)) b |= 1ULL << i;
    cached_buttons = b;
    memcpy(cached_stick, s, sizeof s);
    *buttons |= b;
    stick_max(stick, s);
}

#ifndef VK_XBUTTON1
#define VK_XBUTTON1 0x05
#define VK_XBUTTON2 0x06
#endif
/* A mouse button counts only while the mouse is captured, and one held when the capture began only after it was let go
   (the click that captures never reaches the game) */
static int mouse_vk_slot(int vk) {
    return vk == VK_LBUTTON ? 0 : vk == VK_RBUTTON ? 1 : vk == VK_MBUTTON ? 2 : vk == VK_XBUTTON1 ? 3 : vk == VK_XBUTTON2 ? 4 : -1;
}
static int mouse_armed[5];
static void mouse_buttons_arm(int captured) {   /* (once a read) */
    static const int vks[5] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
    for (int i = 0; i < 5; i++) mouse_armed[i] = captured && (mouse_armed[i] || !key(vks[i]));
}
/* whether a control's key is down: a key always (kmap_down: not Enter with Alt), a mouse button only with mouse (captured
   and armed) */
static int bound_down(int i, int mouse) {
    for (int k = 0; k < 2; k++) {
        const int vk = (int)key_bind[i][k];
        if (vk <= 0) continue;
        const int m = mouse_vk_slot(vk);
        if (m >= 0 ? mouse && mouse_armed[m] && key(vk) : kmap_down(key_bind[i][k], key)) return 1;
    }
    return 0;
}

static void read_input(uint64_t *buttons, int32_t stick[4]) {
    *buttons = 0;
    memset(stick, 0, 4 * sizeof *stick);
    scripted_input(buttons, stick);
    /* A scripted run (a test) takes no input from the player's devices until 5 s after its last press (a variable
       left set in a shell no longer leaves the game without controls), and otherwise the pads count only
       while the game's window is in front, like the keyboard: the pads are read whatever window is in front (pad_sdl.c), so a test
       run in the background used to follow the player's pad (and pressed things in its own menus). */
    /* (runtime) The player's devices count during a script too (the user plays along in test runs, 2026-11-05):
       the presses add to theirs. input.exclusive: the script alone until 5 s after its last press, as before */
    static int exclusive = -1;
    if (exclusive < 0) exclusive = setting_bool(SET_INPUT_EXCLUSIVE);
    if (scenario_running || (exclusive && npresses > 0 && script_elapsed_ms(hos_now_ns()) < script_end_ms + 5000))
        return;
    /* (runtime, issue 389) A scripted press (input.script, input.live) is the test's own, not the
       player's: it counts with the game's window behind another one, so a test run can drive the game on one
       monitor while the player works in the front window. pads_in_background still decides the pads. */
    static int scripted_background = -1;
    if (scripted_background < 0) {
        scripted_background = setting_bool(SET_INPUT_SCRIPT_BACKGROUND);
        if (scripted_background) hos_log("hid: scripted input runs with the game in the background (input.script_background)");
    }
    if (!game_in_front() && !scripted_background) {   /* (the pads alone, when the player asked for them behind other windows) */
        if (setting_bool(SET_PADS_IN_BACKGROUND)) pads_read(buttons, stick);
        return;
    }
    {
        uint64_t pb = 0;
        int32_t ps[4] = {0};
        pads_read(&pb, ps);
        *buttons |= pb;
        stick_max(stick, ps);
    }
    binds_load();   /* (the keys: key_default's, or ounce_options.ini's; the mouse's buttons once its capture is known) */
    for (int i = 0; i < HOS_SW_N; i++)
        if (bound_down(i, 0)) *buttons |= 1ULL << i;
    int32_t mouse[4] = {0};
    /* the mouse's motion: the camera itself (mouse_native.c) with the menu's Mouse camera on Native, else the right
       stick; also the stick while the player camera does not run (the pause menu, other cameras: mouse_native.c) */
    const int native = setting_int(SET_MOUSE_CAMERA) == 1;
    int captured = 0, as_stick = !native;
    if (native) {
        mouse_sens_keys();
        captured = game_mouse_camera();
        if (captured < 0) captured = 0, as_stick = 1;
    }
    if (as_stick) {
        captured = mouse_stick(&mouse[2], &mouse[3], (int)(*buttons >> B_L & 1));
        if (captured) stick_max(stick, mouse);
    }
    mouse_buttons_arm(captured);
    if (captured)
        for (int i = 0; i < HOS_SW_N; i++)
            if (bound_down(i, 1)) *buttons |= 1ULL << i;
    /* (the left stick's and the camera's keys: WASD and the arrows or IJKL by default) */
    const int cx = bound_down(HOS_KEY_CAM_RIGHT, captured) - bound_down(HOS_KEY_CAM_LEFT, captured),
              cy = bound_down(HOS_KEY_CAM_UP, captured) - bound_down(HOS_KEY_CAM_DOWN, captured);
    const int32_t keys[4] = {(bound_down(HOS_KEY_MOVE_RIGHT, captured) - bound_down(HOS_KEY_MOVE_LEFT, captured)) * 32767,
                             (bound_down(HOS_KEY_MOVE_UP, captured) - bound_down(HOS_KEY_MOVE_DOWN, captured)) * 32767,
                             cx * 32767, cy * 32767};
    stick_max(stick, keys);
}

/* ---- input.record and input.replay.
   input.record=<dir>: everything the game is given that a player decides goes to <dir>/input.rec, a line each, flushed
   (a kill loses nothing); hos_main.c copies the saves (save/, temp/, cache/) to <dir>/user before the game starts.
   Format 3:
   - '#' lines are notes. The first, "# ounce input record 3 build=<version> <key>=<value> ...", names the settings the
     session ran with: every setting the options file or --set gave but a run's own (input.*, shots, shot_every,
     headless, audio, present_trace, bench, debug.dump*, debug.resize), window_size (the window's size at the start,
     which the game's frame follows) and input.fixed_step (the frame rate cap). ounce run --replay passes them as --set.
   Every read is keyed by the game frame it is in (rec_frame: the game's clock moved), and each kind gives the game one
   state a frame, latched at its first read in the frame.
   - The pad state of each game frame (read_input's for pad No.1: pads, keys and mouse after their mapping, and any
     script), when it changes, once a second and when a load begins or ends: <frame> <present> <ms> <buttons hex> <lx>
     <ly> <rx> <ry> <play> <loading>: the frame's number (1 the first), native presents so far, ms since the first,
     the frames so far not in a load (game_loading), 1 in a load.
   - "m <play> <k> <loading> <n> <newest>": the frame <play>'s six-axis readings (GetSixAxisSensorStates; k 0): n live
     readings, the newest numbered <newest> (n 0: a pad lying still, as with no gyroscope); "M <number> <dt ns> <18
     floats' bits, hex>" defines each reading the first time it is handed out (acceleration, angular velocity, angle,
     direction).
   - "c <play> <k> <dx> <dy>": the mouse's motion the k-th native mouse camera update of frame <play> took
     (mouse_camera=native; as the right stick the mouse is in the pad lines).
   - "r <present> <w> <h>": the window's new size, the game's frame's; a replay resizes at that present (debug.resize).
   - "p <play> <text>": every 60 frames not in a load, the game's state (game_state_text); a replay compares its own.
   While recording or replaying the game time steps a fixed 1/<cap> s a frame (input.fixed_step), slower frames slowing
   the game: the real-time step follows the clock, which no replay can match. Frames in a load do not count, as a load
   takes another number of frames each run.
   input.replay=<file>: the file's states instead of the devices'. Format 3 by the frames not in a load (a line holds
   until the next; in a load the controls are let go and the gyroscope lies still), its six-axis and mouse camera reads
   by their frame; format 2 (pad lines only) by the read's number, or input.replay_key=present or ms. After the last
   line the devices count again. */
enum { REC_VERSION = 3 };
typedef struct { int64_t key[4]; uint64_t buttons; int32_t stick[4]; } RecLine;   /* key: read, present, ms, play */
typedef struct { int64_t play, newest; int k, n, last; } RecSix;   /* last: the readings defined up to it */
typedef struct { int64_t play; int k; int32_t dx, dy; } RecMouse;
typedef struct { int64_t play; char text[192]; } RecState;

static os_mutex rec_lock = OS_MUTEX_INIT;
static FILE *rec_file;
static int rec_looked;
static int64_t rec_reads, rec_play, rec_t0;   /* (the pad reads, those not in a load; under rec_lock) */
static int rec_loading, rec_six_k, rec_mouse_k;
static int64_t rec_sample_n = -1;   /* (the newest reading written) */
static struct {
    int on, version, k;   /* on: 1 replaying, 2 over or none; k: what format 2 is matched by */
    RecLine *lines;
    int n, at;
    RecSix *six;
    int nsix, six_at;
    HosMotionSample *samples;
    int nsamples;
    RecMouse *mouse;
    int nmouse, mouse_at;
    RecState *states;
    int nstates, state_at;
    long long checked, differ;
} rp;

int hos_boot_window_w, hos_boot_window_h;   /* (hos_main.c: the frame's size at the start) */
/* the frames a second of game time a frame takes, 0 the clock's step (frame_rate.c): input.fixed_step, or while recording
   the frame rate cap at the start */
int hos_input_fixed_step(void) {
    static int rate = -1;
    if (rate < 0) {
        int hos_fps_max(void);   /* (nn_vi.c) */
        rate = (int)setting_int(SET_INPUT_FIXED_STEP);
        if (!rate && *setting_str(SET_INPUT_RECORD)) rate = hos_fps_max();
        if (rate) hos_log("hid: game time steps 1/%d s a frame (input.fixed_step: an input recording or its replay)", rate);
    }
    return rate;
}

/* a setting given to the run that a replay is to have too */
static int rec_setting_kept(const char *key) {
    static const char *const own[] = {"shots", "shot_every", "headless", "audio", "present_trace", "bench", "debug.dump",
                                      "debug.dumpdir", "debug.dumpw", "debug.dumpraw", "debug.resize"};
    if (!strncmp(key, "input.", 6)) return 0;
    for (unsigned i = 0; i < sizeof own / sizeof *own; i++)
        if (!strcmp(key, own[i])) return 0;
    return 1;
}

static void rec_open(void) {   /* (rec_lock held) */
    if (rec_looked) return;
    rec_looked = 1;
    const char *dir = setting_str(SET_INPUT_RECORD);
    if (!*dir) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/input.rec", dir);
    if (!(rec_file = fopen(path, "w"))) { hos_log("hid: cannot write %s", path); return; }
    const char *hos_version(void);
    fprintf(rec_file, "# ounce input record %d build=%s", REC_VERSION, hos_version());
    for (int i = 0; i < SET_COUNT; i++) {
        const char *key = setting_key((setting_id)i);
        char v[512];
        if (!setting_given((setting_id)i) || !rec_setting_kept(key)) continue;
        setting_text((setting_id)i, v, sizeof v);
        if (!*v || strpbrk(v, " \t\r\n")) {
            hos_log("hid: recording: %s = \"%s\" is not kept in the recording's settings (empty or with a space)", key, v);
            continue;
        }
        fprintf(rec_file, " %s=%s", key, v);
    }
    if (!setting_given(SET_WINDOW_SIZE) && hos_boot_window_w > 0) fprintf(rec_file, " window_size=%dx%d", hos_boot_window_w, hos_boot_window_h);
    {   /* (frame_rate=vsync paces to the display: a replay without a window to the same rate) */
        int hos_display_refresh_mhz(void);
        const int hz = (hos_display_refresh_mhz() + 500) / 1000;
        if (!setting_given(SET_DISPLAY_HZ) && hz > 0) fprintf(rec_file, " display_hz=%d", hz);
    }
    fprintf(rec_file, " input.fixed_step=%d\n# frame present ms buttons lx ly rx ry play loading\n", hos_input_fixed_step());
    fflush(rec_file);
    hos_log("hid: recording input (format %d: pads, six-axis, mouse camera, window sizes; game time 1/60 s a frame) to %s",
            REC_VERSION, path);
}

static void *grow(void *p, int n, int *cap, size_t size) {
    if (n < *cap) return p;
    *cap = *cap ? *cap * 2 : 1024;
    void *q = realloc(p, (size_t)*cap * size);
    if (!q) hos_fatal(NULL, "hid: replay: out of memory");
    return q;
}

static void replay_load(void) {
    rp.on = 2;
    const char *path = setting_str(SET_INPUT_REPLAY);
    if (!*path) return;
    rp.k = (int)setting_int(SET_INPUT_REPLAY_KEY);   /* (format 2: 0 the read, 1 the present, 2 the time) */
    FILE *f = fopen(path, "r");
    if (!f) { hos_log("hid: replay: cannot read %s", path); return; }
    char line[1024];
    int cap = 0, cap6 = 0, capm = 0, caps = 0, capp = 0;
    rp.version = 2;
    for (int first = 1; fgets(line, sizeof line, f); first = 0) {
        if (first && sscanf(line, "# ounce input record %d", &rp.version) == 1) {
            if (rp.version > REC_VERSION)
                hos_fatal(NULL, "hid: replay: %s is format %d, this build reads up to %d", path, rp.version, REC_VERSION);
            continue;
        }
        long long a, b, c, d;
        int k, n, l;
        if (line[0] == '#') continue;
        if (line[0] == 'm' && sscanf(line, "m %lld %d %d %d %lld", &a, &k, &l, &n, &b) == 5) {
            if (l) continue;   /* (in a load the gyroscope lies still) */
            rp.six = grow(rp.six, rp.nsix, &cap6, sizeof *rp.six);
            rp.six[rp.nsix++] = (RecSix){a, b, k, n, rp.nsamples - 1};
        } else if (line[0] == 'M') {
            HosMotionSample s;
            char *p = line + 1;
            s.n = strtoll(p, &p, 10), s.dt_ns = strtoll(p, &p, 10);
            uint32_t w[18];
            int got = 0;
            for (; got < 18; got++) {
                char *e;
                w[got] = (uint32_t)strtoul(p, &e, 16);
                if (e == p) break;
                p = e;
            }
            if (got != 18) continue;
            memcpy(s.st.accel, w, 12), memcpy(s.st.gyro, w + 3, 12), memcpy(s.st.rotation, w + 6, 12), memcpy(s.st.direction, w + 9, 36);
            rp.samples = grow(rp.samples, rp.nsamples, &caps, sizeof *rp.samples);
            rp.samples[rp.nsamples++] = s;
        } else if (line[0] == 'c' && sscanf(line, "c %lld %d %lld %lld", &a, &k, &b, &c) == 4) {
            rp.mouse = grow(rp.mouse, rp.nmouse, &capm, sizeof *rp.mouse);
            rp.mouse[rp.nmouse++] = (RecMouse){a, k, (int32_t)b, (int32_t)c};
        } else if (line[0] == 'p' && sscanf(line, "p %lld %n", &a, &n) == 1) {
            RecState s = {a, ""};
            snprintf(s.text, sizeof s.text, "%s", line + n);
            s.text[strcspn(s.text, "\r\n")] = 0;
            rp.states = grow(rp.states, rp.nstates, &capp, sizeof *rp.states);
            rp.states[rp.nstates++] = s;
        } else if (line[0] >= '0' && line[0] <= '9') {
            RecLine r;
            unsigned long long bt;
            long long play = 0;
            int loading = 0;
            const int got = sscanf(line, "%lld %lld %lld %llx %d %d %d %d %lld %d", &a, &b, &c, &bt, &r.stick[0], &r.stick[1],
                                   &r.stick[2], &r.stick[3], &play, &loading);
            if (got < 8 || (rp.version >= 3 && got != 10)) continue;
            if (rp.version >= 3 && loading) continue;   /* (in a load the controls are let go) */
            r.key[0] = a, r.key[1] = b, r.key[2] = c, r.key[3] = play, r.buttons = bt;
            rp.lines = grow(rp.lines, rp.n, &cap, sizeof *rp.lines);
            rp.lines[rp.n++] = r;
        }
        (void)d;
    }
    fclose(f);
    static const char *const names[] = {"read", "present", "ms"};
    if (rp.version >= 3)
        hos_log("hid: replaying %s (format %d): %d pad states by the reads not in a load, %d six-axis reads (%d readings), "
                "%d mouse camera moves, %d state checks", path, rp.version, rp.n, rp.nsix, rp.nsamples, rp.nmouse, rp.nstates);
    else
        hos_log("hid: replaying %d states from %s (format %d: pads only) by %s number", rp.n, path, rp.version, names[rp.k]);
    rp.at = rp.six_at = rp.mouse_at = rp.state_at = 0;
    rp.at = -1;
    rp.on = rp.n ? 1 : 2;
}

/* 1 while the replay gives the pad's state (rec_lock held) */
static int input_replay(const int64_t key[4], int loading, uint64_t *buttons, int32_t stick[4]) {
    if (!rp.on) replay_load();
    if (rp.on != 1) return 0;
    const int k = rp.version >= 3 ? 3 : rp.k;
    if (rp.version >= 3 && loading) {
        *buttons = 0;
        memset(stick, 0, 4 * sizeof *stick);
        return 1;
    }
    while (rp.at + 1 < rp.n && rp.lines[rp.at + 1].key[k] <= key[k]) rp.at++;
    if (rp.at == rp.n - 1 && key[k] > rp.lines[rp.at].key[k]) {
        hos_log("hid: replay over at read %lld (%lld not in a load), present %lld, %.1f s (%d states; the file's last at read "
                "%lld, present %lld); state checks: %lld, %lld of them differ", (long long)key[0], (long long)key[3],
                (long long)key[1], key[2] / 1000.0, rp.n, (long long)rp.lines[rp.at].key[0], (long long)rp.lines[rp.at].key[1],
                rp.checked, rp.differ);
        rp.on = 2;
        return 0;
    }
    *buttons = rp.at < 0 ? 0 : rp.lines[rp.at].buttons;
    for (int i = 0; i < 4; i++) stick[i] = rp.at < 0 ? 0 : rp.lines[rp.at].stick[i];
    return 1;
}

static void input_record(const int64_t key[4], int loading, uint64_t buttons, const int32_t stick[4]) {
    static uint64_t last_buttons;
    static int32_t last_stick[4];
    static int64_t last_ms = -1000000;   /* (the first read is written) */
    static int last_loading = -1;
    rec_open();
    if (!rec_file || (buttons == last_buttons && !memcmp(stick, last_stick, sizeof last_stick) && key[2] - last_ms < 1000 &&
                      loading == last_loading))
        return;
    fprintf(rec_file, "%lld %lld %lld %llx %d %d %d %d %lld %d\n", (long long)key[0], (long long)key[1], (long long)key[2],
            (unsigned long long)buttons, (int)stick[0], (int)stick[1], (int)stick[2], (int)stick[3], (long long)key[3], loading);
    fflush(rec_file);
    last_buttons = buttons, memcpy(last_stick, stick, sizeof last_stick), last_ms = key[2], last_loading = loading;
}

/* every 60 reads not in a load: the game's state, written or compared with the recording's (rec_lock held) */
static void state_check(int64_t play) {
    if (play % 60) return;
    char text[192];
    if (!game_state_text(text, sizeof text)) return;
    if (rec_file) fprintf(rec_file, "p %lld %s\n", (long long)play, text), fflush(rec_file);
    if (rp.on != 1 || rp.version < 3) return;
    while (rp.state_at < rp.nstates && rp.states[rp.state_at].play < play) rp.state_at++;
    if (rp.state_at == rp.nstates || rp.states[rp.state_at].play != play) return;
    rp.checked++;
    /* (the part before a '|' must match; what follows is reported, not counted: a value seen to differ between runs
       of one build) */
    const char *rec = rp.states[rp.state_at].text, *bar = strchr(text, '|');
    const size_t n = bar ? (size_t)(bar - text) : strlen(text) + 1;
    if (strncmp(rec, text, n)) {
        if (rp.differ++ < 10)
            hos_log("hid: replay check at read %lld: DIFFERS: recorded \"%s\", now \"%s\"", (long long)play, rp.states[rp.state_at].text, text);
    }
    if (!(rp.checked % 10))
        hos_log("hid: replay check at read %lld: %lld of %lld states as recorded", (long long)play, rp.checked - rp.differ, rp.checked);
}

/* (rec_lock held) The game frame an input read is in: a new one when the game's clock moved since the last read
   (game_clock; at each read while it is not known). The game reads its inputs on several job threads, two pad reads
   and three six-axis reads a frame in no fixed order, so a recording and its replay give the game one state a frame,
   latched at the frame's first read of each kind: the order of the reads within a frame then makes no difference */
static double rec_clock = -1;
static void rec_frame(void) {
    const double clk = game_clock();
    if (clk != 0 && clk == rec_clock) return;
    rec_clock = clk;
    const int loading = game_loading() == 1;
    if (!rec_reads) rec_t0 = hos_now_ns();
    rec_reads++;
    if (!loading) rec_play++;
    rec_loading = loading, rec_six_k = rec_mouse_k = 0;
}
/* whether recording or replaying (the rest of the time the reads are the devices' as they come) */
static int rec_or_replay(void) {
    static int on = -1;
    if (on < 0) on = *setting_str(SET_INPUT_RECORD) || *setting_str(SET_INPUT_REPLAY);
    return on;
}

static void input_record_replay(uint64_t *buttons, int32_t stick[4]) {
    static int64_t frame;   /* (the frame the latched state is for) */
    static uint64_t latched_buttons;
    static int32_t latched_stick[4];
    if (!rec_or_replay()) return;
    os_mutex_lock(&rec_lock);
    rec_frame();
    if (frame == rec_reads) {
        *buttons = latched_buttons;
        memcpy(stick, latched_stick, sizeof latched_stick);
        os_mutex_unlock(&rec_lock);
        return;
    }
    frame = rec_reads;
    const int64_t key[4] = {rec_reads, os_atomic_load(&hos_present_count), (hos_now_ns() - rec_t0) / 1000000, rec_play};
    input_replay(key, rec_loading, buttons, stick);
    input_record(key, rec_loading, *buttons, stick);
    if (!rec_loading) state_check(rec_play);
    latched_buttons = *buttons, memcpy(latched_stick, stick, sizeof latched_stick);
    os_mutex_unlock(&rec_lock);
}

/* ---- the gyroscope a script turns (GYL GYR GYU GYD): a pad lying face up, turning at the script's rates, a reading every
   5 ms of the script's time; while no such press is held, the pad's own */
static int synthetic_motion(HosMotionSample *h, int count) {
    static HosMotionSample ring[HOS_MOTION_HISTORY];
    static int head, filled;
    static int64_t n, at_ms = -1;
    static float angle[2];
    float rate[2];
    if (!scripted_gyro(rate)) {
        at_ms = -1;
        return -1;
    }
    const int64_t ms = script_elapsed_ms(hos_now_ns());
    if (at_ms < 0 || ms - at_ms > 500) at_ms = ms - 5;
    for (; at_ms + 5 <= ms; at_ms += 5) {
        HosMotionSample s;
        memset(&s, 0, sizeof s);
        angle[0] += rate[0] * 0.005f, angle[1] += rate[1] * 0.005f;
        s.st.accel[2] = -1;
        s.st.gyro[2] = rate[0], s.st.gyro[0] = rate[1];
        s.st.rotation[2] = angle[0], s.st.rotation[0] = angle[1];
        const float y = angle[0] * HOS_MOTION_TAU, p = angle[1] * HOS_MOTION_TAU;
        const float cy = cosf(y), sy = sinf(y), cp = cosf(p), sp = sinf(p);
        const float d[9] = {cy, -sy * cp, sy * sp, sy, cy * cp, -cy * sp, 0, sp, cp};   /* (about the up axis, then tilted) */
        memcpy(s.st.direction, d, sizeof d);
        s.n = ++n, s.dt_ns = 5000000;
        head = (head + 1) % HOS_MOTION_HISTORY;
        ring[head] = s;
        if (filled < HOS_MOTION_HISTORY) filled++;
    }
    const int live = filled < count ? filled : count;
    for (int i = 0; i < live; i++) h[i] = ring[(head - i + HOS_MOTION_HISTORY) % HOS_MOTION_HISTORY];
    return live;
}

/* a six-axis read: its live readings (newest first in h, count at most) from the pad, the script or the replay, and
   recorded; returns how many are live (0: the pad lies still) */
static int motion_input(HosMotionSample *h, int count, int live) {
    const int syn = synthetic_motion(h, count);
    if (syn >= 0) live = syn;
    if (!rec_or_replay()) return live;
    static int64_t frame;   /* (the frame the latched readings are for) */
    static HosMotionSample latched[HOS_MOTION_HISTORY];
    static int latched_n;
    os_mutex_lock(&rec_lock);
    rec_frame();
    if (frame == rec_reads) {
        const int n = latched_n < count ? latched_n : count;
        memcpy(h, latched, (size_t)n * sizeof *h);
        os_mutex_unlock(&rec_lock);
        return n;
    }
    frame = rec_reads;
    const int k = rec_six_k++;
    if (!rp.on) replay_load();
    if (rp.on == 1 && rp.version >= 3) {
        live = 0;
        while (rp.six_at < rp.nsix && (rp.six[rp.six_at].play < rec_play || (rp.six[rp.six_at].play == rec_play && rp.six[rp.six_at].k < k)))
            rp.six_at++;
        if (!rec_loading && rp.six_at < rp.nsix && rp.six[rp.six_at].play == rec_play && rp.six[rp.six_at].k == k) {
            const RecSix *e = &rp.six[rp.six_at];
            for (int i = 0; i < e->n && i < count; i++) {
                int j = e->last;
                while (j >= 0 && e->last - j < 4 * HOS_MOTION_HISTORY && rp.samples[j].n != e->newest - i) j--;
                if (j < 0 || rp.samples[j].n != e->newest - i) break;
                h[live++] = rp.samples[j];
            }
        }
    }
    rec_open();
    if (rec_file) {
        fprintf(rec_file, "m %lld %d %d %d %lld\n", (long long)rec_play, k, rec_loading, live, (long long)(live ? h[0].n : 0));
        if (live && h[0].n < rec_sample_n) rec_sample_n = h[live - 1].n - 1;   /* (the readings counted afresh: a new pad) */
        for (int i = live - 1; i >= 0; i--) {
            if (h[i].n <= rec_sample_n) continue;
            uint32_t w[18];
            memcpy(w, h[i].st.accel, 12), memcpy(w + 3, h[i].st.gyro, 12), memcpy(w + 6, h[i].st.rotation, 12), memcpy(w + 9, h[i].st.direction, 36);
            fprintf(rec_file, "M %lld %lld", (long long)h[i].n, (long long)h[i].dt_ns);
            for (int j = 0; j < 18; j++) fprintf(rec_file, " %x", w[j]);
            fputc('\n', rec_file);
            rec_sample_n = h[i].n;
        }
        fflush(rec_file);
    }
    latched_n = live;
    memcpy(latched, h, (size_t)live * sizeof *h);
    os_mutex_unlock(&rec_lock);
    return live;
}

/* the mouse's motion the native mouse camera takes (mouse_native.c, once a camera update): the mouse's, or the replay's,
   recorded; 1 while the mouse is captured (a replay: always) */
int hos_input_mouse_camera(int32_t *dx, int32_t *dy) {
    if (!rec_or_replay()) return hos_mouse_take(dx, dy);
    os_mutex_lock(&rec_lock);
    rec_frame();
    const int k = rec_mouse_k++;
    if (!rp.on) replay_load();
    int captured;
    if (rp.on == 1 && rp.version >= 3) {
        *dx = *dy = 0;
        while (rp.mouse_at < rp.nmouse && (rp.mouse[rp.mouse_at].play < rec_play || (rp.mouse[rp.mouse_at].play == rec_play && rp.mouse[rp.mouse_at].k < k)))
            rp.mouse_at++;
        if (rp.mouse_at < rp.nmouse && rp.mouse[rp.mouse_at].play == rec_play && rp.mouse[rp.mouse_at].k == k)
            *dx = rp.mouse[rp.mouse_at].dx, *dy = rp.mouse[rp.mouse_at].dy;
        captured = 1;
    } else {
        captured = hos_mouse_take(dx, dy);
    }
    rec_open();
    if (rec_file && (*dx || *dy)) fprintf(rec_file, "c %lld %d %d %d\n", (long long)rec_play, k, (int)*dx, (int)*dy), fflush(rec_file);
    os_mutex_unlock(&rec_lock);
    return captured;
}

/* the window's new size (display_sdl.c, before the game's frame takes it) */
void hos_input_rec_resize(int w, int h) {
    os_mutex_lock(&rec_lock);
    rec_open();
    if (rec_file) fprintf(rec_file, "r %lld %d %d\n", (long long)os_atomic_load(&hos_present_count), w, h), fflush(rec_file);
    os_mutex_unlock(&rec_lock);
}

static void vibration_send(uint64_t handle, uint64_t value);
volatile int64_t hos_hid_last_read;

/* GetNpadStates(State* out, int count, unsigned int const& npadId): the latest state first */
static void npad_states(Ctx *c) {
    uint64_t out = ARG(0);
    int count = (int)ARG(1);
    uint32_t id = G32(ARG(2));
    uint64_t buttons = 0;
    int32_t stick[4] = {0};
    int connected = id == NPAD_NO1;
    {
        static int64_t last_read;
        static uint32_t seen_ids[16];
        static int nseen;
        const int64_t now = hos_now_ns();
        if (connected && last_read && now - last_read > 2000000000LL)
            hos_log("hid: the game read no controller for %.1f s (lr %#llx)", (now - last_read) / 1e9,
                    (unsigned long long)c->x[30]);
        if (connected) last_read = hos_hid_last_read = now;
        int known = 0;
        for (int i = 0; i < nseen; i++) known |= seen_ids[i] == id;
        if (!known && nseen < 16) {
            seen_ids[nseen++] = id;
            hos_log("hid: the game reads npad %#x (%s, lr %#llx)", id, connected ? "No.1" : "not connected",
                    (unsigned long long)c->x[30]);
        }
    }
    if (connected) {
        read_input(&buttons, stick);
        input_record_replay(&buttons, stick);
    }
    uint64_t hos_frame_step_buttons(uint64_t buttons);   /* nn_vi.c: the frame step of the wheel and quick menus */
    if (connected) buttons = hos_frame_step_buttons(buttons);
    int64_t s = ++sampling;
    for (int i = 0; i < count; i++) {
        uint64_t e = out + (uint64_t)i * STATE_SIZE;
        memset(GP(e), 0, STATE_SIZE);
        G64(e) = (uint64_t)(s - i);
        G64(e + 8) = buttons;
        memcpy(GP(e + 16), stick, 16);
        G32(e + 32) = connected ? ATTR_CONNECTED : 0;
    }
    RET(count);
}
HLE(_ZN2nn3hid13GetNpadStatesEPNS0_16NpadFullKeyStateEiRKj) { npad_states(c); }
HLE(_ZN2nn3hid13GetNpadStatesEPNS0_17NpadHandheldStateEiRKj) { npad_states(c); }
HLE(_ZN2nn3hid13GetNpadStatesEPNS0_16NpadJoyDualStateEiRKj) { npad_states(c); }
HLE(_ZN2nn3hid13GetNpadStatesEPNS0_16NpadJoyLeftStateEiRKj) { npad_states(c); }
HLE(_ZN2nn3hid13GetNpadStatesEPNS0_17NpadJoyRightStateEiRKj) { npad_states(c); }
/* GetNpadStyleSet(unsigned int const&) -> BitFlagSet<32, NpadStyleTag> */
HLE(_ZN2nn3hid15GetNpadStyleSetERKj) { RET(G32(ARG(0)) == NPAD_NO1 ? STYLE_FULLKEY : 0); }

HLE(_ZN2nn3hid14InitializeNpadEv) {}
HLE(_ZN2nn3hid18InitializeKeyboardEv) {}
HLE(_ZN2nn3hid15InitializeMouseEv) {}

/* nn::hid's Nmouse (a Joy-Con 2 or USB mouse as a pointer): the host has none. GetNmouseHandles counts 0 handles, so
   a game asks nothing of one; GetNmouseStates (int* count, states, max, handle) -> bool and GetNmouseTypeSet
   (BitFlagSet*, handle) -> bool answer false with nothing written but a count of 0. The pointer's ranges and position
   are SDK 21's (MKW's 21.4 has them; DKB's 20.5 and OoT's 22.2 do not) */
HLE(_ZN2nn3hid16InitializeNmouseEPvmii) {}
HLE(_ZN2nn3hid14FinalizeNmouseEv) {}
HLE(_ZN2nn3hid16GetNmouseHandlesEPNS0_12NmouseHandleEij) { RET(0); }
HLE(_ZN2nn3hid15GetNmouseStatesEPiPNS0_11NmouseStateEiNS0_12NmouseHandleE) {
    G32(ARG(0)) = 0;
    RET(0);
}
HLE(_ZN2nn3hid16GetNmouseTypeSetEPNS_4util10BitFlagSetILi32ENS0_10NmouseTypeEEENS0_12NmouseHandleE) { RET(0); }
HLE(_ZN2nn3hid19EnableNmousePointerENS0_12NmouseHandleEb) {}
HLE(_ZN2nn3hid22SetNmousePointerRangesEii, sdk(21, 21)) {}
HLE(_ZN2nn3hid24SetNmousePointerPositionENS0_12NmouseHandleEii, sdk(21, 21)) {}
HLE(_ZN2nn3hid14DisconnectNpadERKj) {}
HLE(_ZN2nn3hid18SetNpadJoyHoldTypeENS0_15NpadJoyHoldTypeE) {}
HLE(_ZN2nn3hid22SetSupportedNpadIdTypeEPKjm) {}
HLE(_ZN2nn3hid24SetSupportedNpadStyleSetENS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE) {}
HLE(_ZN2nn3hid18StartSixAxisSensorERKNS0_19SixAxisSensorHandleE) {}

/* ShowControllerSupport(ControllerSupportResultInfo*, ControllerSupportArg const&) -> Result: one player, No.1 */
HLE(_ZN2nn3hid21ShowControllerSupportEPNS0_27ControllerSupportResultInfoERKNS0_20ControllerSupportArgE) {
    memset(GP(ARG(0)), 0, 8);
    *(uint8_t *)GP(ARG(0)) = 1;
    G32(ARG(0) + 4) = NPAD_NO1;
    RET(0);
}

/* Handles: six-axis ones are opaque u32s; a vibration handle is {u8 style type (3 = full key), u8 npad id, u8 device
   index (0 left, 1 right), u8 reserved}, which the SDK's vibration classes read. Vibration goes nowhere yet. */
HLE(_ZN2nn3hid23GetSixAxisSensorHandlesEPNS0_19SixAxisSensorHandleEiRKjNS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE) {
    /* (runtime) OoT asks for two (a Joy-Con pair) but runs its motion path only when three come back: at two its
       third source (the console's own, through JCMS) stays dead, and that branch is what marks motion active for the
       aim (spluton, issue 112). The count says three; only the handles asked for are written, so a caller's array
       sized for two is never written past (the handles are opaque: GetSixAxisSensorStates does not read them). */
    const int asked = (int)ARG(1) < 0 ? 0 : (int)ARG(1) > 16 ? 16 : (int)ARG(1);
    static int logged;
    if (!logged) logged = 1, hos_log("hid: six-axis handles: %d asked for, %d reported", asked, asked < 3 ? 3 : asked);
    for (int i = 0; i < asked; i++) G32(ARG(0) + 4 * (uint64_t)i) = 0x100u + (uint32_t)i;
    RET(asked < 3 ? 3 : asked);
}
/* SixAxisSensorState, 0x60 bytes: {i64 delta time (ns), i64 sampling number, f32 acceleration[3] (G), angular velocity[3]
   (revolutions a second), angle[3] (revolutions), direction[3][3], u32 attributes (1 connected), pad}. Newest first.
   (runtime) With Motion controls on and a pad with a gyroscope (runtime/media/pad_sdl.c), the state OoT aims with
   (runtime/media/hos_motion.h: the full state, as the console and Eden build it); else a pad lying still. */
HLE(_ZN2nn3hid22GetSixAxisSensorStatesEPNS0_18SixAxisSensorStateEiRKNS0_19SixAxisSensorHandleE) {
    /* (the sampling number goes up once per reading, as the hardware's does: while live it is the readings' own count,
       moved on past the last number handed out; each entry is its own reading, with the time since the one before) */
    static int64_t six_sampling, six_base;
    static int was_live;
    const uint64_t out = ARG(0);
    const int count = (int)ARG(1) < 1 ? 0 : (int)ARG(1) > HOS_MOTION_HISTORY ? HOS_MOTION_HISTORY : (int)ARG(1);
    static const float at_rest[18] = {0, 0, -1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
    int hos_sdl_motion_history(HosMotionSample *out, int max);   /* pad_sdl.c */
    HosMotionSample h[HOS_MOTION_HISTORY];
    const int live = motion_input(h, count, count ? hos_sdl_motion_history(h, count) : 0);
    /* (each switch between live and at rest moves the numbers a whole history past the last ones given out, so no entry
       of one ever has a number an entry of the other had) */
    if (live) {
        if (!was_live || six_base + h[0].n < six_sampling) six_base = six_sampling + HOS_MOTION_HISTORY - h[0].n;
        six_sampling = six_base + h[0].n;
    } else {
        six_sampling += was_live ? HOS_MOTION_HISTORY : 1;
    }
    was_live = live > 0;
    const int n = live ? live : count;
    for (int i = 0; i < n; i++) {
        const uint64_t e = out + (uint64_t)i * 0x60;
        float v[18];
        memset(GP(e), 0, 0x60);
        if (live) {
            const HosMotionState *m = &h[i].st;
            memcpy(v, m->accel, 12), memcpy(v + 3, m->gyro, 12), memcpy(v + 6, m->rotation, 12), memcpy(v + 9, m->direction, 36);
            G64(e) = (uint64_t)(h[i].dt_ns > 0 ? h[i].dt_ns : 5000000);
            G64(e + 8) = (uint64_t)(six_base + h[i].n);
        } else {
            memcpy(v, at_rest, sizeof v);
            G64(e) = 5000000;
            G64(e + 8) = (uint64_t)(six_sampling - i);
        }
        memcpy(GP(e + 0x10), v, sizeof v);
        G32(e + 0x58) = 1;
    }
    RET(n);
}
HLE(_ZN2nn3hid25GetVibrationDeviceHandlesEPNS0_21VibrationDeviceHandleEiRKjNS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE) {
    int n = (int)ARG(1) < 2 ? (int)ARG(1) : 2;
    for (int i = 0; i < n; i++) G32(ARG(0) + 4 * (uint64_t)i) = 3u | (G32(ARG(2)) & 0xFF) << 8 | (uint32_t)i << 16;
    RET(n);
}
HLE(_ZN2nn3hid25InitializeVibrationDeviceERKNS0_21VibrationDeviceHandleE) {}
HLE(_ZN2nn3hid18SendVibrationValueERKNS0_21VibrationDeviceHandleERKNS0_14VibrationValueE) { vibration_send(ARG(0), ARG(1)); }

/* nn::hid::detail vibration: what the SDK's own classes (VibrationNode, VibrationTarget, VibrationPlayer) call; on
   hardware each is an IPC to hid. A device is an LRA on its side of the controller, always mounted and permitted. */
/* A vibration value for one of the two motors of the pad (handle +2 = device index): the pads that rumble (SDL) get
   the stronger of the two sides' heavy and light motor strengths. (OoT sends both sides the same values.) */
/* (issue 263) An HD rumble amplitude is not a motor's: OoT asks for 0.02-0.06 for most effects, a few percent of a DualSense's or an
   Xbox pad's motor, nothing you feel. Eden's SDL driver's mapping (Eglantine src/input_common/drivers/sdl_driver.cpp, GPL-3.0):
   (a + a^0.35) / 2, then less for higher frequencies, to give some feel of them */
static float rumble_motor(float amp, float freq, float start, float width) {
    if (amp <= 0.0f) return 0.0f;
    float scale = 1.0f;
    if (freq > start) {
        scale = 1.0f - (freq - start) / width;
        if (scale < 0.3f) scale = 0.3f;
    }
    const float boosted = (amp + powf(amp, 0.35f)) * 0.5f;
    return boosted * scale > 1.0f ? 1.0f : boosted * scale;
}
/* How much of a band at this frequency the heavy (low-frequency) motor plays, 0 to 1; the light motor plays the rest.
   The Switch's HD rumble bands overlap (low about 41-626 Hz, high about 82-1253 Hz, 160 and 320 Hz by default; OoT asks
   for about 100-130 Hz low and 250-300 Hz high), so the band a value came in says less than its frequency: up to 160 Hz
   is all heavy, from 200 Hz all light, and between them a crossfade on a log scale (log2(1.25), about a third of an
   octave). The defaults and what OoT sends land on the same motors as before, with room below OoT's high band; a high
   band played low reaches the heavy motor, a low band played high the light one. */
#define RUMBLE_HEAVY_TOP 160.0f
#define RUMBLE_LIGHT_BOTTOM 200.0f
static float rumble_heavy_share(float freq) {
    if (!(freq > RUMBLE_HEAVY_TOP)) return 1.0f;   /* (also a NaN or a 0 Hz value: the heavy motor, as the low band went) */
    if (freq >= RUMBLE_LIGHT_BOTTOM) return 0.0f;
    const float s = 1.0f - log2f(freq / RUMBLE_HEAVY_TOP) / log2f(RUMBLE_LIGHT_BOTTOM / RUMBLE_HEAVY_TOP);
    return s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s;   /* (rounding: sqrtf below takes 1 - s) */
}
/* One VibrationValue {amp_low, freq_low, amp_high, freq_high} -> the motors' strengths, 0 to 1: motor[0] heavy, motor[1]
   light. Each band keeps its strength (rumble_motor, with its band's falloff) and is split between the motors by its
   frequency with constant power (sqrt of the shares), so a band in the crossfade is not felt weaker; each motor takes
   the stronger of the two bands' parts. */
static void rumble_map(const float v[4], float motor[2]) {
    const float low = rumble_motor(v[0], v[1], 140.0f, 400.0f), high = rumble_motor(v[2], v[3], 200.0f, 700.0f);
    const float lh = rumble_heavy_share(v[1]), hh = rumble_heavy_share(v[3]);
    const float heavy[2] = {low * sqrtf(lh), high * sqrtf(hh)}, light[2] = {low * sqrtf(1.0f - lh), high * sqrtf(1.0f - hh)};
    motor[0] = heavy[0] > heavy[1] ? heavy[0] : heavy[1];
    motor[1] = light[0] > light[1] ? light[0] : light[1];
}
static void vibration_send(uint64_t handle, uint64_t value) {
    static float amp[2][2];
    float v[4];
    memcpy(v, GP(value), sizeof v);
    const int dev = (G32(handle) >> 16) & 1;
    rumble_map(v, amp[dev]);
    {   /* (runtime, issue 263) what the game asks for: the first values, then a count now and then */
        static long long n, strong;
        static float peak;
        if (v[0] > peak) peak = v[0];
        if (v[2] > peak) peak = v[2];
        if ((v[0] > 0.01f || v[2] > 0.01f) && strong++ < 6)
            hos_log("hid: vibration #%lld: handle %08x, low %.2f @ %.0f Hz, high %.2f @ %.0f Hz", n, G32(handle), v[0], v[1], v[2], v[3]);
        if ((++n & 4095) == 0) hos_log("hid: %lld vibration values, strongest %.2f since the last count", n, peak), peak = 0;
    }
    void hos_sdl_rumble_hd(int side, const float value[4]);   /* pad_sdl.c: the value as it is, for HD rumble */
    hos_sdl_rumble_hd(dev, v);
    void hos_sdl_rumble(float low, float high);   /* pad_sdl.c */
    hos_sdl_rumble(amp[0][0] > amp[1][0] ? amp[0][0] : amp[1][0], amp[0][1] > amp[1][1] ? amp[0][1] : amp[1][1]);
}
static void vibration_value_idle(uint64_t v) {   /* VibrationValue {f32 amp_low, freq_low, amp_high, freq_high} */
    float idle[4] = {0.0f, 160.0f, 0.0f, 320.0f};
    memcpy(GP(v), idle, sizeof idle);
}
HLE(_ZN2nn3hid6detail15PermitVibrationEb) { RET(0); }
HLE(_ZN2nn3hid6detail20IsVibrationPermittedEPb) { *(uint8_t *)GP(ARG(0)) = 1; RET(0); }
HLE(_ZN2nn3hid6detail27BeginPermitVibrationSessionEv) { RET(0); }
HLE(_ZN2nn3hid6detail25EndPermitVibrationSessionEv) { RET(0); }
HLE(_ZN2nn3hid6detail25InitializeVibrationDeviceERKNS0_21VibrationDeviceHandleE) { RET(0); }
/* GetVibrationDeviceInfo(VibrationDeviceInfo* {u32 type; u32 position}, handle const&): LRA (1), left 1 / right 2 */
static void vibration_device_info(Ctx *c) {
    G32(ARG(0)) = 1;
    G32(ARG(0) + 4) = ((G32(ARG(1)) >> 16) & 1) + 1;
    RET(0);
}
HLE(_ZN2nn3hid6detail22GetVibrationDeviceInfoEPNS0_19VibrationDeviceInfoERKNS0_21VibrationDeviceHandleE) {
    vibration_device_info(c);
}
HLE(_ZN2nn3hid22GetVibrationDeviceInfoEPNS0_19VibrationDeviceInfoERKNS0_21VibrationDeviceHandleE) {
    vibration_device_info(c);
}
HLE(_ZN2nn3hid6detail18SendVibrationValueERKNS0_21VibrationDeviceHandleERKNS0_14VibrationValueE) {
    vibration_send(ARG(0), ARG(1));
    RET(0);
}
HLE(_ZN2nn3hid6detail19SendVibrationValuesEPKNS0_21VibrationDeviceHandleEPKNS0_14VibrationValueEi) {
    for (int i = 0; i < (int)ARG(2) && i < 8; i++) vibration_send(ARG(0) + 4 * (uint64_t)i, ARG(1) + 16 * (uint64_t)i);
    RET(0);
}
HLE(_ZN2nn3hid6detail23GetActualVibrationValueEPNS0_14VibrationValueERKNS0_21VibrationDeviceHandleE) {
    vibration_value_idle(ARG(0));
    RET(0);
}
HLE(_ZN2nn3hid6detail25SendVibrationGcErmCommandERKNS0_21VibrationDeviceHandleERKNS0_21VibrationGcErmCommandE) { RET(0); }
HLE(_ZN2nn3hid6detail30GetActualVibrationGcErmCommandEPNS0_21VibrationGcErmCommandERKNS0_21VibrationDeviceHandleE) {
    G32(ARG(0)) = 0;   /* Stop */
    RET(0);
}
HLE(_ZN2nn3hid6detail24IsVibrationDeviceMountedEPbRKNS0_21VibrationDeviceHandleE) { *(uint8_t *)GP(ARG(0)) = 1; RET(0); }
HLE(_ZN2nn3hid6detail21EnqueueVibrationValueERKNS0_21VibrationDeviceHandleERKNS0_14VibrationValueE) {
    vibration_send(ARG(0), ARG(1));
    RET(0);
}
HLE(_ZN2nn3hid6detail28FlushEnqueuedVibrationValuesEv) { RET(0); }

/* ---- (mkw-recomp) the touch screen: none touched. GetTouchScreenStates<16>(TouchScreenState<16>*, int count) ->
   states written: one, with no touches (the lifted SDK version read the touch screen's shared memory, which this
   runtime does not have). TouchScreenState<16>: {s64 sampling number, s32 count, s32 reserved, TouchState[16]}. */
HLE(_ZN2nn3hid21InitializeTouchScreenEv) {}
static volatile int64_t touch_sampling;
HLE(_ZN2nn3hid20GetTouchScreenStatesILm16EEEiPNS0_16TouchScreenStateIXT_EEEi) {
    if ((int)ARG(1) < 1) { RET(0); return; }
    memset(GP(ARG(0)), 0, 16 + 16 * 0x28);
    G64(ARG(0)) = (uint64_t)os_atomic_inc(&touch_sampling);
    RET(1);
}
/* GetTouchScreenState<1>(TouchScreenState<1>*): the latest state, with no touches */
HLE(_ZN2nn3hid19GetTouchScreenStateILm1EEEvPNS0_16TouchScreenStateIXT_EEE) {
    memset(GP(ARG(0)), 0, 16 + 0x28);
    G64(ARG(0)) = (uint64_t)os_atomic_inc(&touch_sampling);
}
