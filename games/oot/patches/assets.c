/* The host's side of prepared assets for the direct back end (the hooks are
   the ones traced in work/assets/native/asset-path.md 3.4 and 7.3, on branch agent/assets1). Direct mode only
   (debug.noassets turns every patch here off, for a before/after).

   The store: prepared=<folder> (default the game folder's prepared/, which every ounce build makes): <folder>/tex is
   the texture store the back end maps (gpu_assets_open).

   Texture loads (agl::TextureData), each tied to its BNTX record and handed to the back end (gpu_asset_load) before the
   texture's nvnTextureInitialize, which then makes the image from the store:
     - f_80798690 loadImage_(td, ctx, src): the BNTX is found back from src (its data in the decompressed file), the
       texture by its name, descriptor and place there; the NVN texture is [td+0xd8]+0x10. The copy into the asset heap
       (pool 127) is skipped (x2 = 0: no memcpy, memmove or flush; f_807987d0 still runs): the back end never reads
       texture storage, so for a texture with no record too.
     - f_80798b60 (ui2d) and f_80792bd0 (in-place BNTX) note their file (x0 / x1) for this thread while they run; at
       f_80798920 (nn::gfx TextureImpl::Initialize(obj, device, info, ...)) inside them, info - 0x10 is the file's own
       BRTI and obj + 0x10 the NVN texture.
     - f_807982f0 rebind_(td, ...) (compaction's move, Replace's swap): the object is initialized again: the same record.
     - f_807da480, the compaction step: the movers copy a moved texture's bytes only when byte [worker+0x1f21] is 1 (and
       no copier object is set); it is cleared at every step, so compaction moves no texels (nothing reads them).
     - f_83537d90 replaceLoad_: counted (its copy is not skipped; none was seen in A0's trace).
   Game patches (texels no NVN call carries), as region uploads into the texture's image (gpu_texels):
     - terrain: f_80c17040+0x544, the memcpy of a tile record's GPU blob B (x1, x2 bytes) into the tile texture's storage
       (x0): B is the storage's block-linear bytes; its level 0 is deswizzled (nvn_tex_level0_linear) and uploaded instead.
       A B that is not its texture's storage size is the placeholder, counted; the memcpy copies nothing either way.
     - the text boxes' glyph textures: f_8152f540 (the shelf packer: cache, &x, &y, w, h) notes the cell for this thread;
       after f_81539300 (the plot) has written it into the texture ([cache+0xf0], pitch [cache+0x140]), the cell
       x..x+w+4, y..y+h+3 grows the texture's rectangle, which goes up when ui_text_box_glyphs_update (f_80e6e0e0)
       returns. ui_text_box_set_string (f_80459680) given the text the box already holds raises no relayout
       (docs/direct/terrain-texels.md).
   A line every 10 s: the asset heap's resident pages and the guest memory's (mincore), the copies skipped. */
#include "hos.h"
#include "patches.h"
#include "nvn_pool_role.h"
#include "hos_ledger.h"
#include "rx_nvn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "os.h"
void f_80798b60(Ctx *), f_80792bd0(Ctx *), f_80f6c580(Ctx *), f_8152f540(Ctx *), f_81539300(Ctx *);   /* (lifted functions the host calls by name: a code pointer is a host function pointer) */

int nvn_tex_live_at(uint64_t gpu, nvn_tex *out);
int nvn_tex_live_containing(uint64_t gpu, nvn_tex *out);
int nvn_fmt_bpb(int format, int *bw, int *bh);
extern const char *hos_romfs_dir;
extern volatile int64_t hos_present_count;   /* display.c */

static volatile int64_t n_loads, n_load_skipped, n_load_bytes, n_inplace, n_rebind, n_compaction, n_compaction_cleared,
    n_replace, n_tiles_unconv, n_tile_notex, n_tile_badsite, n_glyphs,
    n_glyph_notex, n_rebind_logged, n_tile_inside, n_tile_held, n_tile_held_max, n_tile_dropped,
    n_tile_kept_given, n_tile_kept_other, n_glyph_uploads, n_glyph_updates, n_text_same, n_tile_freed;

