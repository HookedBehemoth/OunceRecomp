/* Frame-rate and resolution patches of Ocarina of Time 1.1.1: the lifter's At probes, each declared
   here by its PATCH_AT (runtime/patch.h, one row each: a guest instruction, the registers passed here, the register given the result). Plain values and
   guest addresses in, a value out; no guest context. Each is a runtime switch where it can be, so the game's own path
   stays reachable.

   - Dynamic and fixed resolution, and the fixed path's scale reaching the 3D: libs' gsys::ResolutionControl::Update and
     the scene's update (hrhost::UpdateScene), which replace dynres_config_update and scene_resolution_update, ask the host
     (frame_spine.c, frame_rate.c).
   - Native scene resolution (oscarrc91's PR #578 and i900gaming's PR #329): the graphics configuration has a scale table
     apart from the GPU-time controller, (1.0, 0.8, 2/3) for each axis in two profiles, and the game runs in mode 1, so
     even the fixed path's 100% sized the scene at 0.8 of the picture. With hos_native_scene (scene_native) mode 1's
     0.8 becomes 1.0 and the mode compares unequal once, so the game's own notification remakes the targets.
   - The frame's real time in place of the nominal rate, for a Frame rate cap above 60 (hos_frame_seconds_bits; 0, as at
     a cap of 60: the game's own divide). The engine's two step divides "base / nominal" (f_80706be0: the frame's step,
     base 60.0 or 30.0, added to the game clock; f_83b6ea90: the global step) become base * seconds, both or neither (one
     timed and the other stepping 1/60 s would run the game's two clocks apart). The engine's own rate is never above 60
     and its controller puts 60 back over a higher one, so above 60 fps every frame stepped 1/60 s and the game ran
     fps / 60 times too fast. hos_step_probe: f_80706be0's x19, which tells the host the hook is in this build and gives
     it the game clock for its log (log.fps).
   - A movie's frame count above a 60 cap (issue 1742): the movie player counts its updates (f_83b7c710, +760 of the
     player), a cutscene places its narration, rumble and end by that count, and the movie itself follows the clock; the
     count grows by the frames' time instead (hos_movie_frames, runtime/nn_vi.c).
   - Output size (runtime/nn_applet.c hos_output_size: the output_res setting, 2560 x 1440 as shipped): nnMain
     (f_81222ce0) puts the display size in the framework's create arg (the window textures); f_810a7b70 sets up the
     display-size object from a config whose docked size list (+8, first 2560 x 1440) is the frame's base; f_80ea2f30
     takes the 3D's largest size, ResolutionParam's BaseResolution (or 1920 x 1080 as constants), 3/4 of 2560 x 1440, above
     which the game takes a smaller upscale network. Each follows the output.
   - The render targets' GPU pool: 0x13100000 bytes (the graphics config's +1464, read in f_836ce9d0, which libs'
     gsys::SystemTask::Prepare replaces; it takes its storage from the "Graphics" heap). Sized for 2560 x 1440: a 3840x2160 3D ran out of it and the next target came back
     null (crash in f_8005ed00, the pool's allocator). Scaled with the output (hos_rt_pool_size); the Graphics heap, made
     by f_83b7b340 (0x34900000 bytes, then 0x348ffe20 kept), grows by as much, its use counts as the shipped one against
     the module's budget (f_83b7b340 aborts below zero), and f_80b72340's heap of what the Graphics heap can still give
     keeps its shipped size. */
#include "hos.h"
#include "os.h"
#include "image_symbols.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

extern volatile int hos_native_scene;
extern volatile uint32_t hos_frame_seconds_bits;
extern volatile uint64_t hos_step_probe;
uint32_t hos_output_size(int height);
uint64_t hos_rt_pool_size(uint64_t game);
uint32_t hos_movie_frames(uint64_t player);

/* The guest objects these patches touch, the fields they use at their guest offsets (both sides little-endian LP64 with
   the same alignments). The lifted code reaches the same memory through other types and the host's C is built with
   strict aliasing (ounce/builder host_fl, unlike the lifted code's -fno-strict-aliasing): the structs are may_alias. */
#define GUEST(type, addr) ((type *)A64_PTR(addr))

/* display_scale_mode_select's configuration (f_806702e0): a scale table per profile, (x, y) for modes 0..2 */
typedef struct __attribute__((may_alias)) { float mode[3][2]; } OotScaleTable;
typedef struct __attribute__((may_alias)) {
    uint8_t _0[724];
    OotScaleTable profile0;   /* +724 */
    uint8_t _1[1244 - 748];
    OotScaleTable profile1;   /* +1244 */
} OotScaleConfig;
_Static_assert(offsetof(OotScaleConfig, profile0) == 724 && offsetof(OotScaleConfig, profile1) == 724 + 520, "profiles");

/* display_size_setup's config (f_810a7b70, x1): the docked size list's first entry */
typedef struct __attribute__((may_alias)) {
    uint8_t _0[8];
    uint32_t docked_width, docked_height;   /* +8, +12: 2560 x 1440 as shipped */
} OotDisplaySizeConfig;
_Static_assert(offsetof(OotDisplaySizeConfig, docked_width) == 8 && offsetof(OotDisplaySizeConfig, docked_height) == 12, "size");

/* the graphics configuration dta_pool_config_read reads (f_836ce9d0, x19) */
typedef struct __attribute__((may_alias)) {
    uint8_t _0[1464];
    uint64_t rt_pool_size;   /* +1464: 0x13100000 as shipped */
} OotGraphicsConfig;
_Static_assert(offsetof(OotGraphicsConfig, rt_pool_size) == 1464, "rt_pool_size");

typedef uint64_t __attribute__((may_alias)) GuestU64;

/* ---- native scene (scene_native) */

/* f_806702e0 (config: x0), w14 the current mode: mode 1's base scale 0.8 -> 1.0 in a stock table, and the mode made to
   compare unequal once (0xff), so the game's own refresh runs; the same after a window resize (the game then sizes its
   frame again, makes its targets at that size and sets the window's crop to it) */
static volatile int frame_refresh;   /* (game_frame_size: the game's frame to be sized again) */
static void hud_rescale(void);
static void hud_follow(void);
static uint32_t scene_mode(uint64_t config, uint32_t mode) {
    if (__atomic_exchange_n(&frame_refresh, 0, __ATOMIC_ACQ_REL)) {   /* (on the game's thread, in the frame it sizes again) */
        mode = 0xff;
        hud_rescale();
    }
    hud_follow();
    if (!hos_native_scene) return mode;
    OotScaleConfig *c = GUEST(OotScaleConfig, config);
    OotScaleTable *const tables[2] = {&c->profile0, &c->profile1};
    for (unsigned profile = 0; profile < 2; ++profile) {
        OotScaleTable *t = tables[profile];
        if (t->mode[0][0] == 1.0f && t->mode[0][1] == 1.0f && t->mode[1][0] == 0.8f && t->mode[1][1] == 0.8f &&
            t->mode[2][0] == 2.0f / 3 && t->mode[2][1] == 2.0f / 3) {
            t->mode[1][0] = t->mode[1][1] = 1.0f;
            mode = 0xff;
            hos_log("native-scene: profile %u mode 1 base scale 0.8 -> 1.0", profile);
        }
    }
    return mode;
}

/* libs' code asks (frame_spine.c, from gsys::DisplaySettings::Update, which replaces display_scale_mode_select): whether
   the mode counts as changed; the HUD's part is done here */
uint32_t oot_display_refresh(uint64_t config) { return scene_mode(config, 0x100) != 0x100; }

/* ---- frame seconds, movie frames */

/* The world frozen (test-only: the scenario's freeze and unfreeze, oot_scenario.c; DEVIATION(world-freeze)): both
   steps 0, so game logic runs each frame but advances nothing, and the actors still hand their models to the walk lists
   (actor_model_calc), which skipping their update would empty. Taken at the global step, the frame's first divide, so
   that a frame's two steps agree whenever the scenario asks (it asks in Link's update, mid-frame) */
volatile int hos_oot_freeze_asked;
static int frozen;
static int clocks_held;   /* (an early freeze to come holds the system task's clocks: oot_scenario.c) */
static int wm_held;       /* (an early freeze to come holds the WorldMgr until it: oot_scenario.c) */
static int wm_reset_in;               /* (frames frozen early until the WorldMgr's one update, a reset) */
static int wm_reset_asked;            /* (that frame) */
static volatile int wm_resetting;     /* (that update runs) */
static volatile int frozen_frames;   /* (the frames frozen, this one counted) */
/* (runtime/scenario.c wait_until frozen) */
int game_frozen_frames(void) { return frozen ? frozen_frames : -1; }
static int exposure_held;   /* (frozen, or an early freeze to come: the eye adaptation's averages as EV' reads them) */
int oot_freeze_early_clocks_held(void), oot_freeze_early_pending(void);   /* (oot_scenario.c) */
int oot_freeze_early_frame(void);

