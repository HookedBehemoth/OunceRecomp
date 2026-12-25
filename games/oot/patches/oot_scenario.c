/* Game patch: OoT's scenario commands (runtime/scenario.c passes on the commands it does not know; docs/testing.md
   "Drive a scene with a scenario"). Each is taken in the player's update (oot_probes.c hos_oot_player_update: x19 the
   player actor, sp the guest stack), so it runs on the thread that updates Link, between his steps, and answers there:

     where                        Link's position (the player actor's +0x31c)
     teleport <x> <y> <z>         Link moved with the game's collision bookkeeping: phys_cct_change_position on his
                                  character controller (the actor's components +0x50, +0x20, +0x10, +0x8; the
                                  controller's vtable 0x84c54f10, whose +0xe8 is that function)
     time <h>[:<mm>]              the time of day: world_set_time(world manager, seconds since midnight), as ExecuteWmSetTime
     equip <slot> <item>          the item on that equipment slot (Weapon, Shield, Armor, HeadArmor, Boot, HandArmor, ...),
                                  as f_833c4fa0 equips a hand armour (0x833c5eac..0x833c5ed4): GameData's
                                  PlayerStatus.Equip<slot> (the member's hash: MurmurHash3 of its name) set with
                                  gamedata_struct_set_string(GameData, &name, the status manager +0x3bc0, hash), then
                                  player_equip_reload(the status manager, 0) loads the slots again from PlayerStatus. Not
                                  checked: that the player owns the item (the pause menu offers only owned ones)
     effect <eset> [<x> <y> <z>]  an emitter set made by its name at that place (default: Link's position), as ELink
                                  starts an asset (elink_ptcl_asset_start, 0x8012e20c..0x8012e238): refused while the vfx
                                  system's byte +0x2288 has bit 0, made under its mutex +0x2290, in group 0 with no user
                                  data. The name is looked up in every loaded resource by vfx_eset_find_by_name; the
                                  create and the matrix are libs' (hr_host_spine_vfx_*, the PATCH_FUNCs of frame_spine.c)
     warp <banc> [<start>]        a map change as the entrance actors make it: the event Dm_SY_BancChangeGo requested with
                                  NextBanc, NextStartPos, BootEventName Dm_SY_BancChangeArrive and IsCheckAir false
                                  (docs/parked-patches.md "teleport and age"). Refused while a map loads or an event plays;
                                  answered once the request is made (wait_until in_play waits for the new map)
     terrain_free <share>         (test-only) the share of the terrain stream's memory under which the game frees released
                                  tiles (its stream manager's +0x7ebc, 0.1): near 1, each release leaves a hole, and the
                                  worker compacts the heap all the time (docs/direct/terrain-texels.md)
     freeze [early], unfreeze     (test-only) the world's two steps 0 from the next frame on, or the game's again: game
                                  logic runs but advances nothing, rendering goes on (oot_probes.c frame_step;
                                  deviations.tsv world-freeze); early [<n>]: from the frame after Link's n-th update in
                                  play in a row after a map load (10; the run's first load counts)

   Each answers through hos_scenario_answer; a command it does not know is answered as an error.

   The setting game.hour (H[:MM]) sets the time of day the same way, once, the first time the player is in play: a new
   game without its intro (tools/dump/make_chisel_overlay.py) starts at night, and its boot event, the only one that
   sets the clock, keeps the player in an event when it is cut down. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hos.h"
#include "patches.h"
#include "image_symbols.h"
#include "../../../hrhost/hr_host.h"

void nn_os_mutex_lock(void *mutex);   /* (libs/include/nn/os/os_SyncApi.h: a guest nn::os::MutexType) */
void nn_os_mutex_unlock(void *mutex);

/* (the game's functions, which libs replaces: nn::vfx::System::CreateEmitterSet and EmitterSet::SetMatrix) */
GUEST_FN(0x812ac220, none, vfx_system_eset_create_id, as(x8, void *, out), as(x0, uint64_t, system), as(w1, int32_t, res_id),
         as(w2, int32_t, set_id), as(w3, int32_t, group), as(x4, uint64_t, user_data));
