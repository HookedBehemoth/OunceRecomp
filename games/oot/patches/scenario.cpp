/* Game patch: OoT's scenario commands (libs/src/ounce/ounce_Scenario.h passes on the commands it does not know; docs/testing.md
   "Drive a scene with a scenario"). Each is taken in the player's update (player.cpp), so it runs on the thread that updates Link, between his steps, and answers there:

     where                        Link's position (the player actor's +0x31c), the camera's, and how far his model is faded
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
                                  create and the matrix are libs' (nn::vfx::System)
     warp <banc> [<start> [<event>]]  a map change as the entrance actors make it: the event Dm_SY_BancChangeGo requested with
                                  NextBanc, NextStartPos, BootEventName (the event played on arrival, a door's
                                  NextEventName: Dm_SY_BancChangeArrive) and IsCheckAir false.
                                  Refused while a map loads or an event plays;
                                  answered once the request is made (wait_until in_play waits for the new map)
     terrain_free <share>         (test-only) the share of the terrain stream's memory under which the game frees released
                                  tiles (its stream manager's +0x7ebc, 0.1): near 1, each release leaves a hole, and the
                                  worker compacts the heap all the time (docs/direct/terrain-texels.md)
     freeze [early], unfreeze     (test-only) the world's two steps 0 from the next frame on, or the game's again: game
                                  logic runs but advances nothing, rendering goes on (ounce_WorldFreeze.h;
                                  deviations.tsv world-freeze); early [<n>]: from the frame after Link's n-th update in
                                  play in a row after a map load (10; the run's first load counts)

   Each answers through hos_scenario_answer; a command it does not know is answered as an error.

   The setting game.hour (H[:MM]) sets the time of day the same way, once, the first time the player is in play: a new
   game without its intro (tools/dump/make_chisel_overlay.py) starts at night, and its boot event, the only one that
   sets the clock, keeps the player in an event when it is cut down. */
#include <cstdio>
#include <cstring>

#include "game/game_PlayState.h"
#include "gsys/gsys_VfxRuntime.h"
#include "hos.h"
#include "image_symbols.h"
#include "nn/os/os_SyncApi.h"
#include "nn/util/util_Hash.h"
#include "nn/vfx/vfx_System.h"
#include "ounce/ounce_Settings.h"
#include "ounce/ounce_WorldFreeze.h"
#include "patches.h"

GUEST_FN(0x806d2530, none, phys_cct_change_position, as(x0, uint64_t, controller), as(x1, uint64_t, position));
GUEST_FN(0x834722d0, none, world_set_time, as(x0, uint64_t, world), as(w1, uint32_t, seconds));
GUEST_FN(0x80464840, none, gamedata_struct_set_string, as(x0, uint64_t, gamedata), as(x1, uint64_t, value_cell),
         as(x2, uint64_t, handle), as(w3, uint32_t, member));
GUEST_FN(0x80f401b0, none, player_equip_reload, as(x0, uint64_t, manager), as(w1, uint32_t, flags));
GUEST_FN(0x83756800, w0, vfx_eset_find_by_name, as(x0, uint64_t, unused), as(x1, uint64_t, system), as(x2, uint64_t, name),
         as(x3, uint64_t, resource_out), as(x4, uint64_t, eset_out));
GUEST_FN(0x80d99f10, none, event_make_arg, as(x0, uint64_t, arg));
GUEST_FN(0x802dc440, none, game_ProcLink_SetProc, as(x0, uint64_t, link), as(x1, uint64_t, actor), as(x2, uint64_t, zero));
GUEST_FN(0x80d9a820, w0, event_request, as(x0, uint64_t, manager), as(x1, uint64_t, arg));
GUEST_FN(0x8022b6f0, none, game_ProcLink_Release, as(x0, uint64_t, link));