/* While the system task's clocks are held for an early freeze to come, the stars' twinkling clock (EnvStars +0x540, the
   main scene's +0xc38: gsys' stars begin job adds the frame timer's +0x18 to it each frame, a step the task's hold does
   not reach) is held at 0, so that it counts the same frames before the freeze in every run (DEVIATION(world-freeze)) */
static void hold_stars(void) {
    const uint64_t state = (uint64_t)(uintptr_t)hr_pWorld;   /* (gsys::s_pEnvPlayer) */
    const uint64_t scene = state ? *(const uint64_t *)GP(state + 0x1e8) : 0;
    const uint64_t stars = scene ? *(const uint64_t *)GP(scene + 0xc38) : 0;
    if (stars) *(float *)GP(stars + 0x540) = 0.0f;
}

/* at the frame's start (its global step): what the scenario asked for, for the whole frame: the freeze, and the code
   (the game's bodies of debug.orig's functions or libs' ports: runtime/scenario.c code, hrhost/twin.cpp) */
static void frame_start(void) {
    extern volatile int hos_code_game_asked, hos_code_game;
    enum { WM_RESET_FRAMES = 30 };   /* (past the shading analyzer's 15 frames of averages and their readback) */
    if (oot_freeze_early_frame()) wm_reset_in = WM_RESET_FRAMES;
    frozen = hos_oot_freeze_asked;
    frozen_frames = frozen ? frozen_frames + 1 : 0;
    if (!frozen) wm_reset_in = 0;
    else if (wm_reset_in > 0 && --wm_reset_in == 0) __atomic_store_n(&wm_reset_asked, 1, __ATOMIC_RELEASE);
    clocks_held = !frozen && oot_freeze_early_clocks_held();
    wm_held = !frozen && oot_freeze_early_pending();
    exposure_held = frozen || oot_freeze_early_pending();
    if (clocks_held) hold_stars();
    const int code = hos_code_game_asked;
    if (code != hos_code_game)
        hos_log("code: %s from the frame of present %lld", code ? "the game's bodies" : "libs' ports", hos_vi_present_number() + 1);
    hos_code_game = code;
}

/* the quotient, or base * the frame's seconds while the host gives them; 0 while frozen */
static float frame_step(float base, float quotient) {
    if (frozen) return 0.0f;
    const uint32_t s = hos_frame_seconds_bits;
    float secs;
    memcpy(&secs, &s, 4);
    return s ? base * secs : quotient;
}

/* the global step (libs' agl::DisplayFrame::RunFrame, which replaces frame_global_step, asks through frame_spine.c where
   the game's code had a patch after its divide, fdiv s0, s1, s0 at 0x83b6eaf8) */
float oot_frame_step(float base, float quotient) {
    frame_start();
    return frame_step(base, quotient);
}

/* While frozen, the other clocks that do not take the two steps: the gsys system task's frame step (+0xa68: the model
   scene's step, the wind, fog and caustics clocks of the environment, dynres_a), the WorldMgr's update (wm_mgr_update:
   the time of day, the palette blend, and the wind's speed and direction, which f_803e9130 moves towards their targets
   by a share an update, not a share of the step), and the game cameras' views as they hand them over (camera_view_loop:
   the camera eases towards Link by a share a frame, and the eye still moved 0.017 in the 1700 frames after a freeze). The
   task's step is also 0 before an early freeze, until a fixed count of frames before it (oot_scenario.c freeze early).
   The WorldMgr does not update at all before an early freeze: its 30th frozen frame runs it once, as a reset with no
   time step (hos_oot_freeze_wm_reset, hos_oot_freeze_wm_step), so that the time of day, the palette and the exposure
   are what the save and the scene give, not what the count of updates before the freeze gave. Not the first frozen
   frame: the palette's ExposureValue blends the scene's first palette in by the shading analyzer's average C
   (f_80477aa0 at 0x80478028: the scene's lightDirectionBlend, +0x1530, averageC.mean), a mean of the frames since the
   load's restart of it (8 or 9 of them at the freeze, the load's frames among them: EV 7.51 to 7.70 in kokiri); 30
   frames on, its 15 frames are frozen ones, whose sums (counts of 0/1 samples, exact in floats) leave the same mean */
PATCH_AT(0x80528c34, word(0xbd400420), after, s0, hos_oot_freeze_task_step, as(s0, step)) {   /* ldr s0, [x1, #4] */
    return frozen || clocks_held ? 0.0f : step;
}
PATCH_FUNC(0x803ec480, word(0xd503237f), body(0x5f5c50eef44f424a), aapcs, none, hos_oot_freeze_wm_update, orig, as(x0, wm), as(x1, frame)) {
    if (__atomic_exchange_n(&wm_reset_asked, 0, __ATOMIC_ACQ_REL)) {
        const uint64_t clock = *(const uint64_t *)GP(wm + 0x510);
        const uint32_t before = *(const uint32_t *)GP(clock + 0x28);
        wm_resetting = 1;
        guest_orig(orig, wm, frame);
        wm_resetting = 0;
        hos_log("freeze early: the WorldMgr's one update, a reset: time of day %u s (%u before), EV %.6f",
                *(const uint32_t *)GP(clock + 0x28), before, *(const float *)GP(*(const uint64_t *)GP(wm + 0x578) + 0x10 + 0x6b4));
    } else if (!frozen && !wm_held) guest_orig(orig, wm, frame);
}
/* in wm_mgr_update, the scale of the frame's step (+0x3768) that gives the time manager's step (f_803edf70: the time of
   day goes on by twice it, in seconds) and the environment's frames: 0 in the reset update, so no time passes */
PATCH_AT(0x803ecd38, word(0xbd776a61), after, s1, hos_oot_freeze_wm_step, as(s1, scale)) {   /* ldr s1, [x19, #0x3768] */
    return wm_resetting ? 0.0f : scale;
}
enum { FROZEN_VIEWS = 8, VIEW_FROM = 0x10, VIEW_TO = 0x90 };
static struct { uint64_t view; uint8_t bytes[VIEW_TO - VIEW_FROM]; } frozen_views[FROZEN_VIEWS];
static os_mutex frozen_views_lock = OS_MUTEX_INIT;
/* at the view's hand-over (its matrix, eye, target and up written): while frozen, the view as it was handed over first */
PATCH_AT(0x804e506c, word(0xb4005868), before, none, hos_oot_freeze_view, as(x20, view)) {   /* cbz x8, ... */
    static int was;
    os_mutex_lock(&frozen_views_lock);
    if (frozen != was) memset(frozen_views, 0, sizeof frozen_views), was = frozen;
    if (frozen) {
        int i = 0;
        while (i < FROZEN_VIEWS && frozen_views[i].view && frozen_views[i].view != view) i++;
        if (i < FROZEN_VIEWS) {
            uint8_t *v = (uint8_t *)GP(view + VIEW_FROM);
            if (frozen_views[i].view) memcpy(v, frozen_views[i].bytes, sizeof frozen_views[i].bytes);
            else frozen_views[i].view = view, memcpy(frozen_views[i].bytes, v, sizeof frozen_views[i].bytes);
        }
    }
    os_mutex_unlock(&frozen_views_lock);
}

/* While frozen or an early freeze is to come, the eye adaptation's two averages as EV' reads them (scene_env_value_adjusted,
   index 0xd: EV' = EV + weightA * averageA + weightB * averageB, the shading analyzer's +0x32c and +0x34c) are 1, the
   values the analyzer adds when it has no reading (its mode One for A, 1 - 0 for B when its range is empty): the averages
   follow the GPU's light sums of every frame since the run's start (the load's frames among them), so the WorldMgr's
   last update before the freeze would set an exposure that follows the load's length. The analyzer itself runs as the
   game's (libs' gsys::SceneShadingAnalyzer::Update), only EV' does not read it (DEVIATION(world-freeze)).
   debug.freeze_exposure=<A>,<B>: other values, for a scene that 1 leaves far too bright or dark */