GUEST_FN(0x8012ba70, none, vfx_eset_set_matrix, as(x0, uint64_t, eset), as(x1, const void *, matrix));
GUEST_FN(0x806d2530, none, phys_cct_change_position, as(x0, uint64_t, controller), as(x1, uint64_t, position));
GUEST_FN(0x834722d0, none, world_set_time, as(x0, uint64_t, world), as(w1, uint32_t, seconds));
GUEST_FN(0x80464840, none, gamedata_struct_set_string, as(x0, uint64_t, gamedata), as(x1, uint64_t, value_cell),
         as(x2, uint64_t, handle), as(w3, uint32_t, member));
GUEST_FN(0x80f401b0, none, player_equip_reload, as(x0, uint64_t, manager), as(w1, uint32_t, flags));
GUEST_FN(0x83756800, w0, vfx_eset_find_by_name, as(x0, uint64_t, unused), as(x1, uint64_t, system), as(x2, uint64_t, name),
         as(x3, uint64_t, resource_out), as(x4, uint64_t, eset_out));
GUEST_FN(0x80d99f10, none, event_make_arg, as(x0, uint64_t, arg));
GUEST_FN(0x802dc440, none, event_set_link, as(x0, uint64_t, link), as(x1, uint64_t, actor), as(x2, uint64_t, zero));
GUEST_FN(0x80d9a820, w0, event_request, as(x0, uint64_t, manager), as(x1, uint64_t, arg));
GUEST_FN(0x8022b6f0, none, event_release_link, as(x0, uint64_t, link));

#define POSITION 0x31c        /* (the player actor: Link's position, three floats) */
#define COMPONENTS 0x270      /* (the player actor: its components, oot_probes.c OotPlayerActor) */
#define EVENT_ARG_SIZE 0x1b20 /* (an EventRequestArg: what SeqOneShotRequestEvent reserves on its stack) */

/* (guest memory the commands hand the game: strings and cells that outlive the call; never freed) */
static uint64_t guest_text(int slot, const char *s) {
    static uint64_t area;
    if (!area) area = hos_sys_alloc(8 * 256, 16);
    const uint64_t at = area + (uint64_t)slot * 256;
    snprintf((char *)GP(at), 256, "%s", s);
    return at;
}

static int where(uint64_t actor) {
    const float *p = (const float *)GP(actor + POSITION);
    hos_scenario_answer(1, "Link at %.2f %.2f %.2f", (double)p[0], (double)p[1], (double)p[2]);
    return 1;
}

static int teleport(uint64_t actor, const char *args) {
    float to[3];
    if (sscanf(args, "%f %f %f", &to[0], &to[1], &to[2]) != 3) return 0;
    uint64_t c = G64(actor + COMPONENTS);
    static const unsigned hops[] = {0x50, 0x20, 0x10, 0x8};
    for (unsigned i = 0; i < 4 && c; i++) c = hos_guest_range(c + hops[i], 8) ? G64(c + hops[i]) : 0;
    if (!c || !hos_guest_range(c, 8) || G64(c) != (uint64_t)(uintptr_t)g_cct_vtbl) {
        hos_scenario_answer(0, "teleport: Link's character controller not found");
        return 1;
    }
    static uint64_t cell;
    if (!cell) cell = hos_sys_alloc(16, 16);
    memcpy(GP(cell), to, sizeof to);
    phys_cct_change_position(c, cell);
    hos_scenario_answer(1, "teleport: Link moved to %.2f %.2f %.2f", (double)to[0], (double)to[1], (double)to[2]);
    return 1;
}

/* the time of day from "H[:MM]": -1 for a malformed one, 0 with no world clock yet, else 1 (the clock set) */
static int clock_to(const char *text, unsigned *h, unsigned *m) {
    *m = 0;
    if (sscanf(text, "%u:%u", h, m) < 1 || *h > 23 || *m > 59) return -1;
    const uint64_t world = g_oot_world;
    if (!world || !hos_guest_range(world + 0x510, 8) || !G64(world + 0x510)) return 0;
    world_set_time(world, *h * 3600 + *m * 60);
    return 1;
}