static bl_stats tiles_bl;

static int on_ = -1;
int assets_on(void) {
    if (on_ < 0) on_ = !setting_bool(SET_DBG_NOASSETS);
    return on_;
}

/* ---- the prepared folder ---- */
static char prepared[1024];
static const char *prepared_dir(void) {
    static int done;
    if (done) return prepared[0] ? prepared : NULL;
    done = 1;
    const char *e = setting_str(SET_PREPARED);
    if (*e) snprintf(prepared, sizeof prepared, "%s", e);
    else {   /* (the game folder's prepared/: ounce build makes it) */
        char exe[1024];
        const int n = os_exe_path(exe, sizeof exe);
        char *slash = n ? strrchr(exe, '/') : NULL;
        if (slash) *slash = 0;
        snprintf(prepared, sizeof prepared, "%s/prepared", slash ? exe : ".");
    }
    char real[1024];
    if (realpath(prepared, real)) snprintf(prepared, sizeof prepared, "%s", real);
    hos_log("assets: the prepared store: %s (prepared)", prepared);
    return prepared;
}

/* ---- the asset heap (pool 127) and the memory line ---- */
static uint64_t heap_lo, heap_hi;
static void mem_line(void *arg) {
    (void)arg;
    const long pg = (long)os_page_size();
    for (;;) {
        os_sleep_ns(10000LL * 1000000);
        uint64_t heap_res = 0;
        const uint64_t guest_res_bytes = hos_mem_resident();
        unsigned char *v = heap_hi > heap_lo ? (unsigned char *)malloc((size_t)((heap_hi - heap_lo) / (uint64_t)pg) + 2) : NULL;
        if (v && heap_hi > heap_lo) {
            const uint64_t lo = heap_lo & ~(uint64_t)(pg - 1);
            if (!os_mem_resident((void *)(uintptr_t)lo, (size_t)(heap_hi - lo), v))
                for (uint64_t i = 0; i < (heap_hi - lo) / (uint64_t)pg; i++) heap_res += v[i] & 1;
        }
        free(v);
        hos_log("assets: resident: the asset heap %llu of %llu MB, guest memory %llu MB; copies skipped: loads %lld of %lld "
                "(%lld MB), compaction steps %lld (copy flag cleared %lld); in-place textures %lld, rebinds "
                "%lld, replaced %lld; terrain tiles %lld deswizzled (%lld MB, %.1f ms, %.3f ms the longest), %lld placeholders, %lld with no texture, "
                "%lld odd sites, held for their texture %lld (storage addresses kept %ld now, %lld at most, %lld dropped, %lld let go as their "
                "storage was reused or its pool finalized; given to textures initialized there %lld, a texture of another size there %lld); glyph cells %lld (%lld with no texture) in %lld uploads, from %lld text box "
                "updates; texts set again unchanged %lld%s",
                (unsigned long long)(heap_res * (uint64_t)pg >> 20), (unsigned long long)((heap_hi - heap_lo) >> 20),
                (unsigned long long)(guest_res_bytes >> 20), (long long)n_load_skipped,
                (long long)n_loads, (long long)(n_load_bytes >> 20),
                (long long)n_compaction, (long long)n_compaction_cleared, (long long)n_inplace, (long long)n_rebind,
                (long long)n_replace, (long long)tiles_bl.uploads, (long long)(tiles_bl.bytes >> 20), tiles_bl.ns / 1e6,
                tiles_bl.max_ns / 1e6, (long long)n_tiles_unconv,
                (long long)n_tile_notex, (long long)n_tile_badsite, (long long)n_tile_held, assets_tiles_pending, (long long)n_tile_held_max,
                (long long)n_tile_dropped, (long long)n_tile_freed, (long long)n_tile_kept_given, (long long)n_tile_kept_other, (long long)n_glyphs, (long long)n_glyph_notex,
                (long long)n_glyph_uploads, (long long)n_glyph_updates, (long long)n_text_same,
                assets_on() ? "" : " (debug.noassets= the patches are off)");
        {   /* (the glyph work of the last 10 s, a frame: the smoke test's glyph_up) */
            static int64_t was[5];
            const int64_t now[5] = {n_glyphs, n_glyph_uploads, n_glyph_updates, n_text_same, hos_present_count};
            hos_log("assets: glyphs over the last %lld presents: %lld cells, %lld uploads, %lld text box updates; %lld texts set "
                    "again unchanged", (long long)(now[4] - was[4]), (long long)(now[0] - was[0]), (long long)(now[1] - was[1]),
                    (long long)(now[2] - was[2]), (long long)(now[3] - was[3]));
            memcpy(was, now, sizeof was);
        }
        if (assets_on()) {
            char b[512];
            texdata_line(b, sizeof b);
            hos_log("assets: %s", b);
        }
    }
}