#define POSITION 0x31c        /* (the player actor: Link's position, three floats) */
#define COMPONENTS 0x270      /* (the player actor: its components) */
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
    const game::PlayerView view = game::GetPlayerView(*reinterpret_cast<const game::ActorFadeOwner *>(GP(actor)));
    hos_scenario_answer(1, "Link at %.2f %.2f %.2f, the camera at %.2f %.2f %.2f, his model's alpha %.2f of %.2f, hidden %#x",
                        (double)p[0], (double)p[1], (double)p[2], (double)view.eye.x, (double)view.eye.y, (double)view.eye.z,
                        (double)view.alpha, (double)view.shownMax, view.hiddenBits);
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
    snprintf(member, sizeof member, "Equip%s", slot);
    const uint64_t cell = guest_text(0, ""), name = guest_text(1, item);
    G64(cell) = name;
    gamedata_struct_set_string(data, cell, mgr + 0x3bc0, nn::util::CalculateMurmur3Hash32(member, 0));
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
    nn::vfx::System *const system = gsys::GetVfxSystem();
    if (!system) {
        hos_scenario_answer(0, "effect: no vfx system yet");
        return 1;
    }
    const uint64_t at_system = (uint64_t)system, text = guest_text(5, name), ids = guest_text(6, "");
    if (!(vfx_eset_find_by_name(0, at_system, text, ids, ids + 4) & 1)) {
        hos_scenario_answer(0, "effect: no loaded resource has %s", name);
        return 1;
    }
    const int32_t res = (int32_t)G32(ids), id = (int32_t)G32(ids + 4);
    if (*(const uint8_t *)GP(at_system + 0x2288) & 1) {
        hos_scenario_answer(0, "effect: the vfx system takes no new sets now");
        return 1;
    }
    const nn::util::MatrixColumnMajor4x3f matrix{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {at[0], at[1], at[2], 0}}};
    nn_os_mutex_lock(at_system + 0x2290);
    const nn::vfx::EmitterSetHandle handle = system->CreateEmitterSet(res, id, 0);
    const int alive = handle.IsAlive();
    if (alive) handle.GetEmitterSet()->SetMatrix(matrix);
    nn_os_mutex_unlock(at_system + 0x2290);
    if (alive) hos_scenario_answer(1, "effect: %s (resource %d, set %d) at %.2f %.2f %.2f", name, res, id, (double)at[0], (double)at[1], (double)at[2]);
    else hos_scenario_answer(0, "effect: %s (resource %d, set %d) was not made", name, res, id);
    return 1;
}

static int warp(uint64_t actor, uint64_t sp, const char *args) {
    char banc[128] = "", start[128] = "", arrival[128] = "Dm_SY_BancChangeArrive";
    if (sscanf(args, "%127s %127s %127s", banc, start, arrival) < 1) return 0;
    const uint64_t events = (uint64_t)(uintptr_t)gsys::s_pEventManager;
    if (!events || G64(events + 104)) {
        hos_scenario_answer(0, "warp: an event plays (wait_until in_play first)");
        return 1;
    }
    const uint64_t next = guest_text(2, banc), pos = guest_text(3, start), boot = guest_text(4, arrival);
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
        game_ProcLink_SetProc_sp(arg, arg + 0x1950, actor, 0);   /* (the starter, as OneShotEventMemberRequestEventByEventName sets it) */
        result = event_request_sp(arg, events, arg);
    }
    for (unsigned i = 0; i < 2; i++) {   /* (SeqOneShotRequestEvent's cleanup of the arg's two actor links) */
        const uint64_t link = arg + (i ? 0x1950 : 0x1968);
        G64(link) = (uint64_t)(uintptr_t)g_event_link_vtbl;
        game_ProcLink_Release_sp(arg, link);
    }
    if (ok && result == 0) {
        /* (event_request's own tests: the manager's flags +0xb8, the one event it takes +0xc0 (empty: any), the starter's
           state flags and its request) */
        hos_scenario_answer(0, "warp: the game refuses the event (the event manager's flags %#x, it takes only \"%s\", Link's flags %#x and request %#x)",
                            G32(events + 0xb8), (const char *)GP(G64(events + 0xc0)), G32(actor + 0x30), G32(actor + 0x4ac));
        return 1;
    }
    if (ok) hos_scenario_answer(1, "warp: %s%s%s requested", banc, *start ? " at " : "", start);
    else hos_scenario_answer(0, "warp: the event request could not be built");
    return 1;
}

/* freeze, unfreeze: from the next frame on; freeze early [<n>]: from the frame after Link's n-th update in play in a row after a map load
   (libs/include/ounce/ounce_WorldFreeze.h) */
static int freeze(int on, const char *args, int first_in_play) {
    using Freeze = ounce::WorldFreeze;
    int after = Freeze::kUsualUpdates, n = 0;
    if (on && (sscanf(args, "early %d %n", &after, &n) == 1 ? !args[n] && after >= Freeze::kClockFrames : !strcmp(args, "early"))) {
        ounce::GetWorldFreeze().AskEarly(after, first_in_play);
        if (first_in_play) game_streams_from_next_frame();   /* (the actor streams count from Link's first update in play) */
        hos_scenario_answer(1, "freeze early: after %d updates in play in a row after the %s load", after, first_in_play ? "last" : "next");
        return 1;
    }
    if (*args) return 0;
    ounce::GetWorldFreeze().Ask(on);
    hos_scenario_answer(1, "%s: from the next frame on", on ? "freeze" : "unfreeze");
    return 1;
}

void RunScenarioCommands(uint64_t actor, uint64_t sp, bool in_play) {
    static bool was_in_play;
    const bool first_in_play = in_play && !was_in_play;
    was_in_play = in_play;
    if (in_play) start_hour();
    if (ounce::GetWorldFreeze().OnPlayerUpdate(in_play)) game_streams_from_next_frame();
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
    if (ok < 0) hos_scenario_answer(0, "what is %s? (games/oot/patches/scenario.cpp lists OoT's commands)", word);
    else if (!ok) hos_scenario_answer(0, "%s: wrong arguments (games/oot/patches/scenario.cpp)", word);
}