static int terrain_free(const char *args) {
    float share;
    if (sscanf(args, "%f", &share) != 1 || !(share >= 0 && share <= 1)) return 0;
    const uint64_t streams = g_oot_terrain && hos_guest_range(g_oot_terrain + 0x80, 8) ? G64(g_oot_terrain + 0x80) : 0;
    if (!streams || !hos_guest_range(streams + 0x7ebc, 4)) {
        hos_scenario_answer(0, "terrain_free: no terrain stream");
        return 1;
    }
    memcpy((void *)(uintptr_t)(streams + 0x7ebc), &share, sizeof share);
    hos_scenario_answer(1, "terrain_free: %.3f", (double)share);
    return 1;
}

static int set_time(const char *args) {
    unsigned h, m;
    const int r = clock_to(args, &h, &m);
    if (r < 0) return 0;
    if (r) hos_scenario_answer(1, "time: %u:%02u", h, m);
    else hos_scenario_answer(0, "time: no world clock yet");
    return 1;
}

/* game.hour: once, the first time the player is in play */
static void start_hour(void) {
    static int done;
    if (done) return;
    done = 1;
    const char *s = setting_str(SET_GAME_HOUR);
    if (!s || !*s) return;
    unsigned h, m;
    const int r = clock_to(s, &h, &m);
    if (r < 0) hos_fatal(NULL, "game.hour %s: H[:MM] wanted (0-23, 00-59)", s);
    if (r) hos_log("game.hour: the time of day set to %u:%02u", h, m);
    else hos_log("game.hour %s: no world clock at the first update in play: not set", s);
}

static int equip(const char *args) {
    char slot[32], item[96], member[48];
    if (sscanf(args, "%31s %95s", slot, item) != 2) return 0;
    const uint64_t mgr = g_oot_player_status, data = g_oot_gamedata;
    if (!mgr || !data) {
        hos_scenario_answer(0, "equip: no player status yet");
        return 1;
    }
    const int n = snprintf(member, sizeof member, "Equip%s", slot);
    const uint64_t cell = guest_text(0, ""), name = guest_text(1, item);
    G64(cell) = name;
    gamedata_struct_set_string(data, cell, mgr + 0x3bc0, murmur3_32(member, (size_t)n, 0));
    player_equip_reload(mgr, 0);
    hos_scenario_answer(1, "equip: PlayerStatus.%s = %s", member, item);
    return 1;
}

static int effect(uint64_t actor, const char *args) {
    char name[128];
    float at[3];
    const int n = sscanf(args, "%127s %f %f %f", name, &at[0], &at[1], &at[2]);
    if (n != 1 && n != 4) return 0;
    if (n == 1) memcpy(at, GP(actor + POSITION), sizeof at);
    const uint64_t mgr = (uint64_t)(uintptr_t)hr_pVfxManager, system = mgr ? G64(mgr + 0x1030) : 0;
    if (!system) {
        hos_scenario_answer(0, "effect: no vfx system yet");
        return 1;
    }
    const uint64_t text = guest_text(5, name), ids = guest_text(6, "");
    if (!(vfx_eset_find_by_name(0, system, text, ids, ids + 4) & 1)) {
        hos_scenario_answer(0, "effect: no loaded resource has %s", name);
        return 1;
    }
    const int32_t res = (int32_t)G32(ids), id = (int32_t)G32(ids + 4);
    if (*(const uint8_t *)GP(system + 0x2288) & 1) {
        hos_scenario_answer(0, "effect: the vfx system takes no new sets now");
        return 1;
    }
    uint8_t handle[0x18] = {0};
    const float matrix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, at[0], at[1], at[2], 0};   /* (four columns) */
    nn_os_mutex_lock(GP(system + 0x2290));
    vfx_system_eset_create_id(handle, system, res, id, 0, 0);
    const int alive = hr_host_spine_vfx_handle_is_alive(handle) & 1;
    if (alive) vfx_eset_set_matrix(*(uint64_t *)handle, matrix);
    nn_os_mutex_unlock(GP(system + 0x2290));
    if (alive) hos_scenario_answer(1, "effect: %s (resource %d, set %d) at %.2f %.2f %.2f", name, res, id, (double)at[0], (double)at[1], (double)at[2]);
    else hos_scenario_answer(0, "effect: %s (resource %d, set %d) was not made", name, res, id);
    return 1;
}

