/* Game patch: a deterministic run for captures (debug.seed=<u32>; off when unset). The game's own
   randomness is fed from the seed, and the creations whose time matters are logged:

   - The boot tick: sead_random_init_tick 0x80fd7080 seeds a sead::Random from (u32)GetSystemTick (the call at
     0x80fd7094); every such seeding takes the seed instead (docs/graphics/fluid.md "Determinism and the capture patch").
   - The fluid's phase draws: fluid_update loads the global sead::Random's slot at 0x8048c7cc (x10 = [0x84c9df08] =
     0x84e9f788, the slot of the sead::Random*); its two xorshift128 draws (0x8048cd68, 0x8048cdbc) are the only users
     of x10 until 0x8048c9bc. Here x10 is a private slot whose sead::Random state is the seed's expansion as
     sead_random_init_tick makes it (0x80fd7098..0x80fd70d4), so no other user of the global generator shifts the
     fluid's draws. The fluid's first update and its update count (the step count n) are logged.
   - The Vfx3 seeds: vfx_eset_create 0x8126f440 draws the eset's seed (+0x3b4) from the system TinyMT at 0x8126f500, and
     vfx_random_property_init 0x8127e430 draws a RandomType 0 module's seed at 0x8127e494 (docs/graphics/vfx-sim.md
     "Inputs a code-only run needs"). The system TinyMT's stream depends on every creation since boot, so each is
     replaced, after the game's draw (which still advances the stream), by MurmurHash3_x86_32 of the name with the
     seed as its seed: "<eset>" for the eset, "<eset>/<emitter>" for a module.
     The names: an eset resource's +0x48 is its binary record, whose +0 is the name (vfx_eset_create's resource x23;
     f_812721f0 reads its emitter count at [+0x48]+0x10, the record's array count); an emitter
     instance's +0x18 is its resource (vfx_emitter_init 0x8125ba4c), whose +0x30 is the binary record (+0x84 read at
     0x8125ba68), name at +0; the creation context's +0x18 is the eset, +0x20 the emitter instance (vfx_emitter_init's
     context at sp+0x30..0x60, 0x8125bc2c..0x8125bc54).
   Each creation is logged with its present: "determinism: eset <name> created at present P (seed S)".

   Check that it applies: the line "determinism: debug.seed ..." at the first seeding.

   Start states for the hot stages (docs/graphics/run-requests.md "Start states"; off by default:
   they change game state):
   - debug.start_tunic (recipe A): player_equip_load_slot 0x82e16c80 reads PlayerStatus.EquipArmor for slot 8 (body
     armour) with gamedata_struct_get_string at 0x82e17390 and loads the string into x1 at 0x82e17394 (w20 the slot); an
     empty string unequips. When it is empty, x1 is the image's "Armor_Adult_Goron" (0x83cd2497) instead, so the game's
     own equip path puts the Goron tunic on. The game data value stays "". The child skips slot 8 (0x82e171a8).
   - debug.start_noheat (recipe B): actor_condition_can_start 0x80623ba0 (x20 the condition type, 0x80623bb4) returns
     "cannot start" (0x80623be0) when f_80e0f1b0's result (0x80623bbc) has bit 0 set; for type 5 (the scorching
     environment) the result is 1. Each is logged the first time it applies. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hos.h"
#include "patches.h"
#include "os.h"
#include "image_symbols.h"

static int seed_on = -1;
static uint32_t seed_value;
static int on(void) {
    if (seed_on < 0) {
        const char *s = setting_str(SET_DBG_SEED);
        char *end = NULL;
        const unsigned long long v = s && *s ? strtoull(s, &end, 0) : 0;
        seed_value = (uint32_t)v;
        seed_on = s && *s && end && !*end;
        if (s && *s && !seed_on) hos_fatal(NULL, "determinism: debug.seed=%s is not a number", s);
        if (seed_on) hos_log("determinism: debug.seed %#x: the boot tick, the fluid's phase draws and the Vfx3 seeds", seed_value);
    }
    return seed_on;
}

/* the expansion sead_random_init_tick makes of a u32 (0x80fd7098..0x80fd70d4) */
static void sead_expand(uint32_t s, uint32_t w[4]) {
    uint32_t v = s;
    for (int i = 0; i < 4; i++) w[i] = v = (v ^ v >> 30) * 0x6c078965u + (uint32_t)(i + 1);
}