static float held_average(int b, float average) {
    static volatile int32_t told[2];
    static volatile int given = -1;   /* (0 no setting, 1 read) */
    static float value[2] = {1.0f, 1.0f};
    if (given < 0) {
        float v[2];
        const char *s = setting_str(SET_DBG_FREEZE_EXPOSURE);
        const int is_given = s && *s;
        if (is_given && sscanf(s, "%f,%f", &v[0], &v[1]) != 2) hos_fatal(NULL, "debug.freeze_exposure %s: <A>,<B> wanted", s);
        if (is_given) value[0] = v[0], value[1] = v[1];
        given = is_given;
    }
    if (frozen && !__atomic_exchange_n(&told[b], 1, __ATOMIC_ACQ_REL))
        hos_log("freeze: the eye adaptation's average %c is held at %g (the game's now: %g)", 'A' + b, value[b], average);
    return value[b];
}
PATCH_AT(0x803d9580, word(0xbd432d01), after, s1, hos_oot_freeze_exposure_a, as(s1, average)) {   /* ldr s1, [x8, #0x32c] */
    return exposure_held ? held_average(0, average) : average;
}
PATCH_AT(0x803d9590, word(0xbd434d03), after, s3, hos_oot_freeze_exposure_b, as(s3, average)) {   /* ldr s3, [x8, #0x34c] */
    return exposure_held ? held_average(1, average) : average;
}

/* The WorldMgr's one update in the first frame frozen early takes its environment to its targets at once:
   scene_env_wm_update's input asks for a reset (WorldEnvState.isReset, what a load asks, and the frame's jumpsLight)
   and says two minutes have passed (the frame's frames). The environment eases its palette and its layers, its fades
   and its lights towards their targets by a share of the frames an update, from what it held when it last ran and from
   layers the actors ask for as they come, so an update without would leave values that follow what ran before (two
   kokiri runs: HumidityWetRatio 0.18 against 0.018) (DEVIATION(world-freeze)) */
PATCH_AT(0x803ce170, word(0xa94026a8), before, none, hos_oot_freeze_wm_reset, as(x21, input)) {   /* ldp x8, x9, [x21] */
    if (!wm_resetting) return;
    uint8_t *in = (uint8_t *)GP(input);
    const float frames = 3600.0f;   /* (two minutes: past the slowest palette speed, 300 frames) */
    in[0] = 1, in[0x1c] = 1;        /* (WorldEnvState.isReset; its frame's jumpsLight) */
    memcpy(in + 0x20, &frames, 4);  /* (the frame's frames, of 1/30 s) */
}

/* While frozen, the counters and the stack bytes a frame takes from what ran before it, so that the frozen world draws
   the same frame each time (DEVIATION(world-freeze)):
   - the foliage's frame count (FoliageCullContext +0x2a40, the foliage block's FrameCount, which its shaders sway the
     plants by): cull_frame_begin adds one each frame; held, it adds one to the count of the freeze's first frame, so
     each frozen frame is the one the game drew after the freeze. Taken in its caller (the virtual f_805879d0, x0 the
     context), which libs' port and the game's body (debug.orig) both pass through;
   - the game's stack images it uploads whole with bytes it never writes (no value of theirs is the game's; libs'
     ports write 0 there, as libs' blocks_ssao_view and ubo_view_small_block_write do): ubo_shadow_cascade_write's
     camera-block m25 (0x4b0 bytes at sp+0x88, the local lights' 14 entries of 0x40 at +0x170 written only for the
     lights there); zeroed at its prologue's end */
PATCH_AT(0x805879d4, word(0xaa0203e1), before, none, hos_oot_freeze_foliage, as(x0, ctx)) {   /* mov x1, x2 */
    static int held_valid;
    static uint32_t held;
    uint32_t *count = (uint32_t *)GP(ctx + 0x2a40);
    if (!frozen) held_valid = 0;
    else if (!held_valid) held = *count, held_valid = 1;
    else *count = held;
}
PATCH_AT(0x80425980, word(0xb0024428), before, none, hos_oot_freeze_m25, sp) {   /* adrp x8, ... (after sub sp, sp, #0x540) */
    if (frozen) memset(GP(sp + 0x88), 0, 0x4b0);
}
/* While frozen, the pre-actor display set's timer (actor_preactor_traverse_update, G+0xd0: one less each frame, then at
   0 the display set again from G+0xd4, 300: docs/graphics/pre-actor.md "When the display set updates"), held: each
   update composes the instance records into the other of the manager's two buffers (f_80ed6f00), whose instances' shape
   blocks hold the serials of their own making (0x2cf8 apart in kokiri's instanced models: the shape block's +0x4c), so
   the frame drawn changed every 301 presents with or without a freeze. Held too while the system task's clocks are held
   for an early freeze to come: it counts from the display set's last update in the load (kokiri: its first frames, 194
   frames before the freeze in a quiet run), so a load that took 110 frames more under a loaded PC let it run out 3 frames
   before the freeze, and the frozen frames drew another display set */
PATCH_AT(0x8036c8b0, word(0x1e202008), before, s0, hos_oot_freeze_preactor_timer, as(s0, timer), as(x19, g)) {   /* fcmp s0, #0.0 (after the fadd of -1) */
    return frozen || clocks_held ? *(const float *)GP(g + 0xd0) : timer;
}

/* While frozen, the physics is held as the game's own pauses hold it. module_calc merges what each pause holds
   (GamePause, LoadingPause, ...) into one set (the module's +0x480: 128 bits, a bit for each group, then a table from the
   hash of a group's name to its bit) and hands it to the physics with the frame's step (f_83b89870), then to the frame's
   jobs. A held physics keeps its last step, and its worlds take in added and removed bodies and do not step
   (f_806a4140, f_806a4570). A step of 0 is no pause to Havok: the worlds went on stepping by it with 1/step = inf, and
   the first moving step after the freeze crashed in the contact solver (f_8177b2a0, a wild read). The set is made anew
   after it was handed over, so the bit is set where it is made and where it is used (DEVIATION(world-freeze)) */
typedef struct __attribute__((may_alias)) {
    uint32_t bits[4];
    uint64_t names;   /* (HoldNames) */
} HoldSet;
typedef struct __attribute__((may_alias)) {
    uint64_t names, bits;   /* (uint32_t[size], by the hash modulo the size, then the next; 0 is free; uint8_t[size]) */
    uint32_t count, size;
} HoldNames;
enum { HOLD_PHYSICS = 0x51897502 };
PATCH_AT(0x80706de0, word(0x91120261), before, none, hos_oot_freeze_physics, as(x19, module)) {   /* add x1, x19, #0x480 */
    HoldSet *set = GUEST(HoldSet, module + 0x480);
    if (!frozen || !set->names) return;
    const HoldNames *names = GUEST(HoldNames, set->names);
    if (!names->names || !names->bits) return;
    for (uint32_t n = 0; n < names->size; ++n) {
        const uint32_t at = (HOLD_PHYSICS % names->size + n) % names->size;
        const uint32_t name = ((const uint32_t *)GP(names->names))[at];
        if (!name) return;
        if (name != HOLD_PHYSICS) continue;
        const uint8_t bit = ((const uint8_t *)GP(names->bits))[at];
        set->bits[bit >> 5] |= 1u << (bit & 31);
        return;
    }
}
PATCH_AT_SITE(0x80707100, word(0x91120261), before, none, hos_oot_freeze_physics, as(x19, module));   /* add x1, x19, #0x480 */
PATCH_AT_SITE(0x807070c4, word(0xb9048e6b), after, none, hos_oot_freeze_physics, as(x19, module));    /* str w11, [x19, #0x48c] */
PATCH_AT_SITE(0x80707350, word(0xb9048e6b), after, none, hos_oot_freeze_physics, as(x19, module));    /* str w11, [x19, #0x48c] */

/* The player camera's update by a step of 0 (its input's +8: each frozen frame, and the first frame after a freeze) is
   left out. It divides by the step: the speeds it keeps became NaN (0 * inf), and the main view, which takes over no
   NaN (f_8072b580), stood still for the rest of the run after a freeze (DEVIATION(world-freeze)) */
PATCH_FUNC(0x80644c80, word(0xd503237f), body(0x7c1faf359af54b78), aapcs, none, hos_oot_freeze_camera, orig, as(x0, camera), as(x1, input)) {
    if (*(const float *)GP(input + 8) != 0.0f) guest_orig(orig, camera, input);
}

/* While the system task's clocks are held for an early freeze to come, the vfx groups' steps (vfx_step_write: group 1
   the frame ratio, groups 0 and 2 and the system's last group the core record's step) are 0, so that every emitter made
   before the freeze's last frames has run the same frames at it (DEVIATION(world-freeze)) */