static int warp(uint64_t actor, uint64_t sp, const char *args) {
    char banc[128] = "", start[128] = "";
    if (sscanf(args, "%127s %127s", banc, start) < 1) return 0;
    const uint64_t events = (uint64_t)(uintptr_t)hr_pEventManager;
    if (!events || G64(events + 104)) {
        hos_scenario_answer(0, "warp: an event plays (wait_until in_play first)");
        return 1;
    }
    const uint64_t next = guest_text(2, banc), pos = guest_text(3, start), boot = guest_text(4, "Dm_SY_BancChangeArrive");
    /* (the request on the guest stack below this frame, as SeqOneShotRequestEvent keeps it on its own) */
    const uint64_t arg = (sp - EVENT_ARG_SIZE - 0x100) & ~0xfULL;
    event_make_arg_sp(arg, arg);
    int ok = 1;
    {   /* the event's name: arg+6800 its buffer, arg+6808 the capacity */
        const char *event = "Dm_SY_BancChangeGo";
        const uint64_t buf = G64(arg + 6800);
        if (!buf || strlen(event) + 1 > G32(arg + 6808)) ok = 0;
        else memcpy(GP(buf), event, strlen(event) + 1);
    }
    /* the arguments: entries of 200 bytes at [arg+8] (capacity arg+0, count arg+16); an entry's +0 type (1 a string
       pointer, 4 a bool), +8 its name's buffer, +16 that buffer's size, +152 the value, as QueryBancChangeEventRequestArg
       (0x829df380) fills them */
    static const struct { const char *name; uint32_t type; } keys[] = {{"NextBanc", 1}, {"NextStartPos", 1}, {"BootEventName", 1}, {"IsCheckAir", 4}};
    const uint64_t values[] = {next, pos, boot, 0};
    for (unsigned i = 0; ok && i < 4; i++) {
        const uint32_t cap = G32(arg), count = G32(arg + 16);
        if (count >= cap) { ok = 0; break; }
        const uint64_t e = G64(arg + 8) + (uint64_t)count * 200, nb = G64(e + 8);
        if (!nb || strlen(keys[i].name) + 1 > G32(e + 16)) { ok = 0; break; }
        memcpy(GP(nb), keys[i].name, strlen(keys[i].name) + 1);
        if (keys[i].type == 4) *(uint8_t *)GP(e + 152) = (uint8_t)values[i];
        else G64(e + 152) = values[i];
        G32(e) = keys[i].type;
        G32(arg + 16) = count + 1;
    }
    uint32_t result = 0;
    if (ok) {
        event_set_link_sp(arg, arg + 0x1950, actor, 0);   /* (the starter, as OneShotEventMemberRequestEventByEventName sets it) */
        result = event_request_sp(arg, events, arg);
    }
    for (unsigned i = 0; i < 2; i++) {   /* (SeqOneShotRequestEvent's cleanup of the arg's two actor links) */
        const uint64_t link = arg + (i ? 0x1950 : 0x1968);
        G64(link) = (uint64_t)(uintptr_t)g_event_link_vtbl;
        event_release_link_sp(arg, link);
    }
    if (ok) hos_scenario_answer(1, "warp: %s%s%s requested (result %u)", banc, *start ? " at " : "", start, result);
    else hos_scenario_answer(0, "warp: the event request could not be built");
    return 1;
}

/* freeze, unfreeze: the world's steps 0 from the next frame on, or the game's again (oot_probes.c frame_step). freeze early
   [<n>]: from the frame after Link's n-th update in play in a row after a map load (10; the run's first load counts; a
   load or an event between starts the count again), so that two runs stand still before their game logic has run apart.
   The gsys system task's clocks (the scene clocks, the environment's wind, fog and caustics) count from the run's start,
   so their values at the freeze would follow the load's length: from the run's start until the last EARLY_CLOCKS of
   those updates their step is 0 (oot_probes.c hos_oot_freeze_task_step), so each run freezes with them EARLY_CLOCKS
   frames on. The default count leaves room for the load's arrival event, which starts 4 or 5 updates into play: one
   begun frozen never ends, and it starts the count again */
enum { EARLY_UPDATES = 10, EARLY_CLOCKS = 4 };
/* (1 armed, 2 counting Link's updates, 3 counting the clocks' frames; the updates to wait; those left; the frames left) */
static volatile int early_armed, early_wait, early_after, early_taken, early_frames;

