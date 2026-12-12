/* Game patch: the global sead::Random by actor (debug.rand=actor; off by default: a test-only setting,
   DEVIATION(rand-actor-streams)).

   The game has one xorshift128 generator for whatever has no generator of its own: the variable 0x84e9f788
   (hr_pRandom) holds its sead::Random* (sead_random_global_create 0x809ddfc0). Its draws are inlined, with no lock: 322
   sites load the variable's address from the GOT slot 0x84c9df08 (ldr xD, [xN, #0xf08] after an adrp of 0x84c9d000),
   104 reach it by adrp + add, and each then shifts the four words in place. The BaseProc executors (BaseProcExecutor0-5)
   update the actors at once, so which draw an actor gets depends on the order the executors take them, and two runs of
   one build part ways (docs/dlist.md "From run to run").

   The PATCH_REDIRECT below sends every access of the variable the lift can place, and every load of its GOT slot,
   through the thread-local cell rand_stream_cell: the guest address of a slot that holds a sead::Random*, or the
   variable itself while the cell is 0 (always, with the setting off: the game's behaviour at one thread-local load
   more per draw). With debug.rand=actor, an actor's update (actor_calc_one, actor_calc_late_one: the item's actor at
   +0x28; actor_baseproc_post_phys_job: the actor itself) points the cell at the actor's own stream for its length and
   back after. A stream (0x20 guest bytes: +0 the sead::Random*, +8 its four words) is made the first time its actor is
   updated, and again in the first update after the anchor (debug.dlist=@k's: the scenario's anchor or the first present
   in play), from MurmurHash3 of the actor's id (actor_id: its placement's Hash, or its name and rank) with debug.seed
   (0 without) as sead_random_init_tick expands a u32, so what an actor draws after the anchor depends only on its own
   updates. The ids are the same in every run of one build, where the actors' addresses are not (the log line at the
   window's end gives the actors seen and a hash of their ids to compare). Draws outside an actor's update (the main thread, the module workers,
   libs' own uses of hr_pRandom) stay the game's. */
#include <stdlib.h>
#include <string.h>
#include "hos.h"
#include "patches.h"
#include "os.h"

PATCH_REDIRECT(0x84e9f788, 8, rand_stream_cell, slots(0x84c9df08), "the global sead::Random*: an actor's own generator with debug.rand=actor");

enum { kStreams = 8192 };
typedef struct { uint64_t actor, block, id, vt, slot; uint32_t epoch, placed, proc, name; } Stream;
static Stream streams[kStreams];
static os_mutex lock = OS_MUTEX_INIT;
static int mode = -1;   /* (0 the game's, 1 actor) */
static uint32_t seed, epoch = 1, made, full;

static int rand_mode(void) {
    if (__builtin_expect(mode >= 0, 1)) return mode;
    os_mutex_lock(&lock);
    if (mode < 0) {
        const char *s = setting_str(SET_DBG_SEED);
        seed = s && *s ? (uint32_t)strtoull(s, NULL, 0) : 0;
        const int m = setting_int(SET_DBG_RAND);
        if (m) hos_log("rand: debug.rand=actor: each actor's update draws from its own sead::Random (seed %#x)", seed);
        __atomic_store_n(&mode, m, __ATOMIC_RELEASE);
    }
    os_mutex_unlock(&lock);
    return mode;
}

/* An actor's id, the same in every run of one build: its placement's Hash (the slot [actor+0x3d8], its u64 at +0x88:
   placement_slot_seed_init 0x805cf110 reads it there). An actor made at run time has the Hash ~0 (kokiri: 39, each
   with a slot of its own); its id is its name's hash (+0x160, murmur3_32 of the name at +0x20: the BaseProc constructor
   f_80b17e20) and its rank among the actors of that name by proc id (+0x18: the order the manager made them in, a
   counter at its +0x448). The proc ids themselves differ between runs (the procs of the load are made on several
   threads: kokiri's unplaced actors 110 and 114, 173 and 131), the order of one name's actors did not. Called with
   the lock held. */
static uint64_t actor_id(uint64_t actor, uint32_t *placed) {
    const uint64_t slot = G64(actor + 0x3d8);
    const uint64_t hash = slot ? G64(slot + 0x88) : 0;
    *placed = hash && hash != ~0ull;
    if (*placed) return hash;
    const uint32_t name = *(const uint32_t *)GP(actor + 0x160), proc = *(const uint32_t *)GP(actor + 0x18);
    uint64_t id = (uint64_t)name << 32 | 0x80000000u;
    for (int i = 0; i < kStreams; i++)
        if (streams[i].actor && streams[i].actor != actor && !streams[i].placed && streams[i].name == name && streams[i].proc < proc) id++;
    for (int again = 1; again;) {
        again = 0;
        for (int i = 0; i < kStreams; i++)
            if (streams[i].actor && streams[i].actor != actor && streams[i].id == id) { id++; again = 1; break; }
    }
    return id;
}