PATCH_AT(0x82beeaac, word(0xbd142501), before, s1, hos_oot_freeze_vfx_step_1, as(s1, step)) {   /* str s1, [x8, #0x1424] */
    return clocks_held ? 0.0f : step;
}
PATCH_AT(0x82beeabc, word(0x1e201c49), after, s9, hos_oot_freeze_vfx_step, as(s9, step)) {   /* fcsel s9, s2, s0, ne */
    return clocks_held ? 0.0f : step;
}
/* While the system task's clocks are held for an early freeze to come, the terrain's time (tera's system +0x928, in
   frames: f_80524130 adds its step, 1, each update its caller does not mark paused; the view blocks' Phase is made from
   it, the 5024-byte block's +0x70) does not go on: it counts from the load's first frames, whose number differs from
   run to run. Taken one step back before the add, which then leaves it as it was (whole frames: exact)
   (DEVIATION(world-freeze)) */
PATCH_AT(0x805241c0, word(0xfd449661), before, none, hos_oot_freeze_tera_time, as(x19, sys), as(s8, step)) {   /* ldr d1, [x19, #0x928] */
    if (clocks_held) *(double *)GP(sys + 0x928) -= step;
}

/* f_80706be0's divide, which also tells the host its x19 (the module with the game clock) */
PATCH_AT(0x80706cc4, word(0x1e201828), after, s8, hos_oot_frame_step_probe, as(s1, base), as(s8, quotient), as(x19, module)) {   /* fdiv s8, s1, s0 */
    hos_step_probe = module;
    return frame_step(base, quotient);
}

/* f_83b7c710: the movie player's count after its add of one: that one is the frames' time instead */
PATCH_AT(0x83b7c7c8, word(0x11000508), after, w8, hos_oot_movie_count, as(w8, count), as(x20, player)) { return count - 1 + hos_movie_frames(player); }

/* f_80b1e140, a text pane's letter animation, on the edge past its hidden / no-text checks: the time (s0) that moves
   the letters' clock and the pauses' timer, times the text_speed setting (hos_text_scale, 1.0 as shipped; the
   auto-advance timer before keeps the game's time) */
PATCH_AT(0x80b1e1bc, word(0x37201528), before, s0, hos_oot_text_time, as(s0, time)) {   /* tbnz w8, #4 */
    extern volatile float hos_text_scale;
    const float k = hos_text_scale;
    return k != 1.0f ? time * k : time;
}

/* ---- output size */

/* the frame's width (0) or height (1): the window's when the frame follows it (game_frame_size), else the widescreen
   picture's (runtime/hos_main.c), else the output's */
static volatile uint64_t frame_size;   /* (width | height << 32; 0: the frame does not follow the window) */
static uint32_t picture_size(int height) {
    extern volatile uint64_t hos_wide_out;
    const uint64_t f = frame_size, w = f ? f : hos_wide_out;
    return w ? (uint32_t)(height ? w >> 32 : w) : hos_output_size(height);
}

/* libs' code asks for both (frame_spine.c) */
uint64_t oot_picture_size(void) { return (uint64_t)picture_size(1) << 32 | picture_size(0); }
uint64_t oot_window_frame_size(void) { return frame_size; }

/* nnMain's display size for the framework's create arg (width | height << 32, the pair the game stores at +20) */
PATCH_AT(0x81222ee4, word(0xf2c0b408), after, x8, hos_oot_output_size) { return hos_output_size(0) | (uint64_t)hos_output_size(1) << 32; }

/* f_810a7b70 (config: x20): the docked size list's first entry, 2560 x 1440, is the output size */
PATCH_AT(0x810a7b8c, word(0xaa0103f4), after, none, hos_oot_output_config, as(x20, config)) {   /* mov x20, x1 */
    OotDisplaySizeConfig *c = GUEST(OotDisplaySizeConfig, config);
    extern volatile uint64_t hos_wide_out;
    const uint64_t pic = hos_wide_out;
    const uint32_t pw = pic ? (uint32_t)pic : hos_output_size(0), ph = pic ? (uint32_t)(pic >> 32) : hos_output_size(1);
    if (pw != 2560 && c->docked_width == 2560) c->docked_width = pw, c->docked_height = ph;
}

/* ---- the render targets' pool */

/* the pool as shipped, for the scene's pixels at a 3D scale above 1.0 at boot (games/oot/patches/ndsr.c renders larger
   than the output then): a 3D scale of 2.0 at 2560 x 1440 left the game's allocator out of room in Kokiri Forest */
float hos_res_scale_at_boot(void);
uint64_t oot_shadow_pool_extra(void);   /* (graphics.c: what the boot shadow resolutions add) */
static uint64_t pool_shipped(void) {
    const float s = hos_res_scale_at_boot();
    return s > 1.0f ? ((uint64_t)(0x13100000ULL * s * s) + 0xfffff) & ~0xfffffULL : 0x13100000ULL;
}
/* the pool: the output's, plus what the boot shadow resolutions add (graphics.c: a full pool stops the game) */
static uint64_t pool_size(void) { return hos_rt_pool_size(pool_shipped()) + oot_shadow_pool_extra(); }
static uint64_t pool_growth(void) { return pool_size() - 0x13100000ULL; }

/* (game_hooks.h) the pool's whole growth over the shipped one comes on top of the console's memory: nninitStartup sizes the
   heap as total - used - 2802 MB (sys_nninit_startup), so the heap, which holds the grown Graphics heap, grows by as much,
   and the virtual-address heap's free figure (total - used, used counting the heap: runtime/hos_mem.c) stays the console's.
   (Before, only the part a 3D scale above 1.0 and the shadow resolutions add came on top, and the output's part came out
   of the heap's room: a 3D scale of 2.0 at a 2560 x 1440 frame did not fit) */
uint64_t game_memory_extra(void) { return pool_growth(); }

/* the system task (config), before its prepare reads it (libs' gsys::SystemTask::Prepare, which replaces f_836ce9d0, asks
   through frame_spine.c: where the game's code had a patch after its draw filter's copy): the pool's size as shipped,
   scaled */
void oot_rt_pool_config(uint64_t config) {
    OotGraphicsConfig *c = GUEST(OotGraphicsConfig, config);
    if (c->rt_pool_size == 0x13100000ULL) {
        c->rt_pool_size = pool_size();
        hos_log("graphics: render target pool %llu MB, of it %llu MB for the shadow resolutions",
                (unsigned long long)(c->rt_pool_size >> 20), (unsigned long long)(oot_shadow_pool_extra() >> 20));
    }
}

/* f_83b7b340: the Graphics heap's size (x0 before its BL) grown by the pool's growth */
PATCH_AT(0x83b7b438, word(0xaa1703e2), after, x0, hos_oot_rt_heap_size, as(x0, size)) {   /* mov x2, x23 (x0: the heap's size) */
    return size == 0x34900000ULL || size == 0x348ffe20ULL ? size + pool_growth() : size;
}

/* f_83b7b340: a module heap's use (x0 after its vtable +120) against its budget, budgets[index] (x21, x22): the Graphics
   heap's counts as the shipped one */
PATCH_AT(0x83b7b4dc, word(0xd63f0100), after, x0, hos_oot_rt_heap_use, as(x0, use), as(x21, budgets), as(x22, index)) {   /* blr x8 (returns the use) */
    const uint64_t budget = GUEST(GuestU64, budgets)[index], g = pool_growth();
    return (budget == 0x34900000ULL || budget == 0x348ffe20ULL) && use > g ? use - g : use;
}

/* f_80b72340: the heap of what the Graphics heap can still give (x0 before its BL) keeps its shipped size */
PATCH_AT(0x80b723a4, word(0x52800024), after, x0, hos_oot_rt_rest, as(x0, size)) {   /* mov w4, #1 (x0: the size) */
    const uint64_t g = pool_growth();
    return size > g ? size - g : size;
}

/* ---- the player's update: Link updated, with a map loading or an event playing or neither (runtime/scenario.c
   hos_player_update: bench's and a scenario's "in play"), and a scenario's command of the game's run there
   (oot_scenario.c), which calls guest code */