static volatile int32_t started;
static os_mutex start_lock = OS_MUTEX_INIT;
static int store_ok;
static void start(void) {
    os_thread_release(os_thread_start(mem_line, NULL, 0, "assets mem"));
    if (!assets_on()) return;
    assets_tilelog = setting_bool(SET_DBG_TILELOG);
    const char *d = prepared_dir();
    char tex[1100];
    snprintf(tex, sizeof tex, "%s/tex", d ? d : ".");
    store_ok = rx_direct()->assets_open(tex) > 0;
}
static int ready(void) {   /* (the memory line runs, and with the patches on (not debug.noassets), the store is open) */
    if (!os_atomic_load(&started)) {   /* (once, and the others wait until it is done) */
        os_mutex_lock(&start_lock);
        if (!started) start(), os_atomic_store(&started, 1);
        os_mutex_unlock(&start_lock);
    }
    return assets_on();
}

static void find_heap(uint64_t slot) {
    static volatile int32_t done;
    if (done || os_atomic_xchg(&done, 1)) return;
    uint64_t gpu_lo = 0, cpu_lo = 0, sz = 0;
    if (nvn_pool_range_of_cpu(slot, &gpu_lo, &cpu_lo, &sz)) {
        heap_lo = cpu_lo, heap_hi = cpu_lo + sz;
        hos_log("assets: the asset heap: pool GPU %#llx (CPU %#llx) + %llu MB (%s)", (unsigned long long)gpu_lo,
                (unsigned long long)cpu_lo, (unsigned long long)(sz >> 20),
                sz == 0x98000000ull ? "pool 127's size" : "not pool 127's size");
        if (assets_on()) rx_direct()->asset_pool(gpu_lo, gpu_lo + sz);
        return;
    }
    hos_log("assets: the asset heap's pool not found (slot %#llx)", (unsigned long long)slot);
}

/* ---- BNTX helpers (relocated by the loader: absolute pointers, else offsets in the file) ---- */
static const char *bstr(uint64_t p, uint32_t *len) {
    if (!p || !hos_guest_range(p, 2)) return NULL;
    const uint16_t n = *(const uint16_t *)GP(p);
    if (!hos_guest_range(p + 2, n)) return NULL;
    *len = n;
    return (const char *)GP(p + 2);
}
#define REL(bntx, p) ((p) < (bntx) ? (p) + (bntx) : (p))
static void key_of_brti(gpu_asset_key *k, uint64_t brti) {
    k->format = G32(brti + 0x1c), k->width = G32(brti + 0x24), k->height = G32(brti + 0x28), k->layers = G32(brti + 0x30);
    k->mips = *(const uint16_t *)GP(brti + 0x16), k->image_size = G32(brti + 0x50);
}
/* the BRTI's index in its BNTX (by its table entry, or by its name when brti is a copy); -1: not there */
static int index_in(uint64_t bntx, uint64_t brti, const char *nm, uint32_t nl, uint64_t *file_brti) {
    const uint32_t n = G32(bntx + 0x24);
    const uint64_t tbl = REL(bntx, G64(bntx + 0x28));
    for (uint32_t i = 0; i < n && i < 8192 && hos_guest_range(tbl + 8 * i, 8); i++) {
        const uint64_t b = REL(bntx, G64(tbl + 8 * i));
        if (b == brti) return *file_brti = b, (int)i;
        uint32_t fl = 0;
        const char *fn = nm && hos_guest_range(b, 0xa0) ? bstr(REL(bntx, G64(b + 0x60)), &fl) : NULL;
        if (fn && fl == nl && !memcmp(fn, nm, nl)) return *file_brti = b, (int)i;
    }
    return -1;
}

