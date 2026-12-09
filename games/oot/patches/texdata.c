/* agl::TextureDataMgr's texture events, for the back end (direct mode only; docs/direct/texture-streaming.md). The manager
   is libs code (libs/src/agl/agl_TextureData.cpp); it tells the host (hr_host.h HR_HOST_EXE_IMPORTS, hr_host_texture_*):
     - created with data, or as a UnifyTex alias: hr_host_texture_load (assets.c calls texdata_created; an alias's target
       is the head of its chain, tex_dedup.c);
     - initialized again over other memory (a Replace's copy into the heap, hr_host_texture_moving around it): the
       rebind's nvnTextureFinalize + nvnTextureInitialize of the td's own NVN object reach the back end as nothing at all:
       the object keeps its serial, so its image (keyed by its record or plain image, never by storage) and its
       registration follow it (nvn_native.c asks game_texture_moving);
     - released to the LRU cache / taken back from it (hr_host_texture_cached); the back end is told (gpu_texture_cached),
       which counts the cached textures' images;
     - destroyed (hr_host_texture_destroyed): its nvnTextureFinalize follows and releases as before.
   What frees VRAM is the manager's destroy, which finalizes the texture's NVN object, and that finalize releases the
   texture's hold on its image; an image (shared by every texture of its content) is destroyed, with its views and heap
   entries, once its last texture is gone and the frames that may still read it have completed (vk_image.cpp,
   image_sweep). Released to the LRU cache is not a free: the game may take the texture back without a load, so its image
   stays. The back end has no eviction policy of its own (the user: no own eviction, no async upload). */
#include "hos.h"
#include "patches.h"
#include "rx_nvn.h"
#include <stdio.h>
#include <string.h>
#include "os.h"
#include "../../../hrhost/hr_host.h"

extern volatile int64_t hos_present_count;

#define TD_N (1 << 15)   /* (TexatureHandleNum is 10,240 textures; aliases have tds of their own too) */
enum { TD_LIVE = 1, TD_CACHED = 2, TD_ALIAS = 3 };
static struct { uint64_t td; uint8_t state; } tds[TD_N];   /* (open addressing; a destroyed td's entry stays as a tombstone, state 0) */
static os_mutex lock = OS_MUTEX_INIT;
static volatile int64_t n_created, n_aliases, n_moves, n_to_cache, n_from_cache, n_destroyed, n_cached_now, n_full, n_unknown;

static uint32_t td_at(uint64_t td) { return (uint32_t)((td >> 3) * 0x9e3779b1u) & (TD_N - 1); }
static int td_slot(uint64_t td, int make) {   /* (lock held exclusively when make) */
    uint32_t i = td_at(td);
    for (int k = 0; k < TD_N; k++, i = (i + 1) & (TD_N - 1)) {
        if (tds[i].td == td) return (int)i;
        if (!tds[i].td) {
            if (!make) return -1;
            tds[i].td = td;
            return (int)i;
        }
    }
    return -1;
}
static const nvn_tex *tex_of(uint64_t td) {
    const uint64_t gfx = hos_guest_range(td + 0xd8, 8) ? G64(td + 0xd8) : 0;
    return gfx && hos_guest_range(gfx + 0x10, sizeof(nvn_tex)) ? (const nvn_tex *)GP(gfx + 0x10) : NULL;
}

void texdata_created(uint64_t td, int alias) {
    os_mutex_lock(&lock);
    const int i = td_slot(td, 1);
    if (i >= 0) {
        if (tds[i].state == TD_CACHED) os_atomic_dec(&n_cached_now);
        tds[i].state = alias ? TD_ALIAS : TD_LIVE;
    } else os_atomic_inc(&n_full);
    os_mutex_unlock(&lock);
    os_atomic_inc(alias ? &n_aliases : &n_created);
}

