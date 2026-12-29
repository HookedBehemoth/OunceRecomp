/* Game patch: OoT's scenario commands (libs/src/ounce/ounce_Scenario.h passes on the commands it does not know; docs/testing.md
   "Drive a scene with a scenario"). Each is taken in the player's update (player.cpp), so it runs on the thread that updates Link, between his steps, and answers there:

     where                        Link's position (the player actor's +0x31c), the camera's, and how far his model is faded
     teleport <x> <y> <z>         Link moved with the game's collision bookkeeping: game::MoveCharacterController on his
                                  character controller (the actor's components +0x50, +0x20, +0x10, +0x8; the
                                  controller's vtable 0x84c54f10, whose +0xe8 is that function)
     time <h>[:<mm>]              the time of day: gsys::WorldClock::SetTime(seconds since midnight, true, -1), as ExecuteWmSetTime
     equip <slot> <item>          the item on that equipment slot (Weapon, Shield, Armor, HeadArmor, Boot, HandArmor, ...),
                                  as f_833c4fa0 equips a hand armour (0x833c5eac..0x833c5ed4): GameData's
                                  PlayerStatus.Equip<slot> (the member's hash: MurmurHash3 of its name) set with
                                  game::SetGameDataString(GameData, &name, the status manager +0x3bc0, hash), then
                                  game::ReloadPlayerEquipment(the status manager, 0) loads the slots again from PlayerStatus. Not
                                  checked: that the player owns the item (the pause menu offers only owned ones)
     effect <eset> [<x> <y> <z>]  an emitter set made by its name at that place (default: Link's position), as ELink
                                  starts an asset (elink_ptcl_asset_start, 0x8012e20c..0x8012e238): refused while the vfx
                                  system's byte +0x2288 has bit 0, made under its mutex +0x2290, in group 0 with no user
                                  data. The name is looked up in every loaded resource by game::FindEmitterSet; the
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

#include "game/game_ActorModelCalc.h"
#include "game/game_PlayState.h"
#include "game/game_Scenario.h"
#include "gsys/gsys_VfxRuntime.h"
#include "gsys/gsys_World.h"
#include "hos.h"
#include "image_symbols.h"
#include "nn/os/os_SyncApi.h"
#include "nn/util/util_Hash.h"
#include "nn/vfx/vfx_System.h"
#include "ounce/ounce_Settings.h"
#include "ounce/ounce_WorldFreeze.h"
#include "patches.h"

#define POSITION 0x31c        /* (the player actor: Link's position, three floats) */
#define COMPONENTS 0x270      /* (the player actor: its components) */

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
    nn::util::Float3 to;
    if (sscanf(args, "%f %f %f", &to.x, &to.y, &to.z) != 3) return 0;
    uint64_t c = G64(actor + COMPONENTS);
    static const unsigned hops[] = {0x50, 0x20, 0x10, 0x8};
    for (unsigned i = 0; i < 4 && c; i++) c = hos_guest_range(c + hops[i], 8) ? G64(c + hops[i]) : 0;
    if (!c || !hos_guest_range(c, 8) || G64(c) != (uint64_t)(uintptr_t)g_cct_vtbl) {
        hos_scenario_answer(0, "teleport: Link's character controller not found");
        return 1;
    }
    game::MoveCharacterController(reinterpret_cast<game::CharacterController *>(c), to);
    hos_scenario_answer(1, "teleport: Link moved to %.2f %.2f %.2f", (double)to.x, (double)to.y, (double)to.z);
    return 1;
}