/* texdata_from_texture_info (agl::TextureDataMgr's TextureData from a TextureInfo): the game's code made the texture and
   its texels (gfx_system_init's DummyTextureForEvent): its load is GPU_ASSET_CPU, and the texels go to the image after
   the load initialized the texture (cpu_texels) */
static _Thread_local int tl_cpu_made;
PATCH_FUNC(0x809ee930, word(0xd503237f), body(0x6ea86342c03d505e), aapcs, x0, assets_texture_info, orig) {
    tl_cpu_made++;
    const uint64_t r = guest_orig(orig);
    tl_cpu_made--;
    return r;
}
/* TextureData::loadImage_(td, ctx, src): the game's load (orig), without src when the back end takes the texels from
   the store or, for a texture the game's code made, from src after the load (nvn_texels_cpu_made) */
void diag_nodata_load(uint64_t td, uint64_t src, uint64_t lr);   /* (M4g: debug.nodata, either back end) */
static int load_image(uint64_t td, uint64_t src);
PATCH_FUNC(0x80798690, word(0xd503237f), body(0xd3402c5c84ac23f3), aapcs, x0, assets_load_image,
           orig, as(x0, td), as(x1, ctx), as(x2, src), as(x30, lr)) {
    diag_nodata_load(td, src, lr);
    const uint64_t r = guest_orig(orig, td, ctx, load_image(td, src) ? 0 : src);   /* (x2 changed: x0-x2 passed) */
    if (tl_cpu_made && assets_on() && hos_guest_range(td, 0x100) && G64(td + 0xd8)) nvn_texels_cpu_made(GP(G64(td + 0xd8) + 0x10), src);
    return r;
}
/* 1: the back end has the texture's texels; its src is not copied into the heap */
static int load_image(uint64_t td, uint64_t src) {
    const int on = ready();
    if (!hos_guest_range(td, 0x100)) return 0;
    const uint64_t brti = td + 0x58, gfx = G64(td + 0xd8);
    const uint64_t slot = hos_guest_range(G64(td + 0x18), 8) ? G64(td + 0x18) + 0x10 : 0;
    if (slot) find_heap(slot);   /* (with the patches off too: the before/after line) */
    if (!on) return 0;
    if (!gfx || G32(brti) != 0x49545242u) return 0;   /* ('BRTI') */
    gpu_asset_key k;
    memset(&k, 0, sizeof k);
    k.tex = GP(gfx + 0x10);
    k.path = tl_cpu_made ? GPU_ASSET_CPU : GPU_ASSET_LOAD;
    key_of_brti(&k, brti);
    /* (its BNTX: the store's records of its name and descriptor say where mip 0 is in their file; the one whose file
       header is that far back from src is the one: gpu_asset_load) */
    uint32_t nl = 0;
    const char *nm = bstr(G64(brti + 0x60), &nl);
    if (nm) k.name = nm, k.name_len = nl;
    k.data = src && hos_guest_range(src, 1) ? GP(src) : NULL;
    /* (M6f: a load with no data is an alias of another texture: its target's texels, tex_dedup.c) */
    const int alias = !src && tex_alias(td, &k);
    rx_direct()->asset_load(&k);
    texdata_created(td, alias);   /* (M6f: the event table) */
    os_atomic_inc(&n_loads);
    if (src) {   /* (no copy into the heap: the back end makes the image from the store, or the placeholder) */
        os_atomic_inc(&n_load_skipped);
        os_atomic_add(&n_load_bytes, G32(td + 0xa8));
        return 1;
    }
    return 0;
}