/* released to the LRU cache (cached 1), taken back from it (0) */
void hr_host_texture_cached(void *data, uint32_t cached) {
    if (!assets_on()) return;
    const uint64_t td = (uint64_t)(uintptr_t)data;
    const int to_cache = (cached & 1) != 0;
    int known = 0, changed = 0;
    os_mutex_lock(&lock);
    const int i = td_slot(td, 0);
    if (i >= 0 && tds[i].state) {
        known = 1;
        const uint8_t want = to_cache ? TD_CACHED : TD_LIVE;
        if (tds[i].state != want && tds[i].state != TD_ALIAS) {
            changed = 1;
            tds[i].state = want;
            if (to_cache) os_atomic_inc(&n_cached_now);
            else os_atomic_dec(&n_cached_now);
        }
    }
    os_mutex_unlock(&lock);
    if (!known) {
        os_atomic_inc(&n_unknown);
        return;
    }
    os_atomic_inc(to_cache ? &n_to_cache : &n_from_cache);
    const nvn_tex *t = tex_of(td);
    if (changed && t) gpu_texture_cached(t, to_cache);
}

/* destroyed (its NVN texture is finalized next, and released as any finalize) */
void hr_host_texture_destroyed(void *data) {
    if (!assets_on()) return;
    const uint64_t td = (uint64_t)(uintptr_t)data;
    int was_cached = 0;
    os_mutex_lock(&lock);
    const int i = td_slot(td, 0);
    if (i >= 0) {
        was_cached = tds[i].state == TD_CACHED;
        if (was_cached) os_atomic_dec(&n_cached_now);
        tds[i].state = 0;
    }
    os_mutex_unlock(&lock);
    os_atomic_inc(&n_destroyed);
    const nvn_tex *t = tex_of(td);
    if (was_cached && t) gpu_texture_cached(t, 0);
}

/* the td's NVN object initialized again over other memory (null: done): nvn_native.c then keeps the object's serial
   through its Finalize + Initialize and tells the back end nothing (its image and registration follow the object) */
static _Thread_local const void *tl_moving;
const void *game_texture_moving(void) { return tl_moving; }
void hr_host_texture_moving(const void *nvn_texture) {
    const nvn_tex *t = (const nvn_tex *)nvn_texture;
    if (!t || !assets_on()) {
        tl_moving = NULL;
        return;
    }
    tl_moving = t->magic == NVN_MAGIC('T', 'E', 'X', 0) && t->serial ? (const void *)t : NULL;
    os_atomic_inc(&n_moves);
}

/* The texture heap's compaction (libs: agl_HeapCompaction.cpp) copies each moved block twice, into its work area and
   on to the block's new place, with the console's memcpy. Here most of the heap is never written: the back end has the
   texels (hr_host_texture_load), so a block's bytes are its header and zeros. A memcpy of the zeros made every page it
   wrote resident, about 2.1 GB after a few scene changes. The copy here gives the same bytes and writes only what is
   not zero: by destination page, a part whose source is all zero (or unbacked) is left as it is when it already reads
   zero, released when it is a whole page, else zeroed; any other part is copied. tex.verify_moves checks each copy: the
   bytes equal, and the pages left or released unbacked still unbacked. */