typedef struct __attribute__((may_alias)) { uint64_t vtable; uint8_t _0[616]; uint64_t components; } OotPlayerActor;
_Static_assert(offsetof(OotPlayerActor, components) == 624, "components");
typedef struct __attribute__((may_alias)) { uint8_t _0[800]; uint64_t movement; } OotPlayerComponents;
_Static_assert(offsetof(OotPlayerComponents, movement) == 800, "movement");
typedef struct __attribute__((may_alias)) { uint8_t _0[24]; uint64_t actor; } OotPlayerMovement;   /* (Link's actor at movement - 0x1d50) */
_Static_assert(offsetof(OotPlayerMovement, actor) == 24, "actor");
typedef struct __attribute__((may_alias)) { uint64_t vtable; uint8_t _0[8]; uint64_t resource; } OotLifeActor;
_Static_assert(offsetof(OotLifeActor, resource) == 16, "resource");
typedef struct __attribute__((may_alias)) { uint8_t _0[88]; char name[8]; } OotActorResource;   /* "Player" for Link */
_Static_assert(offsetof(OotActorResource, name) == 88, "name");
typedef struct __attribute__((may_alias)) {   /* GameDataMgr: its bools, as f_8022d9c0 (gamedata_get_bool) reads them */
    uint8_t _0[16];
    uint32_t bool_count;   /* +16 */
    uint8_t _1[4];
    uint64_t bools;        /* +24: entries of 24 bytes, the value at +22 */
    uint64_t table;        /* +32: (name hash, index) pairs, open addressing */
    uint8_t _2[4];
    uint32_t table_size;   /* +44 */
} OotGameDataMgr;
_Static_assert(offsetof(OotGameDataMgr, bool_count) == 16 && offsetof(OotGameDataMgr, bools) == 24 &&
               offsetof(OotGameDataMgr, table) == 32 && offsetof(OotGameDataMgr, table_size) == 44, "GameDataMgr");
typedef struct __attribute__((may_alias)) { uint32_t hash, index; } OotGameDataSlot;
typedef struct __attribute__((may_alias)) { uint8_t _0[22]; uint8_t value; uint8_t _1; } OotGameDataBool;
_Static_assert(sizeof(OotGameDataBool) == 24, "bool entry");
typedef struct __attribute__((may_alias)) { uint8_t _0[104]; uint64_t playing; } OotEventMgr;   /* +104: an event plays */
_Static_assert(offsetof(OotEventMgr, playing) == 104, "playing");

#define OOT_SEQUENCE_IS_LOADING_BANC 0xef2b60c2u   /* (MurMur3 of the bool's name) */

/* (a singleton: the image's variable that holds it, image_symbols.h) */
static uint64_t singleton(const uint64_t *holder) { return *holder; }

/* a GameData bool by its name's hash: -1 when not found */
static int gamedata_bool(uint32_t hash) {
    const uint64_t m = singleton(&g_oot_gamedata);
    if (!m || !hos_guest_range(m, sizeof(OotGameDataMgr))) return -1;
    const OotGameDataMgr *g = GUEST(OotGameDataMgr, m);
    const uint32_t size = g->table_size;
    if (!g->table || !size || !hos_guest_range(g->table, size * 8ULL)) return -1;
    const OotGameDataSlot *t = GUEST(OotGameDataSlot, g->table);
    for (uint32_t probe = 0, k = hash % size; probe < size; probe++, k = (k + 1) % size) {
        if (!t[k].hash) return -1;
        if (t[k].hash != hash) continue;
        if (t[k].index >= g->bool_count || !hos_guest_range(g->bools + t[k].index * 24ULL, 24)) return -1;
        return GUEST(OotGameDataBool, g->bools + t[k].index * 24ULL)->value & 1;
    }
    return -1;
}

/* (runtime/game_hooks.h) the game loads a map: GameData's Sequence.IsLoadingBanc (an input recording's reads in a load do
   not count) */
int game_loading(void) { return gamedata_bool(OOT_SEQUENCE_IS_LOADING_BANC) == 1; }

/* f_82c415e0, the player actor's movement step (x19 the actor): once a frame Link is updated */
void oot_scenario_player(uint64_t actor, uint64_t sp, int in_play);
PATCH_AT(0x82c41728, word(0xf9000bea), after, none, hos_oot_player_update, guest(computed), as(x19, actor), sp) {   /* str x10, [sp, #16] */
    (void)g;
    if (!hos_guest_range(actor, sizeof(OotPlayerActor)) || GUEST(OotPlayerActor, actor)->vtable != (uint64_t)(uintptr_t)g_player_actor_vtbl) return;
    const uint64_t comp = GUEST(OotPlayerActor, actor)->components;
    if (!hos_guest_range(comp, sizeof(OotPlayerComponents))) return;
    const uint64_t mv = GUEST(OotPlayerComponents, comp)->movement;
    if (mv < 0x1d50 || !hos_guest_range(mv, sizeof(OotPlayerMovement)) || GUEST(OotPlayerMovement, mv)->actor != actor) return;
    const uint64_t link = mv - 0x1d50;
    if (!hos_guest_range(link, sizeof(OotLifeActor)) || GUEST(OotLifeActor, link)->vtable != (uint64_t)(uintptr_t)g_life_actor_vtbl) return;
    const uint64_t res = GUEST(OotLifeActor, link)->resource;   /* (other actors share the vtable: Link's resource is "Player") */
    if (!res || !hos_guest_range(res, sizeof(OotActorResource)) || memcmp(GUEST(OotActorResource, res)->name, "Player", 7)) return;
    const uint64_t ev = (uint64_t)(uintptr_t)hr_pEventManager;
    const int event = ev && hos_guest_range(ev, sizeof(OotEventMgr)) && GUEST(OotEventMgr, ev)->playing;
    const int loading = gamedata_bool(OOT_SEQUENCE_IS_LOADING_BANC) == 1;
    hos_player_update(loading, event);
    oot_scenario_player(actor, sp, !loading && !event);
}

/* ---- widescreen and ultrawide. The game draws a 2560x1440 picture whatever the screen and renders its scene at
   1920x1080; its cameras use a 16:9 ratio. With these rows (PATCH_AT declarations, runtime/patch.h) the picture takes the window's shape
   (the height stays the game's, the width grows on an ultrawide screen and shrinks on a 16:10 or 4:3 one), the main
   camera takes the picture's ratio, the HUD and menus keep their 16:9 shape in the middle of a wider picture (a narrower
   one: its whole width), pre-rendered movies play in that middle 16:9, and the picture a save keeps shows that middle
   16:9 (a narrower picture: its middle band, at the texture's shape). runtime/hos_main.c sets the globals from the window's
   shape, all 0 for a 16:9 window: the game as shipped.
   The sites come from NX2navi's recomp/patches-v111.txt, where they are credited to Ivan0xFF (MIT, "The matrix-update,
   UI and movie sites: Copyright (c) 2026 Ivan0xFF"); the picture and scene size sites are the same constants that file
   names; the save picture's site is the patches' own (issue 952). */

extern volatile uint64_t hos_wide_out, hos_wide_scene;
extern volatile float hos_wide_ratio, hos_wide_margin, hos_wide_squeeze;

/* f_8114c5e0, the frame's largest size by mode, from a table of 16:9 sizes ({2560, 1440} docked): as wide as the
   picture's shape at that height, so a wider picture's frame is not cut to 16:9's width */
PATCH_AT(0x8114c604, word(0xf8687928), after, x8, hos_oot_frame_max, as(x8, size)) {   /* ldr x8, [x9, x8, lsl #3] */
    const uint32_t w = (uint32_t)size, h = (uint32_t)(size >> 32), pw = picture_size(0), ph = picture_size(1);
    if (!ph || (uint64_t)pw * h <= (uint64_t)w * ph) return size;
    return (uint64_t)h << 32 | (uint32_t)((uint64_t)h * pw / ph);
}

/* runtime/hos_main.c (start), runtime/media/display_sdl.c (a settled resize): the game's frame is
   now w x h (the window's pixels, at most 3840 x 2160's count, at most the picture's size): the main camera, HUD and
   movies take its shape, and the game sizes its frame and targets again */
void game_frame_size(uint32_t w, uint32_t h, int start) {
    extern volatile uint64_t hos_wide_out;
    const uint64_t pic = hos_wide_out;
    if (!pic || w < 64 || h < 64 || (!start && !frame_size)) return;   /* (a frame that does not follow the window) */
    const double r = (double)w / h, game = 16.0 / 9.0;
    if ((double)w * h > 3840.0 * 2160.0) h = (uint32_t)sqrt(3840.0 * 2160.0 / r), w = (uint32_t)(h * r);
    if (w > (uint32_t)pic) w = (uint32_t)pic, h = (uint32_t)(w / r);
    if (h > (uint32_t)(pic >> 32)) h = (uint32_t)(pic >> 32), w = (uint32_t)(h * r);
    w &= ~7u, h &= ~7u;
    const float ratio = (float)w / (float)h;
    hos_wide_ratio = ratio;
    hos_wide_squeeze = (float)(ratio > game ? game / ratio : 1.0);   /* (a narrower frame: the HUD its whole width) */
    hos_wide_margin = (1.0f - hos_wide_squeeze) / 2.0f;
    frame_size = (uint64_t)h << 32 | w;
    __atomic_store_n(&frame_refresh, 1, __ATOMIC_RELEASE);
    hos_log("frame: %ux%u, camera ratio %.4f, HUD and movies in the middle %.1f%%", w, h, (double)ratio, hos_wide_squeeze * 100.0);
}