/* TextureData::rebind_(td, newBase, res, ctx) */
PATCH_AT(0x807982f0, word(0xd503237f), before, none, assets_rebind, as(x0, td), as(x1, base), as(x2, res)) {
    if (!ready()) return;
    if (!hos_guest_range(td, 0x100)) return;
    const uint64_t gfx = G64(td + 0xd8);
    os_atomic_inc(&n_rebind);
    if (!gfx) return;
    /* (res: the BRTI the texture is made from now; in a file (a streamed texture's data), its mip 0 is in that file) */
    gpu_asset_key k;
    memset(&k, 0, sizeof k);
    k.tex = GP(gfx + 0x10);
    k.path = GPU_ASSET_REBIND;
    if (res && hos_guest_range(res, 0xa0) && G32(res) == 0x49545242u) {
        key_of_brti(&k, res);
        uint32_t nl = 0;
        const char *nm = bstr(G64(res + 0x60), &nl);
        const uint64_t mt = G64(res + 0x70);
        const uint64_t mip0 = hos_guest_range(mt, 8) ? G64(mt) : 0;
        if (nm) k.name = nm, k.name_len = nl;
        if (mip0 && hos_guest_range(mip0, 1)) k.data = GP(mip0);
        if (os_atomic_inc(&n_rebind_logged) <= 12)
            hos_log("assets: rebind td %#llx new base %#llx res %#llx '%.*s' mip 0 %#llx (in the heap: %d)", (unsigned long long)td,
                    (unsigned long long)base, (unsigned long long)res, nm ? (int)nl : 0, nm ? nm : "", (unsigned long long)mip0,
                    mip0 >= heap_lo && mip0 < heap_hi);
    }
    rx_direct()->asset_load(&k);
}

/* in-place files: the file, for this thread while its textures are initialized (the game's body, orig, runs) */
static _Thread_local uint64_t tl_inplace;
static _Thread_local int tl_in_body;   /* (a call inside another's body keeps the outer file) */
static uint64_t run_inplace(GuestFn *orig, uint64_t file) {
    if (tl_in_body || !ready()) return guest_orig(orig);
    const uint64_t was = tl_inplace;
    tl_inplace = file;
    tl_in_body = 1;
    const uint64_t r = guest_orig(orig);
    tl_in_body = 0;
    tl_inplace = was;
    return r;
}
/* ResTextureFile in place (ui2d) */
PATCH_FUNC(0x80798b60, word(0xd503237f), body(0xbc01f749f0fff475), aapcs, x0, assets_inplace_res,
           orig, x0) {
    nvn_pool_role_begin(NVN_POOL_ROLE_IMAGES, "texdata_load_in_place_a");   /* (its pool holds the file's textures) */
    const uint64_t r = run_inplace(orig, x0);
    nvn_pool_role_end();
    return r;
}
PATCH_FUNC(0x80792bd0, word(0xd503237f), body(0x388a5e46c19d2d62), aapcs, x0, assets_inplace_bntx,
           orig, x1) {
    nvn_pool_role_begin(NVN_POOL_ROLE_IMAGES, "texdata_load_in_place_b");
    const uint64_t r = run_inplace(orig, x1);   /* in-place BNTX */
    nvn_pool_role_end();
    return r;
}

/* nn::gfx TextureImpl<NVN>::Initialize(obj, device, info, pool, offset, size): an in-place file's texture */
PATCH_AT(0x80798920, word(0xd503237f), before, none, assets_inplace_init, as(x0, obj), as(x2, info)) {
    const uint64_t bntx = tl_inplace;
    if (!bntx || !assets_on()) return;
    const uint64_t brti = info - 0x10;
    if (!obj || !hos_guest_range(brti, 0xa0) || G32(brti) != 0x49545242u || !hos_guest_range(bntx, 0x40) ||
        G32(bntx) != 0x58544e42u)
        return;
    gpu_asset_key k;
    memset(&k, 0, sizeof k);
    k.tex = GP(obj + 0x10);
    k.path = GPU_ASSET_INPLACE;
    key_of_brti(&k, brti);
    uint32_t nl = 0;
    const char *nm = bstr(REL(bntx, G64(brti + 0x60)), &nl);
    uint64_t file_brti = 0;
    const int index = index_in(bntx, brti, nm, nl, &file_brti);
    const uint64_t mt = REL(bntx, G64(brti + 0x70));
    const uint64_t mip0 = hos_guest_range(mt, 8) ? REL(bntx, G64(mt)) : 0;
    if (index >= 0 && nm && mip0 > bntx) k.name = nm, k.name_len = nl, k.index = (uint32_t)index, k.data_offset = (uint32_t)(mip0 - bntx);
    rx_direct()->asset_load(&k);
    os_atomic_inc(&n_inplace);
}