static volatile int64_t n_hc_copies, n_hc_bytes, n_hc_copied, n_hc_left, n_hc_released, n_hc_zeroed, n_hc_checked, n_hc_bad;
static int bytes_zero(const uint8_t *p, size_t n) {
    for (; n && ((uintptr_t)p & 7); n--, p++) if (*p) return 0;
    for (; n >= 8; n -= 8, p += 8) if (*(const uint64_t *)p) return 0;
    for (; n; n--, p++) if (*p) return 0;
    return 1;
}
/* (no page of [p, p + n) backed: it reads zero without being read) */
static int unbacked(const void *p, size_t n, size_t pg) {
    const uintptr_t lo = (uintptr_t)p & ~(uintptr_t)(pg - 1), hi = ((uintptr_t)p + n + pg - 1) & ~(uintptr_t)(pg - 1);
    uint8_t v[4];
    if ((hi - lo) / pg > sizeof v || os_mem_resident((const void *)lo, (size_t)(hi - lo), v)) return 0;
    for (size_t i = 0; i < (hi - lo) / pg; i++) if (v[i] & 1) return 0;
    return 1;
}
/* (each page of [p, p + n) unbacked or its part zero: no unbacked page is read, which would map the zero page) */
static int reads_zero(const uint8_t *p, size_t n, size_t pg) {
    while (n) {
        size_t k = pg - ((uintptr_t)p & (pg - 1));
        if (k > n) k = n;
        if (!unbacked(p, k, pg) && !bytes_zero(p, k)) return 0;
        p += k, n -= k;
    }
    return 1;
}
/* (the same bytes at d and s, d's part within a page, each unbacked page taken as zeros without being read) */
static int same_bytes(const uint8_t *d, const uint8_t *s, size_t n, size_t pg) {
    if (unbacked(d, n, pg)) return reads_zero(s, n, pg);
    while (n) {
        size_t k = pg - ((uintptr_t)s & (pg - 1));
        if (k > n) k = n;
        if (unbacked(s, k, pg) ? !bytes_zero(d, k) : memcmp(d, s, k) != 0) return 0;
        d += k, s += k, n -= k;
    }
    return 1;
}
void hr_host_texheap_copy(uint64_t to, uint64_t from, uint64_t size) {
    static int verify = -1, keep = -1;
    if (verify < 0) verify = setting_bool(SET_TEX_VERIFY_MOVES), keep = setting_bool(SET_KEEP_FREED_PAGES);
    if (!size) return;
    uint8_t *d = (uint8_t *)GP(to);
    const uint8_t *s = (const uint8_t *)GP(from);
    os_atomic_inc(&n_hc_copies);
    os_atomic_add(&n_hc_bytes, (int64_t)size);
    if (d < s + size && s < d + size) {   /* (the engine's blocks never overlap; if they did, its memcpy's bytes) */
        memmove(d, s, (size_t)size);
        return;
    }
    const size_t pg = (size_t)os_page_size();
    int64_t copied = 0, left = 0, released = 0, zeroed = 0, bad = 0;
    for (uint64_t off = 0; off < size;) {
        uint8_t *dp = d + off;
        size_t n = pg - ((uintptr_t)dp & (pg - 1));
        if (n > size - off) n = (size_t)(size - off);
        const uint8_t *sp = s + off;
        off += n;
        if (!reads_zero(sp, n, pg)) {
            memcpy(dp, sp, n);
            copied++;
        } else {
            const int was_unbacked = unbacked(dp, n, pg);
            int release = 0;
            if (was_unbacked || bytes_zero(dp, n)) {
                left++;
            } else if (n == pg && !keep) {
                hos_mem_discard((uint64_t)(uintptr_t)dp, n);
                released++;
                release = 1;
            } else {
                memset(dp, 0, n);
                zeroed++;
            }
            /* (the claim: a page left unbacked, or released, is unbacked after the copy) */
            if (verify && (was_unbacked || release) && !unbacked(dp, n, pg)) bad++;
        }
        if (verify && !same_bytes(dp, sp, n, pg)) bad++;
    }
    os_atomic_add(&n_hc_copied, copied);
    os_atomic_add(&n_hc_left, left);
    os_atomic_add(&n_hc_released, released);
    os_atomic_add(&n_hc_zeroed, zeroed);
    if (verify) {
        os_atomic_inc(&n_hc_checked);
        if (bad) {
            os_atomic_add(&n_hc_bad, bad);
            hos_log("assets: texture heap move %#llx <- %#llx (%llu bytes): %lld checks failed", (unsigned long long)to,
                    (unsigned long long)from, (unsigned long long)size, (long long)bad);
        }
    }
}

void texdata_line(char *out, size_t cap) {
    snprintf(out, cap, "texture events: created %lld, aliases %lld, moved %lld, released to the cache %lld, taken back %lld, "
             "destroyed %lld; in the cache now %lld (unknown tds %lld, table full %lld); the heap's compaction copied %lld blocks "
             "(%lld MB): pages copied %lld, left unbacked or zero %lld, released %lld, zeroed %lld; checked %lld, of them differing %lld",
             (long long)n_created, (long long)n_aliases, (long long)n_moves, (long long)n_to_cache, (long long)n_from_cache,
             (long long)n_destroyed, (long long)n_cached_now, (long long)n_unknown, (long long)n_full, (long long)n_hc_copies,
             (long long)(n_hc_bytes >> 20), (long long)n_hc_copied, (long long)n_hc_left, (long long)n_hc_released,
             (long long)n_hc_zeroed, (long long)n_hc_checked, (long long)n_hc_bad);
}