/* the picture's {2560, 1440} (width | height << 32 in x8, just built by mov + movk): the window's shape at the game's height */
PATCH_AT(0x81222ee4, word(0xf2c0b408), after, x8, hos_oot_wide_out, as(x8, size)) { const uint64_t s = hos_wide_out; return s ? s : size; }
PATCH_AT_SITE(0x832139f8, word(0xf2c0b408), after, x8, hos_oot_wide_out, x8);   /* likewise, the display settings */
/* the scene the upscaler takes in, {1920, 1080}, likewise */
PATCH_AT(0x83213a04, word(0xf2c08708), after, x8, hos_oot_wide_scene, as(x8, size)) { const uint64_t s = hos_wide_scene; return s ? s : size; }

/* f_804e48c0 (camera_view_loop), the main camera's ratio just loaded, which it copies to its projection's aspect
   ([[x19 + 0x18] + 0x10] + 0xb0, read by the projection's matrix update and culling): when it is 16:9 (within 0.01), the
   picture's. Only this camera is widened; other perspective projections keep their 16:9 */
PATCH_AT(0x804e5334, word(0xbd414260), after, s0, hos_oot_wide_ratio, as(s0, ratio)) {   /* ldr s0, [x19, #0x140] */
    const float w = hos_wide_ratio, d = ratio - 16.0f / 9.0f;
    return w > 0.0f && d <= 0.01f && d >= -0.01f ? w : ratio;
}

/* the movie layer's draw: its viewport in its frame (x29 - 40), min x at +8 and max x at +16 */
typedef struct __attribute__((may_alias)) {
    uint8_t _0[8];
    float min_x;   /* +8 (x29 - 32) */
    uint8_t _1[4];
    float max_x;   /* +16 (x29 - 24) */
} OotMovieViewport;
_Static_assert(offsetof(OotMovieViewport, min_x) == 8 && offsetof(OotMovieViewport, max_x) == 16, "viewport");

/* movies in the middle 16:9 of a wider picture: the viewport narrowed by the margin on each side */
PATCH_AT(0x83b7c758, word(0xa941a269), after, none, hos_oot_wide_movie, as(x29, frame)) {   /* ldp x9, x8, [x19, #0x18] */
    const float m = hos_wide_margin;
    if (!(m > 0.0f)) return;
    OotMovieViewport *v = GUEST(OotMovieViewport, frame - 40);
    const float in = (v->max_x - v->min_x) * m;
    v->min_x += in, v->max_x -= in;
}

/* the 2D canvas setup's projection rows, just loaded (ldp q1, q4, [x2]; the canvas in x0, its screen 0x1b8 before it):
   the UI's full-screen orthographic projection (a 3840x2160 grid: q1 lane 0 2/3840, q4 lane 1 2/2160) gets its first
   row squeezed on a frame wider than 16:9 and its second on a narrower one, so the HUD keeps its 16:9 shape in the
   middle of any frame; the screens whose UI keeps the whole picture (the item-wheel and pause / system menu
   backgrounds redraw a capture of it; the event and loading fades cover it) are left alone, by their screen's vtable */
static const uint64_t *const oot_keep_vtables[] = {g_84c0d098, g_84c04fb0, g_84c061c8, g_84c07b30};
static volatile int64_t hud_n[4];   /* (canvas setups seen, squeezed, kept whole by their screen, canvases rescaled) */
static int hud_squeezed(uint64_t canvas, const void *q1, const void *q4) {   /* the UI's full-screen projection, not kept whole */
    float m00, m11;
    memcpy(&m00, q1, 4);
    memcpy(&m11, (const uint8_t *)q4 + 4, 4);
    if (m00 != 2.0f / 3840.0f || m11 != 2.0f / 2160.0f || !hos_guest_range(canvas - 0x1b8, 8)) return 0;
    const uint64_t vt = *(const uint64_t *)GP(canvas - 0x1b8);
    for (size_t k = 0; k < sizeof oot_keep_vtables / sizeof *oot_keep_vtables; k++)
        if (vt == (uint64_t)(uintptr_t)oot_keep_vtables[k]) return 0;
    return 1;
}
static void scale_row(void *q, float k) {
    float row[4];
    memcpy(row, q, 16);
    for (int i = 0; i < 4; i++) row[i] *= k;
    memcpy(q, row, 16);
}
static float hud_x(void) { const float s = hos_wide_squeeze; return s > 0.0f && s < 1.0f ? s : 1.0f; }
static float hud_y(void) { const float r = hos_wide_ratio, game = 16.0f / 9.0f; return r > 0.0f && r < game ? r / game : 1.0f; }

/* The canvases set up once with the squeeze of their time (the setup runs when a screen is made, not every frame):
   their matrices are scaled again in the frame the game sizes its frame again. A canvas is known by its address and its screen's
   vtable; one whose screen is gone (another vtable there) is dropped */
enum { HUD_CANVASES = 256 };
static struct { uint64_t canvas, vt; float x, y; } hud_canvas[HUD_CANVASES];
static os_mutex hud_lock = OS_MUTEX_INIT;
static void hud_note(uint64_t canvas, int axis, float k) {
    const uint64_t vt = *(const uint64_t *)GP(canvas - 0x1b8);
    os_mutex_lock(&hud_lock);
    int free_slot = -1, i = 0;
    for (; i < HUD_CANVASES; i++) {
        if (hud_canvas[i].canvas == canvas) break;
        if (!hud_canvas[i].canvas && free_slot < 0) free_slot = i;
    }
    if (i == HUD_CANVASES && free_slot >= 0) i = free_slot, hud_canvas[i].canvas = canvas, hud_canvas[i].x = hud_canvas[i].y = 1.0f;
    if (i < HUD_CANVASES) {
        hud_canvas[i].vt = vt;
        if (axis) hud_canvas[i].y = k; else hud_canvas[i].x = k;
    }
    os_mutex_unlock(&hud_lock);
}
/* (hos_oot_scene_mode, when a resize sizes the frame again) each noted canvas's matrices (+8, and +72 its copy with the y row negated: 4x4 stored by
   columns, the x row at floats 0, 4, 8, 12, the y row at 1, 5, 9, 13) scaled from the squeeze they have to the frame's */
static void hud_reanchor(void);
static void hud_rescale(void) {
    const float x = hud_x(), y = hud_y();
    os_mutex_lock(&hud_lock);
    for (int i = 0; i < HUD_CANVASES; i++) {
        const uint64_t c = hud_canvas[i].canvas;
        if (!c) continue;
        if (!hos_guest_range(c - 0x1b8, 0x1b8 + 136) || *(const uint64_t *)GP(c - 0x1b8) != hud_canvas[i].vt) {
            hud_canvas[i].canvas = 0;
            continue;
        }
        const float kx = x / hud_canvas[i].x, ky = y / hud_canvas[i].y;
        for (int block = 0; block < 2; block++) {
            float *m = (float *)GP(c + 8 + block * 64);
            for (int col = 0; col < 4; col++) m[col * 4] *= kx, m[col * 4 + 1] *= ky;
        }
        hud_canvas[i].x = x, hud_canvas[i].y = y;
        __atomic_fetch_add(&hud_n[3], 1, __ATOMIC_RELAXED);
    }
    hud_reanchor();
    os_mutex_unlock(&hud_lock);
}

