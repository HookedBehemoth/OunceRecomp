/* Game patch: a deterministic run (debug.seed=<u32>; off when unset):
   - every sead::Random that sead_random_init_tick seeds from the system's tick takes the seed instead;
   - the fluid draws from a sead::Random of its own, so that no other user of the global one shifts its phases.
   The effects' seeds are libs' (ounce::StableVfxSetSeed). */
#include <stdlib.h>
#include <string.h>
#include "hos.h"
#include "patches.h"
#include "os.h"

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
        if (seed_on) hos_log("determinism: debug.seed %#x: the boot tick and the fluid's phase draws", seed_value);
    }
    return seed_on;
}

/* the expansion sead_random_init_tick makes of a u32 (0x80fd7098..0x80fd70d4) */
static void sead_expand(uint32_t s, uint32_t w[4]) {
    uint32_t v = s;
    for (int i = 0; i < 4; i++) w[i] = v = (v ^ v >> 30) * 0x6c078965u + (uint32_t)(i + 1);
}

uint32_t murmur3_32(const char *key, size_t len, uint32_t h) {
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

/* sead_random_init_tick's GetSystemTick call: the seed as the tick */
PATCH_AT(0x80fd7094, word(0x94b22bcf), after, x0, determinism_tick, as(x0, tick)) {
    return on() ? seed_value : tick;
}

/* the slot of the sead::Random* that fluid_update draws from (frame_spine_blocks.c) */
static uint64_t fluid_slot;   /* (guest: +0 the sead::Random*, +8 its four words) */
static os_mutex fluid_lock = OS_MUTEX_INIT;
uint64_t determinism_fluid_slot(uint64_t slot) {
    if (!on()) return slot;
    os_mutex_lock(&fluid_lock);
    if (!fluid_slot) {
        fluid_slot = hos_sys_alloc(0x18, 16);
        G64(fluid_slot) = fluid_slot + 8;
        uint32_t w[4];
        sead_expand(seed_value, w);
        memcpy(GP(fluid_slot + 8), w, 16);
    }
    os_mutex_unlock(&fluid_lock);
    return fluid_slot;
}