/* The cache eviction driven by VRAM, not by the texture heap's bytes. The manager's per-frame update (libs:
   agl::TextureDataMgr::Update) destroys cached (count 0) textures while the heap's free bytes are under the threshold
   it asks for here (TextureCacheRejectionThreshold, 120 MB, unless VRAM is short; docs/direct/texture-streaming.md). The
   heap's bytes say nothing about VRAM here (the store's BC images are 1-2x the console's bytes, the console's texels are
   never copied). So the threshold is raised: the manager then evicts LRU textures until its heap has that many more bytes
   free (or nothing is cached), in its own order and through its own destroy. The back end has no policy: it reports its
   figures and frees what the manager destroys. Two triggers, the larger raise wins:
   - The budget: this process's texture images (gpu_vram_textures: the store's images, less those waiting to be destroyed)
     against tex.budget_mb, by default three quarters of the VRAM heap less the rest of this process's use of it (targets,
     pool buffers, the driver's), never below kBudgetFloor. Over it, the manager evicts until the textures are kBudgetSlack
     under it (hysteresis: a scene that sits at the budget does not evict and reload every frame). Without it the cache
     filled until the card was nearly full, as far as other processes left room.
   - Free VRAM: the driver's budget minus usage of the heap (other processes count), plus images already waiting to be
     destroyed, against kVramMargin, 1.5 GB: what a scene change allocates before the game releases the old scene's textures
     (the scene route, m6f_s5_d: the device-local usage rose by 0.6-1.4 GB across a load, store images 0.6 GB and the new
     scene's targets), so that a load that starts at the margin does not exhaust VRAM.
   kBudgetFloor: what the console's texture heap (2,432 MB) holds after the store's expansion (BC7 for ASTC, about 1.8x). */
#define kVramMargin (1536ll << 20)
#define kBudgetFloor (4378ll << 20)
#define kBudgetSlack (256ll << 20)
static volatile int64_t n_vram_evicted, n_vram_frames, n_budget_frames, last_free_vram = -1, last_line;
static int64_t budget_of(const int64_t f[3]) {
    static int64_t set = -1;
    if (set < 0) set = setting_int(SET_TEX_BUDGET_MB) << 20;
    if (set) return set;
    if (f[0] < 0 || f[1] <= 0 || f[2] < 0) return -1;
    const int64_t room = f[1] / 4 * 3 - (f[2] - f[0]);
    return room > kBudgetFloor ? room : kBudgetFloor;
}
uint64_t hr_host_texture_eviction_threshold(uint64_t heap_free, uint64_t game_thr) {   /* DEVIATION(texture-eviction-vram) */
    static int64_t raised_at = -1;   /* (n_destroyed when the last raise was answered: its evictions are counted at the next call) */
    if (raised_at >= 0) {
        os_atomic_add(&n_vram_evicted, n_destroyed - raised_at);
        raised_at = -1;
    }
    if (!assets_on()) return game_thr;
    const int64_t vf = gpu_vram_free();
    int64_t f[3] = {-1, -1, -1};
    gpu_vram_textures(f);
    last_free_vram = vf;
    const int64_t budget = budget_of(f);
    static int evicting;   /* (over the budget: until kBudgetSlack under it) */
    if (budget > 0 && f[0] >= 0) evicting = f[0] > budget || (evicting && f[0] > budget - kBudgetSlack);
    uint64_t want = 0;
    if (evicting && n_cached_now > 0) want = heap_free + (uint64_t)(f[0] - (budget - kBudgetSlack));
    if (vf >= 0 && vf < kVramMargin && n_cached_now > 0 && heap_free + (uint64_t)(kVramMargin - vf) > want)
        want = heap_free + (uint64_t)(kVramMargin - vf);
    if (hos_present_count / 600 != last_line / 600) {
        last_line = hos_present_count;
        hos_log("assets: VRAM eviction: textures %lld MB of a budget of %lld MB (%s), free VRAM %lld MB (margin %lld MB), "
                "textures in agl's cache %lld, evicted for VRAM %lld in %lld frames (%lld of them over the budget)",
                (long long)(f[0] >> 20), (long long)(budget >> 20), setting_int(SET_TEX_BUDGET_MB) ? "tex.budget_mb" : "derived",
                (long long)(vf >> 20), (long long)(kVramMargin >> 20), (long long)n_cached_now, (long long)n_vram_evicted,
                (long long)n_vram_frames, (long long)n_budget_frames);
    }
    if (want <= game_thr) return game_thr;
    raised_at = n_destroyed;
    os_atomic_inc(&n_vram_frames);
    if (evicting) os_atomic_inc(&n_budget_frames);
    return want;
}