/* the projection's first row (q1): squeezed on a frame wider than 16:9 */
PATCH_AT(0x80794368, word(0xad401041), after, q1, hos_oot_wide_hud, as(x0, canvas), q1, q4) {
    __atomic_fetch_add(&hud_n[0], 1, __ATOMIC_RELAXED);
    if (!hud_squeezed(canvas, &q1, &q4)) { __atomic_fetch_add(&hud_n[2], 1, __ATOMIC_RELAXED); return q1; }
    __atomic_fetch_add(&hud_n[1], 1, __ATOMIC_RELAXED);
    const float k = hud_x();
    hud_note(canvas, 0, k);
    if (k != 1.0f) scale_row(&q1, k);
    return q1;
}
/* its second row (q4): squeezed on a frame narrower than 16:9, so the HUD keeps its shape in a band across the middle */
PATCH_AT(0x80794368, word(0xad401041), after, q4, hos_oot_tall_hud, as(x0, canvas), q1, q4) {
    float probe[4];
    memcpy(probe, &q1, 16);
    probe[0] = 2.0f / 3840.0f;   /* (the check sees the game's first row whichever row runs first) */
    if (!hud_squeezed(canvas, probe, &q4)) return q4;
    const float k = hud_y();
    hud_note(canvas, 1, k);
    if (k != 1.0f) scale_row(&q4, k);
    return q4;
}
/* The HUD's corners at the window's edges. The layouts (UI/Layout2Archive, Nintendo.Ui) have no anchors: each pane sits
   at a fixed offset from the middle of the 3840 x 2160 grid, and the HUD's corner groups are nodes placed at the grid's
   corners. In a canvas wider or taller than 16:9 those nodes are moved out by the extra half width or height, so
   their panes keep their size and sit at the window's edges. The pane builder (f_81549620) copies a pane's translate
   from its record; that copy gets the offset, and a resize moves the panes by the change (hud_rescale). The minimap's
   nodes are moved through their parents, which the game's code neither reads nor sets (it places the map's icons from
   the map and pattern nodes below them, and an icon offset there was carried into the pause menu's map): the minimap's
   art and edges by N_MiniMap_00, the icons, one tree for the minimap and the pause menu's map, by N_Common_00, each
   frame while the minimap is shown and the pause menu's map is not */
typedef struct __attribute__((may_alias)) {
    uint8_t _0[0x18];
    uint64_t name;    /* +0x18: the layout's name ("PlayerStatus_00") */
    uint64_t names;   /* +0x20: its panes' names, by index */
    uint8_t _1[0x38 - 0x28];
    uint32_t count;   /* +0x38: its panes */
} OotLayoutRes;
typedef struct __attribute__((may_alias)) {
    uint32_t changed, watched;   /* +0, +4: the changes seen, the changes looked for (bit 6: the translate) */
    uint8_t _0[0x18 - 8];
    uint64_t layout;             /* +0x18 */
    uint8_t _1[0x6c - 0x20];
    float x, y;                  /* +0x6c, +0x70: the translate */
    uint8_t _2[0xa8 - 0x74];
    uint32_t flags;              /* +0xa8: bit 0, shown */
} OotPane;
typedef struct __attribute__((may_alias)) {
    uint8_t _0[0xf8];
    uint64_t res;     /* +0xf8: its OotLayoutRes */
    uint64_t panes;   /* +0x100: its panes, 0xb0 bytes each */
} OotLayout;
_Static_assert(offsetof(OotLayoutRes, names) == 0x20 && offsetof(OotLayoutRes, count) == 0x38 && offsetof(OotPane, x) == 0x6c &&
               offsetof(OotPane, flags) == 0xa8 && offsetof(OotLayout, panes) == 0x100, "ui");
enum { OOT_PANE_SIZE = 0xb0 };

/* (layout, pane, side: x -1 left / +1 right, y -1 bottom / +1 top; shown, hidden, either may be none: the pane is moved
   only while the layout's pane shown is shown and its pane hidden is not) */
static const struct { const char *layout, *pane; signed char x, y; const char *shown, *hidden; } hud_anchors[] = {
    {"PlayerStatus_00", "N_ScaleL_00", -1, 1},               /* hearts, magic, the d-pad guide */
    {"PlayerStatus_00", "N_ScaleR_00", 1, 1},                /* the item buttons */
    {"PlayerStatus_00", "N_SubItemBaseFishing_00", 1, 1},
    {"PlayerStatus_00", "N_VRS_00", 1, 1},
    {"MapMenu_00", "N_MiniMap_00", 1, -1, 0, "N_LocalMap_00"},      /* the minimap, its edges */
    {"MapMenu_00", "N_MiniMapCap_00", 1, -1, 0, "N_LocalMap_00"},   /* (its edges' captures) */
    {"MapMenu_00", "N_EventEndIn_01", 1, -1, 0, "N_LocalMap_00"},   /* its frame and floor */
    {"MapMenu_00", "N_VRS_00", 1, -1},
    {"MapMenu_00", "N_Common_00", 1, -1, "N_MiniMap_00", "N_LocalMap_00"},   /* the map's icons, on the minimap */
    {"SaveLoadIcon_00", "N_InOut_00", -1, -1},
};
enum { HUD_PANES = 256 };
static struct {
    uint64_t pane, layout, res;
    uint32_t index;
    int anchor;     /* (its hud_anchors row) */
    float dx, dy;   /* the offset it has */
    uint64_t shown, hidden;   /* (its gate panes) */
} hud_pane[HUD_PANES];
static float hud_dx(void) { return 1920.0f / hud_x() - 1920.0f; }
static float hud_dy(void) { return 1080.0f / hud_y() - 1080.0f; }
static const char *guest_str(uint64_t a) { return a && hos_guest_range(a, 64) ? (const char *)GP(a) : ""; }

/* (its lock held) an anchored pane, or NULL when its layout is gone (its pane array, record or index not the noted
   ones): then dropped */
static OotPane *hud_pane_live(int i) {
    const uint64_t p = hud_pane[i].pane;
    if (!p) return NULL;
    const OotLayout *l = hos_guest_range(hud_pane[i].layout, sizeof(OotLayout)) ? GUEST(OotLayout, hud_pane[i].layout) : NULL;
    if (!hos_guest_range(p, OOT_PANE_SIZE) || !l || GUEST(OotPane, p)->layout != hud_pane[i].layout ||
        l->res != hud_pane[i].res || l->panes + (uint64_t)hud_pane[i].index * OOT_PANE_SIZE != p) {
        hud_pane[i].pane = 0;
        return NULL;
    }
    return GUEST(OotPane, p);
}

/* the pane builder (pane x19, its layout's record x27, its index x21), the translate in d0 about to be stored */
PATCH_AT(0x81549918, word(0xfc06c260), before, q0, hos_oot_hud_anchor, as(x19, pane), as(x27, res), as(x21, index), as(q0, t)) {   /* stur d0, [x19, #0x6c] */
    const OotLayoutRes *r = GUEST(OotLayoutRes, res);
    const char *layout = guest_str(r->name);
    for (int k = 0; k < (int)(sizeof hud_anchors / sizeof *hud_anchors); k++) {
        if (strcmp(layout, hud_anchors[k].layout)) continue;
        if (!hos_guest_range(r->names + 8 * (uint32_t)index, 8)) return t;
        if (strcmp(guest_str(*(const uint64_t *)GP(r->names + 8 * (uint32_t)index)), hud_anchors[k].pane)) continue;
        float xy[2];
        memcpy(xy, &t, 8);
        os_mutex_lock(&hud_lock);
        const int gated = hud_anchors[k].shown || hud_anchors[k].hidden;
        const float dx = gated ? 0.0f : hud_dx() * hud_anchors[k].x, dy = gated ? 0.0f : hud_dy() * hud_anchors[k].y;
        int slot = -1;   /* (its own, or a free one: a pane whose layout is gone frees its own) */
        for (int i = 0; i < HUD_PANES && slot < 0; i++)
            if (hud_pane[i].pane == pane || !hud_pane_live(i)) slot = i;
        if (slot >= 0) {
            const uint64_t l = GUEST(OotPane, pane)->layout;
            hud_pane[slot].pane = pane, hud_pane[slot].layout = l, hud_pane[slot].index = (uint32_t)index;
            hud_pane[slot].res = hos_guest_range(l, sizeof(OotLayout)) ? GUEST(OotLayout, l)->res : 0;
            hud_pane[slot].anchor = k, hud_pane[slot].dx = dx, hud_pane[slot].dy = dy;
            hud_pane[slot].shown = hud_pane[slot].hidden = 0;
            for (uint32_t j = 0; gated && j < r->count && hos_guest_range(r->names + 8 * j, 8); j++) {
                const char *name = guest_str(*(const uint64_t *)GP(r->names + 8 * j));
                const uint64_t at = GUEST(OotLayout, l)->panes + (uint64_t)j * OOT_PANE_SIZE;
                if (hud_anchors[k].shown && !strcmp(name, hud_anchors[k].shown)) hud_pane[slot].shown = at;
                if (hud_anchors[k].hidden && !strcmp(name, hud_anchors[k].hidden)) hud_pane[slot].hidden = at;
            }
            xy[0] += dx, xy[1] += dy;
        }
        os_mutex_unlock(&hud_lock);
        memcpy(&t, xy, 8);
        return t;
    }
    return t;
}