/* the compaction step (worker): its movers copy only with [worker+0x1f21] == 1 */
PATCH_AT(0x807da480, word(0xd503237f), before, none, assets_compaction, as(x0, w)) {
    if (!ready()) return;
    os_atomic_inc(&n_compaction);
    if (hos_guest_range(w + 0x1f21, 1) && *(uint8_t *)GP(w + 0x1f21) == 1) {
        *(uint8_t *)GP(w + 0x1f21) = 0;
        if (os_atomic_inc(&n_compaction_cleared) == 1)
            hos_log("assets: compaction (worker %#llx): its texel copies are off (byte +0x1f21 was 1)", (unsigned long long)w);
    }
}

/* TextureDataMgr replaceLoad_(replacer, td, src, size, align): counted */
PATCH_AT(0x83537d90, word(0xd503237f), before, none, assets_replace_load, as(x1, td), as(x3, size)) {
    if (!ready()) return;
    if (os_atomic_inc(&n_replace) <= 10)
        hos_log("assets: a Replace load (td %#llx, %llu bytes): its copy into the heap is not skipped", (unsigned long long)td,
                (unsigned long long)size);
}

/* agl::TextureDataMgr::InitializeHeap (f_80f6c580): its pools, the texture heap (pool 127, 2.4 GB) and the others the
   manager makes, hold texture storage only: the images role (renderer/api/nvn_pool_role.h), so nothing backs them on the GPU */
PATCH_FUNC(0x80f6c580, word(0xd503237f), body(0xd879562121f32735), aapcs, x0, assets_heap_init, orig) {
    nvn_pool_role_begin(NVN_POOL_ROLE_IMAGES, "agl::TextureDataMgr::InitializeHeap");
    const uint64_t r = guest_orig(orig);
    nvn_pool_role_end();
    return r;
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
    if (!assets_on()) return size;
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
    const int kept = tile_keep(key_gpu, GP(src), n);   /* (M6f: what the storage holds now, for every texture made over it) */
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
    rx_direct()->texels(GPU_TEXELS_TERRAIN, t, 0, 0, &(NVNcopyRegion){0, 0, 0, (int)t->d.width, (int)t->d.height, 1}, NULL, 0, 0);
    if (os_atomic_inc(&n_tiles_unconv) <= 5)
        hos_log("assets: terrain: a tile of %u bytes for texture %#llx (%ux%ux%u, format %#x, storage %llu bytes): the placeholder", n,
                (unsigned long long)t->gpu, t->d.width, t->d.height, t->d.depth, t->d.format, (unsigned long long)t->L.size);
}

/* ---- the text boxes' glyph textures ----
   A text box (nn::ui2d TextBox) draws from its own R8 glyph texture. ui_text_box_glyphs_update (f_80e6e0e0, the box in
   x0) plots only when the box is dirty: a relayout raises pane flag 0x100000, and the update then resets the texture's
   packer and plots every glyph again (ui_text_glyphs_rebuild); +0x180 bit 7 plots through ui_text_glyphs_plot. Both are
   called only from the update, and font_plot_caller_d, which tail-calls the plot, only from them (its functor,
   font_plot_caller_c, is made only in them): when the update returns, every plot of the call is done, before the draw
   that samples the texture is recorded. The cells of the call are joined into one rectangle per texture there and go
   up as one upload (on the console a plot is CPU stores into the mapped pool and costs the GPU nothing; here an upload
   is a submission). */