/* (oot_probes.c, at a frame's start) whether the system task's clocks are held for an early freeze still to come */
int oot_freeze_early_clocks_held(void) {
    if (early_armed == 3) return 0;
    return early_armed || (!early_taken && hos_scenario_has("freeze early"));
}

/* (oot_probes.c, at a frame's start) whether an early freeze is still to come: from the run's start until it is taken */
int oot_freeze_early_pending(void) {
    return early_armed || (!early_taken && hos_scenario_has("freeze early"));
}
static void freeze_now(int on) {
    extern volatile int hos_oot_freeze_asked;
    hos_oot_freeze_asked = on;
}

/* (oot_probes.c, at a frame's start, before it reads the freeze) the last EARLY_CLOCKS frames before an early freeze are
   counted in frames, not in Link's updates: an update a frame skips or doubles would give the clocks a frame more or
   less; 1 in the frame the freeze begins */
int oot_freeze_early_frame(void) {
    if (early_armed != 3 || early_frames-- > 0) return 0;
    early_armed = 0;
    freeze_now(1);
    hos_log("scenario: freeze early: from this frame on (present %lld)", hos_vi_present_number() + 1);
    return 1;
}
static int freeze(int on, const char *args, int first_in_play) {
    int after = EARLY_UPDATES, n = 0;
    if (on && (sscanf(args, "early %d %n", &after, &n) == 1 ? !args[n] && after >= EARLY_CLOCKS : !strcmp(args, "early"))) {
        early_wait = after, early_taken = 1;
        early_armed = 1 + first_in_play, early_after = after - first_in_play;
        if (first_in_play) {   /* (taken in Link's first update in play: the actor streams count from it) */
            void rand_anchor_next_frame(void);   /* (rand_streams.c) */
            rand_anchor_next_frame();
        }
        hos_scenario_answer(1, "freeze early: after %d updates in play in a row after the %s load", after, first_in_play ? "last" : "next");
        return 1;
    }
    if (*args) return 0;
    early_armed = 0;
    freeze_now(on);
    hos_scenario_answer(1, "%s: from the next frame on", on ? "freeze" : "unfreeze");
    return 1;
}

/* (oot_probes.c) each update of Link while a scenario runs: a command the scenario passed on, run here */
void oot_scenario_player(uint64_t actor, uint64_t sp, int in_play) {
    static int was_in_play;
    const int first_in_play = in_play && !was_in_play;
    was_in_play = in_play;
    if (in_play) start_hour();
    if (early_armed == 1 && first_in_play) {
        void rand_anchor_next_frame(void);   /* (rand_streams.c) */
        early_armed = 2, early_after = early_wait;
        rand_anchor_next_frame();
    }
    else if (early_armed >= 2 && !in_play) early_armed = 1;   /* (a load or an event between: from its end again) */
    if (early_armed == 2 && early_after-- <= EARLY_CLOCKS) early_frames = EARLY_CLOCKS, early_armed = 3;
    char text[256];
    if (!hos_scenario_take(text, sizeof text)) return;
    char word[32] = "";
    int n = 0;
    sscanf(text, "%31s %n", word, &n);
    const char *args = text + n;
    int ok = -1;
    if (!strcmp(word, "where")) ok = where(actor);
    else if (!strcmp(word, "teleport")) ok = teleport(actor, args);
    else if (!strcmp(word, "time")) ok = set_time(args);
    else if (!strcmp(word, "terrain_free")) ok = terrain_free(args);
    else if (!strcmp(word, "equip")) ok = equip(args);
    else if (!strcmp(word, "warp")) ok = warp(actor, sp, args);
    else if (!strcmp(word, "effect")) ok = effect(actor, args);
    else if (!strcmp(word, "freeze") || !strcmp(word, "unfreeze")) ok = freeze(word[0] == 'f', args, first_in_play);
    if (ok < 0) hos_scenario_answer(0, "what is %s? (games/oot/patches/oot_scenario.c lists OoT's commands)", word);
    else if (!ok) hos_scenario_answer(0, "%s: wrong arguments (games/oot/patches/oot_scenario.c)", word);
}