/* the expansion sead_random_init_tick makes of a u32 (0x80fd7098..0x80fd70d4) */
static void seed_block(uint64_t block, uint64_t id) {
    uint32_t v = murmur3_32((const char *)&id, sizeof id, seed);
    G64(block) = block + 8;
    for (int i = 0; i < 4; i++) {
        v = (v ^ v >> 30) * 0x6c078965u + (uint32_t)(i + 1);
        *(uint32_t *)GP(block + 8 + 4 * (uint64_t)i) = v;
    }
}

/* the cell for the actor's update: its stream (made or seeded again in this epoch), or 0 when the table is full */
static uint64_t stream_of(uint64_t actor) {
    os_mutex_lock(&lock);
    uint32_t i = murmur3_32((const char *)&actor, sizeof actor, 0) & (kStreams - 1);
    for (uint32_t n = 0; n < kStreams && streams[i].actor && streams[i].actor != actor; n++) i = (i + 1) & (kStreams - 1);
    uint64_t block = 0;
    Stream *s = &streams[i];
    if (s->actor == actor || !s->actor) {
        if (!s->actor) {
            s->actor = actor;
            s->block = hos_sys_alloc(0x20, 16);
            made++;
        }
        if (s->vt != G64(actor) || s->slot != G64(actor + 0x3d8)) {   /* (new, or another actor at the address) */
            s->vt = G64(actor), s->slot = G64(actor + 0x3d8);
            s->proc = *(uint32_t *)GP(actor + 0x18), s->name = *(uint32_t *)GP(actor + 0x160);
            s->id = actor_id(actor, &s->placed);
            s->epoch = 0;
        }
        if (s->epoch != epoch) {
            seed_block(s->block, s->id);
            s->epoch = epoch;
        }
        block = s->block;
    } else if (!full++) {
        hos_log("rand: the %d actor streams are taken: further actors draw from the game's generator", kStreams);
    }
    os_mutex_unlock(&lock);
    return block;
}

static uint64_t enter(uint64_t actor) {
    const uint64_t prev = rand_stream_cell;
    if (rand_mode() && actor) rand_stream_cell = stream_of(actor);
    return prev;
}

/* one actor's calc on a BaseProc executor (x0 the item: +0x28 the actor) */
PATCH_FUNC(0x800b3ce0, word(0xd503237f), body(0x84ff46d2f881eade), aapcs, x0, rand_actor_calc, orig, as(x0, item)) {
    const uint64_t prev = enter(G64(item + 0x28));
    const uint64_t r = guest_orig(orig, item);
    rand_stream_cell = prev;
    return r;
}
/* one actor's late calc in the second BaseProc step (the same item) */
PATCH_FUNC(0x83af6150, word(0xd503237f), body(0x158ffec265dc77f4), aapcs, x0, rand_actor_calc_late, orig, as(x0, item)) {
    const uint64_t prev = enter(G64(item + 0x28));
    const uint64_t r = guest_orig(orig, item);
    rand_stream_cell = prev;
    return r;
}
/* one actor's post-physics step (x0 the actor) */
PATCH_FUNC(0x82c43780, word(0xd503237f), body(0x9b08ce6773f84a2b), aapcs, x0, rand_actor_post_phys, orig, as(x0, actor)) {
    const uint64_t prev = enter(actor);
    const uint64_t r = guest_orig(orig, actor);
    rand_stream_cell = prev;
    return r;
}

/* each present (game_frame): the epoch moves at the anchor; the actors seen are logged at the dlist window's end */
void rand_present(long long present) {
    if (!rand_mode()) return;
    static long long anchor = -1, k = 600, n = 16;
    static int done;
    if (done) return;
    if (anchor < 0) {
        const long long a = setting_int(SET_SHOTS_FROM) == 2 ? hos_shots_anchor() : hos_first_in_play();
        if (a < 0) return;
        anchor = present;
        const char *d = setting_str(SET_DBG_DLIST);
        if (d && *d == '@') {
            char *end;
            k = strtoll(d + 1, &end, 10);
            n = *end == '+' ? strtoll(end + 1, NULL, 10) : 1;
        }
        os_mutex_lock(&lock);
        epoch++;
        os_mutex_unlock(&lock);
        hos_log("rand: the actor streams seeded again from the anchor (present %lld), %u made", present, made);
        return;
    }
    if (present < anchor + k + n) return;
    done = 1;
    os_mutex_lock(&lock);
    uint32_t seen = 0, placed = 0;
    uint64_t sum = 0;
    for (int i = 0; i < kStreams; i++)
        if (streams[i].actor && streams[i].epoch == epoch) seen++, placed += streams[i].placed, sum += streams[i].id * 0x9e3779b97f4a7c15ull ^ streams[i].id >> 29;
    uint32_t dups = 0;
    for (int i = 0; i < kStreams; i++)
        for (int j = i + 1; streams[i].actor && streams[i].epoch == epoch && j < kStreams; j++)
            if (streams[j].actor && streams[j].epoch == epoch && streams[j].id == streams[i].id) dups++;
    os_mutex_unlock(&lock);
    hos_log("rand: at present %lld: %u actor streams, %u updated since the anchor (%u placed), their ids' hash %#llx, %u ids twice", present,
            made, seen, placed, (unsigned long long)sum, dups);
}