static uint32_t murmur3_32(const char *key, size_t len, uint32_t h) {
    const uint32_t c1 = 0xcc9e2d51, c2 = 0x1b873593;
    const uint8_t *p = (const uint8_t *)key;
    size_t i = 0;
    for (; i + 4 <= len; i += 4) {
        uint32_t k;
        memcpy(&k, p + i, 4);
        k *= c1, k = k << 15 | k >> 17, k *= c2;
        h ^= k, h = h << 13 | h >> 19, h = h * 5 + 0xe6546b64;
    }
    uint32_t k = 0;
    switch (len & 3) {
    case 3: k ^= (uint32_t)p[i + 2] << 16; /* fall through */
    case 2: k ^= (uint32_t)p[i + 1] << 8; /* fall through */
    case 1: k ^= p[i], k *= c1, k = k << 15 | k >> 17, k *= c2, h ^= k;
    }
    h ^= (uint32_t)len;
    h ^= h >> 16, h *= 0x85ebca6b, h ^= h >> 13, h *= 0xc2b2ae35, h ^= h >> 16;
    return h;
}

/* a guest C string (at most cap - 1 characters, printable ASCII), "" when not one */
static void guest_name(uint64_t a, char *out, size_t cap) {
    size_t n = 0;
    if (a)
        for (; n + 1 < cap; n++) {
            const char c = *(const char *)GP(a + n);
            if (!c) break;
            if (c < 0x20 || c > 0x7e) { n = 0; break; }
            out[n] = c;
        }
    out[n] = 0;
}

/* sead_random_init_tick's GetSystemTick call: the seed as the tick */
PATCH_AT(0x80fd7094, word(0x94b22bcf), after, x0, determinism_tick, as(x0, tick)) {
    return on() ? seed_value : tick;
}

/* fluid_update's load of the global sead::Random's slot (x19 the fluid) */
static uint64_t fluid_slot;   /* (guest: +0 the sead::Random*, +8 its four words) */
typedef struct { uint64_t fluid; long updates; } FluidSeen;
static FluidSeen fluids[16];
static os_mutex fluid_lock = OS_MUTEX_INIT;
/* (also asked by libs' fluid_update, frame_spine_blocks.c) */
uint64_t determinism_fluid_slot(uint64_t slot, uint64_t fluid) {
    if (!on()) return slot;
    os_mutex_lock(&fluid_lock);
    if (!fluid_slot) {
        fluid_slot = hos_sys_alloc(0x18, 16);
        G64(fluid_slot) = fluid_slot + 8;
        uint32_t w[4];
        sead_expand(seed_value, w);
        memcpy(GP(fluid_slot + 8), w, 16);
    }
    int i = 0;
    while (i < 16 && fluids[i].fluid && fluids[i].fluid != fluid) i++;
    if (i < 16) {
        const long n = ++fluids[i].updates;
        if (!fluids[i].fluid) {
            fluids[i].fluid = fluid;
            hos_log("determinism: fluid %#llx first updated at present %lld", (unsigned long long)fluid, hos_vi_present_number());
        }
        if (n % 600 == 0) hos_log("determinism: fluid %#llx: %ld updates at present %lld", (unsigned long long)fluid, n, hos_vi_present_number());
    }
    os_mutex_unlock(&fluid_lock);
    return fluid_slot;
}
PATCH_AT(0x8048c7cc, word(0xf947854a), after, x10, determinism_fluid, as(x10, slot), as(x19, fluid)) {
    return determinism_fluid_slot(slot, fluid);
}

