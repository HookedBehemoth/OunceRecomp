/* The terrain's tiles (terrain_tile_load, the game's): each tile's texels kept by the address of their storage and given to
   the textures made there (docs/direct/terrain-texels.md). The other textures are libs' (ounce_TextureStore.h). */
#include "hos.h"
#include "patches.h"
#include "nvn_pool_role.h"
#include "hos_ledger.h"
#include "rx_nvn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "os.h"
#include "../../../hrhost/hr_host.h"

int nvn_tex_live_at(uint64_t gpu, nvn_tex *out);
int nvn_tex_live_containing(uint64_t gpu, nvn_tex *out);
int nvn_fmt_bpb(int format, int *bw, int *bh);
extern const char *hos_romfs_dir;
extern volatile int64_t hos_present_count;   /* display.c */

static volatile int64_t n_tiles_unconv, n_tile_notex, n_tile_badsite, n_tile_inside, n_tile_held, n_tile_held_max, n_tile_dropped,
    n_tile_kept_given, n_tile_kept_other, n_tile_freed;
static bl_stats tiles_bl;

static int tiles_on(void) {
    static int on = -1;
    if (on < 0) on = !setting_bool(SET_DBG_NOASSETS), assets_tilelog = setting_bool(SET_DBG_TILELOG);
    return on;
}
void assets_tiles_log(void) {   /* (every 600 presents) */
    hos_log("assets: terrain tiles %lld deswizzled (%lld MB, %.1f ms, %.3f ms the longest), %lld placeholders, %lld with no texture, "
            "%lld odd sites, held for their texture %lld (storage addresses kept %ld now, %lld at most, %lld dropped, %lld let go as their "
            "storage was reused or its pool finalized; given to textures initialized there %lld, a texture of another size there %lld)",
            (long long)tiles_bl.uploads, (long long)(tiles_bl.bytes >> 20), tiles_bl.ns / 1e6, tiles_bl.max_ns / 1e6,
            (long long)n_tiles_unconv, (long long)n_tile_notex, (long long)n_tile_badsite, (long long)n_tile_held, assets_tiles_pending,
            (long long)n_tile_held_max, (long long)n_tile_dropped, (long long)n_tile_freed, (long long)n_tile_kept_given,
            (long long)n_tile_kept_other);
}

/* ---- the tiles' bytes, kept by storage address ----
   The memcpy below writes nothing (the direct back end never reads texture storage), so the bytes it would have left in
   the storage are kept here, by the storage's address, as the storage would keep them: given to the texture live there
   (if any), and to every texture initialized there later whose linear size they are, until another tile is copied
   there; the back end takes them only into an image nothing has written yet (GPU_TEXELS_TERRAIN_KEPT: an image of
   that storage and shape that still holds what was written into it holds the storage's content already). The game does
   initialize tile textures again over storage it does not copy into again (walking in Hyrule Field: the height and
   material tiles at present ~990, whose first textures it had finalized; their new images were empty, the floor at
   height 0 and the foliage over it lit from garbage), so a texture taking them does not end them.
   The bytes of a storage address are let go when its storage is used for something else, as the storage's own bytes
   would be overwritten: a texture initialized over part of it at another address, a tile copied over part of it at
   another address, or its pool finalized (assets_pool_finalized). Kept only by address, they grew with every address
   the terrain streamed into (418 MB at 214 s of play), as the texture heap hands tile storage out at new addresses. */