/* the time of day from "H[:MM]": -1 for a malformed one, 0 with no world clock yet, else 1 (the clock set) */
static int clock_to(const char *text, unsigned *h, unsigned *m) {
    *m = 0;
    if (sscanf(text, "%u:%u", h, m) < 1 || *h > 23 || *m > 59) return -1;
    const uint64_t world = g_oot_world;
    if (!world || !hos_guest_range(world + 0x510, 8) || !G64(world + 0x510)) return 0;
    At<gsys::WorldClock *>(world + 0x510)->SetTime(static_cast<s32>(*h * 3600 + *m * 60), true, -1);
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
    if (r < 0) hos_fatal("game.hour %s: H[:MM] wanted (0-23, 00-59)", s);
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
    const char *const name = &At<char>(guest_text(1, item));
    game::SetGameDataString(reinterpret_cast<const game::GameData *>(data), &name, &At<game::GameDataStructHandle>(mgr + 0x3bc0),
                            nn::util::CalculateMurmur3Hash32(member, 0));
    game::ReloadPlayerEquipment(reinterpret_cast<game::PlayerStatusManager *>(mgr), 0);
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
    const uint64_t at_system = (uint64_t)system;
    s32 res = -1, id = -1;
    if (!game::FindEmitterSet(nullptr, system, name, &res, &id)) {
        hos_scenario_answer(0, "effect: no loaded resource has %s", name);
        return 1;
    }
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

static int warp(uint64_t actor, const char *args) {
    char banc[128] = "", start[128] = "", arrival[128] = "Dm_SY_BancChangeArrive";
    if (sscanf(args, "%127s %127s %127s", banc, start, arrival) < 1) return 0;
    const uint64_t events = (uint64_t)(uintptr_t)gsys::s_pEventManager;
    if (!events || G64(events + 104)) {
        hos_scenario_answer(0, "warp: an event plays (wait_until in_play first)");
        return 1;
    }
    const uint64_t next = guest_text(2, banc), pos = guest_text(3, start), boot = guest_text(4, arrival);
    static game::EventRequestArg arg;
    game::MakeEventRequestArg(&arg);
    const auto put = [](char *pBuffer, u32 capacity, const char *text) {
        const size_t size = strlen(text) + 1;
        if (!pBuffer || size > capacity) return false;
        memcpy(pBuffer, text, size);
        return true;
    };
    bool ok = put(arg.pEventName, arg.eventNameCapacity, "Dm_SY_BancChangeGo");
    /* (the arguments as QueryBancChangeEventRequestArg (0x829df380) fills them) */
    using Type = game::EventRequestArg::Type;
    const struct { const char *name; Type type; uint64_t value; } entries[] = {
        {"NextBanc", Type::String, next}, {"NextStartPos", Type::String, pos}, {"BootEventName", Type::String, boot}, {"IsCheckAir", Type::Bool, 0}};
    for (const auto &from : entries) {
        ok = ok && arg.count < arg.capacity;
        if (!ok) break;
        game::EventRequestArg::Entry &e = arg.pEntries[arg.count];
        ok = put(e.pName, e.nameCapacity, from.name);
        if (!ok) break;
        if (from.type == Type::Bool) memcpy(&e.value, &from.value, 1);
        else e.value = from.value;
        e.type = from.type;
        ++arg.count;
    }
    uint32_t result = 0;
    if (ok) {
        arg.starter.SetProc(reinterpret_cast<game::Proc *>(actor), 0);   /* (as OneShotEventMemberRequestEventByEventName sets it) */
        result = game::RequestEvent(gsys::s_pEventManager, &arg);
    }
    for (game::ProcLink *link : {&arg.link1968, &arg.starter}) {   /* (SeqOneShotRequestEvent's cleanup) */
        link->pVtable = g_event_link_vtbl;
        link->Release();
    }
    if (ok && result == 0) {
        /* (game::RequestEvent's own tests: the manager's flags +0xb8, the one event it takes +0xc0 (empty: any), the starter's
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

void RunScenarioCommands(uint64_t actor, bool in_play) {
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
    else if (!strcmp(word, "warp")) ok = warp(actor, args);
    else if (!strcmp(word, "effect")) ok = effect(actor, args);
    else if (!strcmp(word, "freeze") || !strcmp(word, "unfreeze")) ok = freeze(word[0] == 'f', args, first_in_play);
    if (ok < 0) hos_scenario_answer(0, "what is %s? (games/oot/patches/scenario.cpp lists OoT's commands)", word);
    else if (!ok) hos_scenario_answer(0, "%s: wrong arguments (games/oot/patches/scenario.cpp)", word);
}