/* the fluids' update counts at a present (debug.blockdump's present: n at the dumped frame) */
void determinism_present(long long present) {
    if (seed_on != 1) return;
    static long long want = -2;
    if (want == -2) {
        const char *s = setting_str(SET_DBG_BLOCKDUMP);
        want = s && *s ? atoll(s) : -1;
    }
    if (present != want) return;
    os_mutex_lock(&fluid_lock);
    for (int i = 0; i < 16 && fluids[i].fluid; i++)
        hos_log("determinism: fluid %#llx: %ld updates at present %lld", (unsigned long long)fluids[i].fluid, fluids[i].updates, present);
    os_mutex_unlock(&fluid_lock);
}

/* vfx_eset_create's seed (res: the eset's resource), also where libs makes the eset (frame_spine.c) */
uint32_t determinism_eset_seed(uint64_t eset, uint64_t res, uint32_t drawn) {
    if (!on()) return drawn;
    char name[128];
    guest_name(G64(G64(res + 0x48)), name, sizeof name);
    if (!*name) hos_fatal(NULL, "determinism: eset %#llx: no name at [[%#llx+0x48]]", (unsigned long long)eset, (unsigned long long)res);
    const uint32_t s = murmur3_32(name, strlen(name), seed_value);
    hos_log("determinism: eset %s created at present %lld (eset %#llx, seed %#x)", name, hos_vi_present_number(), (unsigned long long)eset, s);
    return s;
}
PATCH_AT(0x8126f500, word(0xd63f0100), after, x0, determinism_eset, as(x0, drawn), as(x20, eset), as(x23, res)) {
    return determinism_eset_seed(eset, res, (uint32_t)drawn);
}

/* vfx_random_property_init's RandomType 0 seed draw (x19 the Randomness module, x20 the creation context) */
PATCH_AT(0x8127e494, word(0xd63f0100), after, x0, determinism_module, as(x0, drawn), as(x20, ctx)) {
    if (!on()) return drawn;
    const uint64_t eset = G64(ctx + 0x18), emitter = G64(ctx + 0x20);
    char es[128], em[128], key[260];
    guest_name(eset ? G64(G64(G64(eset + 0x378) + 0x48)) : 0, es, sizeof es);
    guest_name(emitter ? G64(G64(G64(emitter + 0x18) + 0x30)) : 0, em, sizeof em);
    if (!*es || !*em)
        hos_fatal(NULL, "determinism: a Randomness module's eset / emitter names (eset %#llx '%s', emitter %#llx '%s')",
                  (unsigned long long)eset, es, (unsigned long long)emitter, em);
    const int n = snprintf(key, sizeof key, "%s/%s", es, em);
    const uint32_t s = murmur3_32(key, (size_t)n, seed_value);
    hos_log("determinism: emitter %s created at present %lld (seed %#x)", key, hos_vi_present_number(), s);
    return s;
}

/* player_equip_load_slot's EquipArmor string (x1) for the slot in w20: the Goron tunic's name when it is empty */
PATCH_AT(0x82e17394, word(0xf85a83a1), after, x1, start_goron_tunic, as(w20, slot), as(x1, name)) {   /* ldur x1, [x29, #-0x58] */
    static int on = -1, logged;
    if (on < 0) on = setting_bool(SET_DBG_START_TUNIC);
    if (!on || (uint32_t)slot != 8 || !hos_guest_range(name, 1) || *(const char *)hos_guest_range(name, 1)) return name;
    if (!logged) logged = 1, hos_log("determinism: debug.start_tunic: the body armour slot loads Armor_Adult_Goron (present %lld)", hos_vi_present_number());
    return (uint64_t)(uintptr_t)g_str_armor_adult_goron;
}

/* actor_condition_can_start's first call (w0 its result, w20 the condition type): set for type 5, "cannot start" */
PATCH_AT(0x80623bbc, word(0x941fad7d), after, w0, start_no_scorching, as(w20, type), as(w0, r)) {   /* bl f_80e0f1b0 */
    static int on = -1, logged;
    if (on < 0) on = setting_bool(SET_DBG_START_NOHEAT);
    if (!on || (uint32_t)type != 5) return r;
    if (!logged) logged = 1, hos_log("determinism: debug.start_noheat: the scorching condition does not start (present %lld)", hos_vi_present_number());
    return 1;
}