#define TILES_HELD 4096   /* (storage addresses held at once; Hyrule Field uses ~150) */
volatile long assets_tiles_pending;
volatile long assets_tilelog;
typedef struct { uint64_t dst; uint8_t *bytes; uint32_t n; } HeldTile;
static HeldTile held[TILES_HELD];   /* (sorted by dst, assets_tiles_pending of them) */
static os_rwlock held_lock = OS_RWLOCK_INIT;
/* the first entry at or above dst (held_lock held) */
static long held_lower(uint64_t dst) {
    long lo = 0, hi = assets_tiles_pending;
    while (lo < hi) {
        const long m = (lo + hi) / 2;
        if (held[m].dst < dst) lo = m + 1; else hi = m;
    }
    return lo;
}
static void held_remove(long i) {   /* (held_lock exclusive) */
    hos_ledger_frees(HL_TILES, held[i].bytes);
    free(held[i].bytes);
    memmove(&held[i], &held[i + 1], (size_t)(assets_tiles_pending - i - 1) * sizeof *held);
    os_atomic_dec(&assets_tiles_pending);
    os_atomic_inc(&n_tile_freed);
}
/* the entries whose bytes [dst, dst + n) overlaps [lo, hi), except the one at keep (held_lock exclusive) */
static void held_drop_overlapping(uint64_t lo, uint64_t hi, uint64_t keep) {
    long i = held_lower(lo);
    while (i > 0 && held[i - 1].dst + held[i - 1].n > lo) i--;   /* (tiles are far smaller than the gaps between them) */
    while (i < assets_tiles_pending && held[i].dst < hi) {
        if (held[i].dst != keep && held[i].dst + held[i].n > lo) held_remove(i);
        else i++;
    }
}
/* the bytes copied to dst now kept (the newer ones replace what was kept there) */
static int tile_keep(uint64_t dst, const uint8_t *src, uint32_t n) {
    uint8_t *b = (uint8_t *)hos_ledger_took(HL_TILES, malloc(n));
    if (!b) return 0;
    memcpy(b, src, n);
    os_rwlock_lock(&held_lock);
    held_drop_overlapping(dst, dst + n, dst);
    const long i = held_lower(dst);
    if (i < assets_tiles_pending && held[i].dst == dst) {
        hos_ledger_frees(HL_TILES, held[i].bytes), free(held[i].bytes);
    } else if (assets_tiles_pending == TILES_HELD) {
        os_rwlock_unlock(&held_lock);
        hos_ledger_frees(HL_TILES, b);
        free(b);
        os_atomic_inc(&n_tile_dropped);
        return 0;
    } else {
        memmove(&held[i + 1], &held[i], (size_t)(assets_tiles_pending - i) * sizeof *held);
        const long live = os_atomic_inc(&assets_tiles_pending);
        if (live > n_tile_held_max) n_tile_held_max = live;
    }
    held[i] = (HeldTile){dst, b, n};
    os_rwlock_unlock(&held_lock);
    return 1;
}
/* (game_hooks.h, through hooks.c) a pool finalized: the bytes kept for its storage go */
void assets_pool_finalized(uint64_t gpu, uint64_t size) {
    if (!assets_tiles_pending) return;
    os_rwlock_lock(&held_lock);
    held_drop_overlapping(gpu, gpu + size, UINT64_MAX);
    os_rwlock_unlock(&held_lock);
}
static void tile_upload_as(uint32_t source, const nvn_tex *t, const uint8_t *src, uint32_t n);
void assets_texture_init(const void *tex) {
    const nvn_tex *t = (const nvn_tex *)tex;
    if (!t->gpu) return;
    if (assets_tilelog && t->d.width == 260) {   /* debug.tilelog= tile-sized textures initialized */
        extern volatile int64_t hos_present_count;
        hos_log("tilelog: present %lld init %#llx %ux%ux%u format %#x serial %llu", (long long)hos_present_count,
                (unsigned long long)t->gpu, t->d.width, t->d.height, t->d.depth, t->d.format, (unsigned long long)t->serial);
    }
    if (!assets_tiles_pending) return;
    const uint64_t want = t->L.size;
    int given = 0, other = 0, overlaps = 0;
    os_rwlock_lock_shared(&held_lock);   /* (the upload under it: a copy to that storage replaces the bytes only exclusively) */
    long i = held_lower(t->gpu);
    if (i < assets_tiles_pending && held[i].dst == t->gpu) {
        /* (a texture of another storage size there: its initialization writes no memory, so the bytes stay for a later
           one) */
        if (held[i].n == want) tile_upload_as(GPU_TEXELS_TERRAIN_KEPT, t, held[i].bytes, held[i].n), given = 1;
        else other = 1;
        i++;
    }
    /* (another address inside this texture's storage, or one before it whose bytes reach into it: that storage is this
       texture's now) */
    overlaps = (i < assets_tiles_pending && held[i].dst < t->gpu + want) ||
               (i > 0 && held[i - 1].dst != t->gpu && held[i - 1].dst + held[i - 1].n > t->gpu);
    os_rwlock_unlock_shared(&held_lock);
    if (overlaps && want) {
        os_rwlock_lock(&held_lock);
        held_drop_overlapping(t->gpu, t->gpu + want, t->gpu);
        os_rwlock_unlock(&held_lock);
    }
    if (given) os_atomic_inc(&n_tile_kept_given);
    if (other) os_atomic_inc(&n_tile_kept_other);
}