/* (its lock held) a pane moved to the frame's offset (a gated one: to none while its gates say no) */
static int hud_shown(uint64_t p) { return hos_guest_range(p, OOT_PANE_SIZE) && (GUEST(OotPane, p)->flags & 1); }
static void hud_pane_place(int i, OotPane *pane) {
    const int k = hud_pane[i].anchor;
    float nx = hud_dx() * hud_anchors[k].x, ny = hud_dy() * hud_anchors[k].y;
    if ((hud_anchors[k].shown && !hud_shown(hud_pane[i].shown)) || (hud_anchors[k].hidden && hud_shown(hud_pane[i].hidden)))
        nx = ny = 0.0f;
    if (nx == hud_pane[i].dx && ny == hud_pane[i].dy) return;
    pane->x += nx - hud_pane[i].dx, pane->y += ny - hud_pane[i].dy;
    pane->changed |= pane->watched & 0x40;
    hud_pane[i].dx = nx, hud_pane[i].dy = ny;
}

/* (hud_rescale, its lock held) every anchored pane given the new offset */
static void hud_reanchor(void) {
    for (int i = 0; i < HUD_PANES; i++) {
        OotPane *pane = hud_pane_live(i);
        if (pane) hud_pane_place(i, pane);
    }
}

/* (each frame, on the game's thread) the gated panes placed by their gates */
static void hud_follow(void) {
    os_mutex_lock(&hud_lock);
    for (int i = 0; i < HUD_PANES; i++) {
        if (!hud_pane[i].pane || !(hud_anchors[hud_pane[i].anchor].shown || hud_anchors[hud_pane[i].anchor].hidden)) continue;
        OotPane *pane = hud_pane_live(i);
        if (pane) hud_pane_place(i, pane);
    }
    os_mutex_unlock(&hud_lock);
}

void hos_oot_hud_log(void) {
    hos_log("widescreen HUD: canvas setups %lld, squeezed %lld, kept whole %lld, rescaled at resizes %lld (since the start)",
            (long long)hud_n[0], (long long)hud_n[1], (long long)hud_n[2], (long long)hud_n[3]);
}

/* The save's picture (issue 952): the pause menu draws the whole picture into a 543 x 306 texture, the save's JPEG,
   through the game's viewport-and-scissor helper (f_802a46e0: SetScissor, then SetViewport(x, y, w, h) in w1-w4, called
   by blr x8 after ldr x8, [x8]). Wider than 16:9 the whole picture was squeezed into it: that one viewport is made wider
   than the texture by the picture's ratio over 16:9, centred, so the middle 16:9 fills the texture (the scissor keeps
   the texture's), as a 16:9 window would show. Narrower than 16:9 (4:3, 16:10) it is made taller instead, by 16:9 over
   the picture's ratio: the picture's middle band fills the texture at its own shape, neither squeezed nor with bars. */
void hos_oot_save_picture_viewport(int32_t *x, int32_t *y, uint32_t *width, uint32_t *height) {
    const float r = hos_wide_ratio;
    if (!(r > 0.0f) || *x != 0 || *y != 0 || *width != 543 || *height != 306) return;
    if (r > 16.0f / 9.0f) {
        const int w = (int)(543.0f * r / (16.0f / 9.0f) + 0.5f);
        *x = (543 - w) / 2, *width = (uint32_t)w;
    } else {
        const int h = (int)(306.0f * (16.0f / 9.0f) / r + 0.5f);
        *y = (306 - h) / 2, *height = (uint32_t)h;
    }
}

/* ---- the actor singleton's per-core rings (singleton at 0x84c9e890; ring k at +0x20 + k * 0x30: buffer +0x10,
   capacity +0x18, head +0x1c, count +0x20). The game pushes and pops them without a lock or atomics, indexed by
   GetCurrentCoreNumber, so they are safe only while one thread per core number ever writes each ring. Every push and
   pop site (its PATCH_AT_SITE declarations) calls hos_oot_ring_write with the ring's address. The first
   writer of a ring is its owner (logged: "ring owner: ring N is A's"); a different thread writing it is logged once
   per (ring, thread): "ring owner: ring N pushed by A and B (pc P)". Always on: on the owner's writes, a guest load
   of the singleton, a relaxed add and a compare. */
enum { OOT_RINGS = 7 };
static struct {
    HosThread *volatile owner;
    volatile int64_t pushes, pops;
    HosThread *volatile others[4];
    char pad[64 - 7 * 8];
} rings[OOT_RINGS];
static volatile int64_t ring_conflicts;

PATCH_AT(0x8004c820, word(0xb9002128), after, none, hos_oot_ring_write, as(x9, elem), as(k(0), pop), as(k(0x8004c820), pc)) {
    const uint64_t obj = (uint64_t)(uintptr_t)hr_pFrameTimer;
    const uint64_t k = (elem - obj - 0x20) / 0x30;
    if (!obj || elem < obj + 0x20 || k >= OOT_RINGS) return;
    HosThread *self = hos_self();
    __atomic_fetch_add(pop ? &rings[k].pops : &rings[k].pushes, 1, __ATOMIC_RELAXED);
    HosThread *owner = __atomic_load_n(&rings[k].owner, __ATOMIC_RELAXED);
    if (owner == self) return;
    if (!owner && __atomic_compare_exchange_n(&rings[k].owner, &owner, self, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
        hos_log("ring owner: ring %d is %s's (pc %#x)", (int)k, hos_thread_name(self), (unsigned)pc);
        return;
    }
    for (int i = 0; i < 4; i++) {   /* (once per (ring, thread)) */
        HosThread *seen = __atomic_load_n(&rings[k].others[i], __ATOMIC_RELAXED);
        if (seen == self) return;
        if (!seen && __atomic_compare_exchange_n(&rings[k].others[i], &seen, self, 0, __ATOMIC_RELAXED,
                                                 __ATOMIC_RELAXED))
            break;
        if (seen == self) return;
    }
    __atomic_fetch_add(&ring_conflicts, 1, __ATOMIC_RELAXED);
    hos_log("ring owner: ring %d %s by %s and %s (pc %#x)", (int)k, pop ? "popped" : "pushed",
            hos_thread_name(owner), hos_thread_name(self), (unsigned)pc);
}
PATCH_AT_SITE(0x800b0b1c, word(0xb9002128), after, none, hos_oot_ring_write, x9, k(0), k(0x800b0b1c));
PATCH_AT_SITE(0x800b4228, word(0xb900212b), after, none, hos_oot_ring_write, x9, k(0), k(0x800b4228));
PATCH_AT_SITE(0x800b7630, word(0xb9002128), after, none, hos_oot_ring_write, x9, k(0), k(0x800b7630));
PATCH_AT_SITE(0x8073a17c, word(0xb900212b), after, none, hos_oot_ring_write, x9, k(0), k(0x8073a17c));
PATCH_AT_SITE(0x83af6328, word(0xb9002128), after, none, hos_oot_ring_write, x9, k(0), k(0x83af6328));
PATCH_AT_SITE(0x83af5bb4, word(0xb9002128), after, none, hos_oot_ring_write, x9, k(0), k(0x83af5bb4));
PATCH_AT_SITE(0x8004c988, word(0xb9002109), after, none, hos_oot_ring_write, x8, k(1), k(0x8004c988));
PATCH_AT_SITE(0x800b0ca0, word(0xb9002109), after, none, hos_oot_ring_write, x8, k(1), k(0x800b0ca0));
PATCH_AT_SITE(0x800b4468, word(0xb900210a), after, none, hos_oot_ring_write, x8, k(1), k(0x800b4468));
PATCH_AT_SITE(0x800b787c, word(0xb900210a), after, none, hos_oot_ring_write, x8, k(1), k(0x800b787c));
PATCH_AT_SITE(0x8073c9d0, word(0xb900210a), after, none, hos_oot_ring_write, x8, k(1), k(0x8073c9d0));
PATCH_AT_SITE(0x83af6724, word(0xb900210a), after, none, hos_oot_ring_write, x8, k(1), k(0x83af6724));
PATCH_AT_SITE(0x83af5d9c, word(0xb900210a), after, none, hos_oot_ring_write, x8, k(1), k(0x83af5d9c));

/* (a bench run's end: who owns each ring, and its pushes and pops per present so far) */
void game_bench_report(void) {
    extern volatile int64_t hos_present_count;   /* (runtime/media/display_sdl.c) */
    const double frames = hos_present_count > 0 ? (double)hos_present_count : 1.0;
    char line[1024];
    int n = snprintf(line, sizeof line, "rings: second writers %lld;", (long long)ring_conflicts);
    for (int k = 0; k < OOT_RINGS && n < (int)sizeof line - 96; k++)
        n += snprintf(line + n, sizeof line - n, " %d %s %.1f+%.1f/frame;", k,
                      rings[k].owner ? hos_thread_name(rings[k].owner) : "-", rings[k].pushes / frames,
                      rings[k].pops / frames);
    hos_log("%s", line);
}