enum { GLYPH_PENDING = 4 };
static _Thread_local struct { int in_pack, in_plot, have; uint32_t x, y, w, h; } gl;
static _Thread_local struct {   /* (this thread's update: the textures it plotted into, each with its rectangle) */
    int depth, n;
    struct { uint64_t storage; uint32_t stride, x0, y0, x1, y1; } t[GLYPH_PENDING];
} gp;

static void glyph_upload(uint64_t storage, uint32_t stride, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    nvn_tex t;
    if (!nvn_tex_live_at(storage, &t) || stride < t.d.width) {
        if (os_atomic_inc(&n_glyph_notex) <= 5)
            hos_log("assets: glyph: no texture at %#llx (stride %u)", (unsigned long long)storage, stride);
        return;
    }
    if (x1 > t.d.width) x1 = t.d.width;
    if (y1 > t.d.height) y1 = t.d.height;
    if (x0 >= x1 || y0 >= y1) return;
    NVNcopyRegion r = {(int)x0, (int)y0, 0, (int)(x1 - x0), (int)(y1 - y0), 1};
    rx_direct()->texels(GPU_TEXELS_GLYPH, &t, 0, 0, &r, GP(storage + (uint64_t)y0 * stride + x0), stride, 0);
    os_atomic_inc(&n_glyph_uploads);
}

/* ui_text_box_glyphs_update (box, ...): its textures' rectangles go up when it returns */
PATCH_FUNC(0x80e6e0e0, word(0xd503237f), body(0x73572a17640dc9d2), aapcs, x0, assets_glyph_update, orig, as(x0, box)) {
    if (gp.depth++ == 0) gp.n = 0;
    const uint64_t r = guest_orig(orig, box);
    if (--gp.depth == 0 && gp.n) os_atomic_inc(&n_glyph_updates);
    if (gp.depth == 0)
        for (int i = 0; i < gp.n; i++) glyph_upload(gp.t[i].storage, gp.t[i].stride, gp.t[i].x0, gp.t[i].y0, gp.t[i].x1, gp.t[i].y1);
    return r;
}
PATCH_FUNC(0x8152f540, word(0xb941400c), body(0xab2b6fd8adce95a6), aapcs, x0, assets_glyph_pack,
           orig, as(x1, px), as(x2, py), as(w3, w), as(w4, h)) {   /* the shelf packer (cache, &x, &y, w, h) */
    if (gl.in_pack || !gl.in_plot || !assets_on()) return guest_orig(orig);
    gl.in_pack = 1;
    const uint64_t r = guest_orig(orig);
    gl.in_pack = 0;
    if (hos_guest_range(px, 4) && hos_guest_range(py, 4))
        gl.x = G32(px), gl.y = G32(py), gl.w = w, gl.h = h, gl.have = 1;
    return r;
}
static void glyph_plotted(uint64_t cache);
PATCH_FUNC(0x81539300, word(0xd503237f), body(0xee537395c207a3f6), aapcs, x0, assets_glyph_plot,
           orig, as(x0, cache)) {   /* the glyph plot (cache, glyph, ...) */
    if (gl.in_plot || !ready()) return guest_orig(orig);
    gl.have = 0;
    gl.in_plot = 1;
    const uint64_t r = guest_orig(orig);
    gl.in_plot = 0;
    glyph_plotted(cache);
    return r;
}
/* the glyph the plot packed (gl): its cell joins its texture's rectangle (a plot outside an update, which the game does
   not make, goes up at once) */