/* (an At row, a PATCH_AT declaration, runtime/patch.h) f_80c17040+0x544: memcpy(x0 the tile texture's storage, x1 the record's
   blob B, x2 its size), x11 the record. Returns the size the memcpy copies: 0 when the tile went to its texture */
PATCH_AT(0x80c17580, word(0x9a8803e1), after, x2, assets_tile, as(x0, dst), as(x1, src), as(x2, size), as(x11, rec)) {
    if (!tiles_on()) return size;
    const uint32_t n = (uint32_t)size;
    if (!hos_guest_range(rec + 0x2c, 8) || src != rec + 0x2c + (uint64_t)(int64_t)(int32_t)G32(rec + 0x2c) || n != G32(rec + 0x30)) {
        if (os_atomic_inc(&n_tile_badsite) <= 5)
            hos_log("assets: terrain: the memcpy site with x1 %#llx x2 %#x, not record %#llx's blob: left alone",
                    (unsigned long long)src, n, (unsigned long long)rec);
        return size;
    }
    nvn_tex t;
    {   /* debug.tilelog (diagnosis): every tile memcpy, where it went */
        static int tl = -1;
        if (tl < 0) tl = setting_bool(SET_DBG_TILELOG);
        if (tl) {
            extern volatile int64_t hos_present_count;
            nvn_tex lt;
            const int live = nvn_tex_live_at(dst, &lt) || nvn_tex_live_containing(dst, &lt);
            hos_log("tilelog: present %lld memcpy dst %#llx %u bytes: %s %#llx %ux%ux%u format %#x serial %llu", (long long)hos_present_count,
                    (unsigned long long)dst, n, live ? "live texture" : "no texture (held)", live ? (unsigned long long)lt.gpu : 0ull,
                    live ? lt.d.width : 0, live ? lt.d.height : 0, live ? lt.d.depth : 0, live ? lt.d.format : 0,
                    live ? (unsigned long long)lt.serial : 0ull);
        }
    }
    const uint64_t dst_gpu = nvn_cpu_to_gpu(dst);
    const uint64_t key_gpu = dst_gpu ? dst_gpu : dst;
    const int kept = tile_keep(key_gpu, GP(src), n);   /* (what the storage holds now, for every texture made over it) */
    if (!nvn_tex_live_at(key_gpu, &t) && !nvn_tex_live_containing(key_gpu, &t)) {
        /* (its texture is initialized after the copy: the kept bytes go to it then, assets_texture_init) */
        if (!kept) {
            if (os_atomic_inc(&n_tile_notex) <= 5)
                hos_log("assets: terrain: no texture at %#llx (a tile of %u bytes) and no room to keep it: left alone",
                        (unsigned long long)dst, n);
            return size;
        }
        os_atomic_inc(&n_tile_held);
        return 0;
    }
    if (key_gpu != t.gpu && os_atomic_inc(&n_tile_inside) <= 5)
        hos_log("assets: terrain: a tile at %#llx inside texture %#llx (%ux%ux%u, format %#x, target %d, %llu bytes, layer %llu bytes)",
                (unsigned long long)dst, (unsigned long long)t.gpu, t.d.width, t.d.height, t.d.depth, t.d.format, t.d.target,
                (unsigned long long)t.L.size, (unsigned long long)t.L.layer_size);
    tile_upload_as(GPU_TEXELS_TERRAIN, &t, GP(src), n);
    return 0;   /* (the memcpy copies nothing: the storage stays unwritten) */
}

static void tile_upload_as(uint32_t source, const nvn_tex *t, const uint8_t *src, uint32_t n) {
    if (nvn_texels_storage(source, t, src, n, &tiles_bl)) return;
    gpu_texels(GPU_TEXELS_TERRAIN, t, 0, 0, &(NVNcopyRegion){0, 0, 0, (int)t->d.width, (int)t->d.height, 1}, NULL, 0, 0);
    if (os_atomic_inc(&n_tiles_unconv) <= 5)
        hos_log("assets: terrain: a tile of %u bytes for texture %#llx (%ux%ux%u, format %#x, storage %llu bytes): the placeholder", n,
                (unsigned long long)t->gpu, t->d.width, t->d.height, t->d.depth, t->d.format, (unsigned long long)t->L.size);
}