static void glyph_plotted(uint64_t cache) {
    if (!gl.have || !hos_guest_range(cache + 0xf0, 0x58)) return;
    const uint64_t storage = G64(cache + 0xf0);
    const uint32_t stride = G32(cache + 0x140), rows = G32(cache + 0x144);
    if (!storage || !stride || gl.x >= stride || gl.y >= rows) return;
    /* (the cell's memsets: columns x..x+w+4, rows y..y+h+3) */
    const uint32_t x0 = gl.x, y0 = gl.y, x1 = x0 + gl.w + 5 < stride ? x0 + gl.w + 5 : stride,
                   y1 = y0 + gl.h + 4 < rows ? y0 + gl.h + 4 : rows;
    os_atomic_inc(&n_glyphs);
    int i = 0;
    while (i < gp.n && gp.t[i].storage != storage) i++;
    if (!gp.depth || i == GLYPH_PENDING) {
        glyph_upload(storage, stride, x0, y0, x1, y1);
        return;
    }
    if (i == gp.n) {
        gp.n++;
        gp.t[i].storage = storage, gp.t[i].stride = stride, gp.t[i].x0 = x0, gp.t[i].y0 = y0, gp.t[i].x1 = x1, gp.t[i].y1 = y1;
        return;
    }
    if (x0 < gp.t[i].x0) gp.t[i].x0 = x0;
    if (y0 < gp.t[i].y0) gp.t[i].y0 = y0;
    if (x1 > gp.t[i].x1) gp.t[i].x1 = x1;
    if (y1 > gp.t[i].y1) gp.t[i].y1 = y1;
}

/* ui_text_box_set_string (box, text, bytes, page): keeps the pointer (+0xf0) and the length (+0x124), no copy, and
   raises the box's relayout (pane flag 0x20000, then ui_pane_changed_notify and f_8154d5f0/f_8154d3c0) whatever the
   text; the relayout ends in a rebuild of the box's glyphs. The Options screen's button rows
   (ui_option_button_row_refresh) set the same message every frame, so their boxes were laid out and plotted every frame.
   A whole-text set (page -1) of the text the box already holds goes the way the setter goes when the flag is already
   raised: the pointer and length stored (unchanged), +0x180 bit 9 set, 1 returned, nothing raised. "The text it already
   holds": the same pointer and length in the box, and the same bytes as at the last set that went through for this
   box and pane (a hash, kept here: the setter does not copy, so a buffer written again in place is a new text). An
   entry goes when its box is finalized (f_8152a290). */
enum { SET_TEXTS = 1024 };
static struct { uint64_t box, pane, text, hash; uint32_t bytes; } set_text[SET_TEXTS];
static os_mutex set_text_lock = OS_MUTEX_INIT;
static unsigned set_text_slot(uint64_t box) { return (unsigned)((box >> 4) * 0x9E3779B97F4A7C15ull >> 54) & (SET_TEXTS - 1); }
static uint64_t text_hash(uint64_t text, uint32_t bytes) {
    const uint8_t *p = (const uint8_t *)GP(text);
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint32_t i = 0; i < bytes; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}
PATCH_FUNC(0x80459680, word(0xd503237f), body(0xad1fc6ba2239449c), aapcs, x0, assets_text_set, orig, as(x0, box),
           as(x1, text), as(w2, bytes), as(w3, page)) {
    if ((int32_t)page != -1 || !assets_on() || !hos_guest_range(box, 0x188) || !text || !hos_guest_range(text, bytes))
        return guest_orig(orig, box, text, bytes, page);
    const uint64_t pane = G64(box + 8), h = text_hash(text, bytes);
    const unsigned s = set_text_slot(box);
    os_mutex_lock(&set_text_lock);
    const int same = pane && G64(box + 0xf0) == text && G32(box + 0x124) == bytes && set_text[s].box == box &&
                     set_text[s].pane == pane && set_text[s].text == text && set_text[s].bytes == bytes && set_text[s].hash == h;
    os_mutex_unlock(&set_text_lock);
    if (same) {
        G32(box + 0x180) |= 0x200;
        os_atomic_inc(&n_text_same);
        return 1;
    }
    const uint64_t r = guest_orig(orig, box, text, bytes, page);
    os_mutex_lock(&set_text_lock);
    set_text[s].box = box, set_text[s].pane = pane, set_text[s].text = text, set_text[s].bytes = bytes, set_text[s].hash = h;
    os_mutex_unlock(&set_text_lock);
    return r;
}
/* the box finalized: its entry goes */
PATCH_AT(0x8152a290, word(0xd503237f), before, none, assets_text_box_final, as(x0, box)) {
    const unsigned s = set_text_slot(box);
    os_mutex_lock(&set_text_lock);
    if (set_text[s].box == box) set_text[s].box = 0;
    os_mutex_unlock(&set_text_lock);
}
