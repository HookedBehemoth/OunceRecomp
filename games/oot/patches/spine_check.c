/* Game patch: the NVN calls of libs' and the game's version of one function, compared (spine_check.h) */
#include "spine_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hos.h"
#include "image_symbols.h"
#include "os.h"
#include "settings.h"
#include "../../../libs/include/nvn/nvn_ProcList.h"

typedef struct {
    const char *name, *shape;
    uint64_t x[8], content;   /* (content: a hash of the array an argument points to) */
    uint32_t f[3];
} call;
enum { CALLS_MAX = 1 << 16, HOLDER_SIZE = 0x300, KEPT_MAX = 32, KEPT_SIZE = 256 };
typedef struct { void *memory; uint32_t size, lock;   /* (lock: the lock word's offset + 1, 0: none) */
     uint8_t before[KEPT_SIZE], game[KEPT_SIZE]; } kept;
typedef struct { uint8_t holder[HOLDER_SIZE], first_view; uint32_t out; } state;
typedef struct {
    int mode, n[2], overflow;
    const char *what, *shape;
    uint64_t queue, holder, pass, out;
    state before, game;
    int kept_count;
    kept kept[KEPT_MAX];
    call *calls[2];
} check;
static _Thread_local check t;
static _Thread_local int t_shared;

/* ---- what each proc's arguments are */
#define COUNT_N(_1, _2, _3, _4, _5, _6, _7, _8, n, ...) n
#define COUNT(...) COUNT_N(__VA_ARGS__, 8, 7, 6, 5, 4, 3, 2, 1, 0)
static const struct { const char *name; int count, floats; } s_procs[] = {
#define ROW(result, name, parameters, ...) {"nvn" #name, COUNT(__VA_ARGS__), 0},
    NVN_PROC_LIST(ROW)
#define FLOAT_ROW(name, parameters, cmd, ...) {"nvn" #name, 1, COUNT(__VA_ARGS__)},
    NVN_FLOAT_PROC_LIST(FLOAT_ROW)
#define MIXED_ROW(name, parameters, cmd, floats, ...) {"nvn" #name, 1 + COUNT(__VA_ARGS__), COUNT floats},
    NVN_MIXED_PROC_LIST(MIXED_ROW)
};
static int ends(const char *s, const char *end) {
    const size_t n = strlen(s), m = strlen(end);
    return n >= m && !strcmp(s + n - m, end);
}
/* (arguments that may differ: where a copied pool's memory is, state objects on the stack, whose building is compared) */
static uint32_t free_arguments(const call *c) {
    const char *n = c->name;
    if (!strncmp(n, "nvnCommandBuffer", 16)) {
        n += 16;
        if (!strncmp(n, "Bind", 4) && (!strcmp(n, "BindBlendState") || !strcmp(n, "BindColorState") || !strcmp(n, "BindChannelMaskState") ||
                                       !strcmp(n, "BindDepthStencilState") || !strcmp(n, "BindPolygonState")))
            return 2;
        if (!strcmp(n, "SetBlendColor")) return 2;
        if (!strcmp(n, "ClearColor")) return 4;          /* (the color: its content) */
        if (!strcmp(n, "UpdateUniformBuffer")) return 0x20;   /* (the data: its content) */
        if (!strcmp(n, "SetRenderTargets")) return 0x2c; /* (arrays on the stack: the textures' content; the views' building) */
        if (!strcmp(n, "CallCommands")) return 4;
        if (!strcmp(n, "AddControlMemory") || !strcmp(n, "AddCommandMemory") || !strcmp(n, "SetMemoryCallbackData")) return 0xfe;
        if (!strcmp(n, "ReportCounter") && (uint32_t)c->x[1] != 1) return 4;   /* (a time stamp: the next place in a ring) */
        return 0;
    }
    return 1;   /* (a state object) */
}
static uint64_t hash(const void *p, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 1099511628211ull;
    return h;
}
static _Thread_local int t_alternate_paused;
static int hook(HosProc *p, Ctx *c) {
    if (!t.mode || t_alternate_paused) return 0;
    const int commands = !strncmp(p->name, "nvnCommandBuffer", 16);
    const int state = strstr(p->name, "StateSet") != NULL || !strncmp(p->name, "nvnTextureViewSet", 17);
    if (commands && strstr(p->name, "MemoryUsed")) {   /* (a size: not a command) */
        if (t.mode == SPINE_CHECK_DRY) c->x[0] = 0;
        return t.mode == SPINE_CHECK_DRY;
    }
    if (!commands && !state) return 0;
    int *n = &t.n[t.mode == SPINE_CHECK_GAME];
    if (*n < CALLS_MAX) {
        call *k = &t.calls[t.mode == SPINE_CHECK_GAME][(*n)++];
        memset(k, 0, sizeof *k);
        k->name = p->name, k->shape = t.shape;
        memcpy(k->x, c->x, sizeof k->x);
        for (int i = 0; i < 3; i++) memcpy(&k->f[i], c->vreg[i], 4);
        if (!strcmp(p->name, "nvnCommandBufferSetBlendColor")) k->content = hash((void *)(uintptr_t)c->x[1], 16);
        if (!strcmp(p->name, "nvnCommandBufferClearColor")) k->content = hash((void *)(uintptr_t)c->x[2], 16);
        if (!strcmp(p->name, "nvnCommandBufferUpdateUniformBuffer")) k->content = hash((void *)(uintptr_t)c->x[5], (size_t)c->x[4]);
        if (!strcmp(p->name, "nvnCommandBufferSetRenderTargets") && (uint32_t)c->x[1] <= 8) {
            k->content = hash((void *)(uintptr_t)c->x[2], 8 * (size_t)(uint32_t)c->x[1]);
            const uint64_t *views = (const uint64_t *)(uintptr_t)c->x[3];
            for (uint32_t i = 0; views && i < (uint32_t)c->x[1]; i++) k->content = k->content * 2 + (views[i] != 0);
            k->content = k->content * 2 + (c->x[5] != 0);
        }
        if (!strcmp(p->name, "nvnCommandBufferCallCommands")) k->content = hash((void *)(uintptr_t)c->x[2], 8 * (uint32_t)c->x[1]);
    } else t.overflow = 1;
    if (!commands || t.mode != SPINE_CHECK_DRY) return 0;
    c->x[0] = 0;
    return 1;
}

/* ---- the two runs */
static int on(void) {
    static int v = -1;
    if (v < 0) {
        v = (int)setting_int(SET_HR_SPINE_CHECK);
        if (v) hos_proc_hook = hook;
    }
    return v;
}
int spine_check_control(void) { return on(); }
int spine_check_mode(void) { return t.mode; }
void spine_check_shape(const char *name) { if (t.mode) t.shape = name; }
int spine_check_skips_mutex(const void *m) {   /* (the key records' mutex is the queue's own) */
    const uint64_t a = (uint64_t)(uintptr_t)m, device = (uint64_t)hos_img_addr(0x84cacc98);
    if (a - g_84e9fca8 < 0x1000 || a - G64(G64(device)) < 0x1000) return 0;   /* (the registrations', which are not copied) */
    return t.mode == SPINE_CHECK_DRY && t.queue && (uint64_t)(uintptr_t)m != t.queue + 0x48;
}
static void get_state(state *v) {
    if (t.holder) memcpy(v->holder, GP(t.holder), HOLDER_SIZE);
    if (t.pass) v->first_view = *(uint8_t *)GP(t.pass + 0xe);
    if (t.out) v->out = G32(t.out);
}
static void put_state(const state *v) {
    if (t.holder) memcpy(GP(t.holder), v->holder, HOLDER_SIZE);
    if (t.pass) *(uint8_t *)GP(t.pass + 0xe) = v->first_view;
    if (t.out) G32(t.out) = v->out;
}
int spine_check_game(const char *what, uint64_t queue, uint64_t holder, uint64_t pass, uint64_t out) {
    if (!on() || t.mode || (on() > 1 && strcmp(what, "render job"))) return 0;
    for (int i = 0; i < 2; i++)
        if (!t.calls[i]) t.calls[i] = (call *)malloc(CALLS_MAX * sizeof(call));
    t.what = what, t.shape = NULL, t.queue = queue, t.holder = holder, t.pass = pass, t.out = out;
    t.n[0] = t.n[1] = t.overflow = t.kept_count = 0;
    t_shared = 0;
    get_state(&t.before);
    t.mode = SPINE_CHECK_GAME;
    return 1;
}
/* (the memory kept by any thread now) */
static struct { void *volatile memory; volatile int32_t threads; } s_kept[256];
static volatile int32_t s_kept_lock;
static void note_kept(void *memory, int add) {
    while (__atomic_exchange_n(&s_kept_lock, 1, __ATOMIC_ACQUIRE)) {}
    int at = -1;
    for (int i = 0; i < 256; i++) {
        if (s_kept[i].threads > 0 && s_kept[i].memory == memory) { at = i; break; }
        if (at < 0 && s_kept[i].threads == 0) at = i;
    }
    if (at >= 0) {
        if (add > 0 && s_kept[at].threads > 0) t_shared++;
        s_kept[at].memory = memory, s_kept[at].threads += add;
        if (s_kept[at].threads < 0) s_kept[at].threads = 0;
    }
    __atomic_store_n(&s_kept_lock, 0, __ATOMIC_RELEASE);
}
int spine_check_shared(void) { return t_shared; }
void spine_check_print_kept(void) {
    for (int i = 0; i < t.kept_count; i++) {
        const kept *k = &t.kept[i];
        uint32_t b[2] = {0}, g[2] = {0}, n[2] = {0};
        const uint32_t tail = k->size > 8 ? k->size - 8 : 0, size = k->size > 8 ? 8 : k->size;
        memcpy(b, k->before + tail, size), memcpy(g, k->game + tail, size), memcpy(n, (uint8_t *)k->memory + tail, size);
        hos_log("spine check:   kept %p, last %u bytes: before %08x %08x, after the game %08x %08x, now %08x %08x", k->memory, size, b[0], b[1], g[0], g[1], n[0], n[1]);
    }
}
void spine_check_keep(void *memory, uint32_t size) {
    if (t.mode != SPINE_CHECK_GAME || t.kept_count == KEPT_MAX || size > KEPT_SIZE) return;
    kept *k = &t.kept[t.kept_count++];
    k->memory = memory, k->size = size, k->lock = 0;
    note_kept(memory, 1);
    memcpy(k->before, memory, size);
}
static void drop_lock(const kept *k, uint8_t *bytes) {
    if (!k->lock || !(bytes[k->lock + 2] & 0x80)) return;   /* (the word's highest byte) */
    bytes[k->lock + 2] &= 0x7f;
    static volatile int32_t n;
    const int32_t seen = os_atomic_inc(&n);
    if (seen <= 10) hos_log("spine check: %s: another thread held the lock of %p while it was saved (time %d)", t.what, k->memory, seen);
}
void spine_check_keep_lock(uint32_t offset) {
    if (t.mode != SPINE_CHECK_GAME || !t.kept_count) return;
    kept *k = &t.kept[t.kept_count - 1];
    k->lock = offset + 1;
    drop_lock(k, k->before);
}
void spine_check_dry(void) {
    for (int i = 0; i < t.kept_count; i++) {
        kept *k = &t.kept[i];
        memcpy(k->game, k->memory, k->size);
        drop_lock(k, k->game);
        memcpy(k->memory, k->before, k->size);
    }
    get_state(&t.game);
    put_state(&t.before);
    t.shape = NULL;
    t.mode = SPINE_CHECK_DRY;
}
static int same(const call *a, const call *b) {
    if (strcmp(a->name, b->name) || a->content != b->content) return 0;
    const uint32_t skip = free_arguments(a);
    for (size_t k = 0; k < sizeof s_procs / sizeof *s_procs; k++) {
        if (strcmp(s_procs[k].name, a->name)) continue;
        for (int i = 0; i < s_procs[k].count; i++) {
            if (skip >> i & 1) continue;
            if ((uint32_t)a->x[i] != (uint32_t)b->x[i]) return 0;
            const uint32_t ha = (uint32_t)(a->x[i] >> 32), hb = (uint32_t)(b->x[i] >> 32);   /* (a negative int: either way) */
            if (ha != hb && !((ha == 0 || ha == ~0u) && (hb == 0 || hb == ~0u))) return 0;
        }
        return !memcmp(a->f, b->f, 4 * (size_t)s_procs[k].floats);
    }
    return 1;   /* (a proc only game code calls: its name) */
}
/* (a uniform block that the game's own code takes from a ring: the second run gets the next place) */
static int only_address(const call *a, const call *b) {
    call c = *b;
    c.x[3] = a->x[3];
    return !strcmp(a->name, "nvnCommandBufferBindUniformBuffer") && same(a, &c);
}
static void print_call(const char *who, const call *c) {
    hos_log("spine check:   %s %s %#llx %#llx %#llx %#llx %#llx %#llx, floats %08x %08x %08x, content %llx, shape %s", who, c->name,
            (unsigned long long)c->x[0], (unsigned long long)c->x[1], (unsigned long long)c->x[2], (unsigned long long)c->x[3],
            (unsigned long long)c->x[4], (unsigned long long)c->x[5], c->f[0], c->f[1], c->f[2], (unsigned long long)c->content,
            c->shape ? c->shape : "-");
}
/* (the game's calls that libs does not make, up to 8, after which 4 calls are equal again: how many; 0: no such place) */
static int extra_calls(int i, int k) {
    for (int skip = 1; skip <= 8; skip++) {
        int e = 0;
        while (e < 4 && i + e < t.n[0] && k + skip + e < t.n[1] && same(&t.calls[0][i + e], &t.calls[1][k + skip + e])) e++;
        if (e == 4 || (e && i + e == t.n[0] && k + skip + e == t.n[1])) return skip;
    }
    return 0;
}
/* (each function's own counts: a line at its 100th, 1000th, 10000th ... run) */
static struct { const char *name; volatile int32_t runs, differ, calls, extra, moved, results; } s_counts[32];
static int count_of(const char *what) {
    for (int i = 0; i < 32; i++) {
        const char *have = __atomic_load_n(&s_counts[i].name, __ATOMIC_ACQUIRE);
        if (!have && __atomic_compare_exchange_n(&s_counts[i].name, &have, what, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return i;
        if (have && !strcmp(have, what)) return i;
    }
    return 31;
}
void spine_check_result(const char *what, uint32_t libs, uint32_t game) {
    if (libs != game && os_atomic_inc(&s_counts[count_of(what)].results) <= 5) hos_log("spine check: %s: libs returns %u, the game %u", what, libs, game);
}
/* (every differing call, counted by kind) */
typedef struct { const char *what, *name; uint64_t pass; uint32_t a, b; volatile int32_t count, once; } kind;
static kind s_kinds[128];
static volatile int32_t s_kind_lock, s_kinds_lost;
static void count_kind(const char *what, const call *a, const call *b) {
    const int bind = strstr(a->name, "Bind") != NULL;
    const uint32_t x = bind ? (uint32_t)a->x[1] : 0, y = bind ? (uint32_t)a->x[2] : 0;
    while (__atomic_exchange_n(&s_kind_lock, 1, __ATOMIC_ACQUIRE)) {}
    int i = 0;
    for (; i < 128 && s_kinds[i].name; i++)
        if (!strcmp(s_kinds[i].what, what) && !strcmp(s_kinds[i].name, a->name) && s_kinds[i].pass == t.pass && s_kinds[i].a == x && s_kinds[i].b == y) break;
    if (i < 128) {
        s_kinds[i].what = what, s_kinds[i].name = a->name, s_kinds[i].pass = t.pass, s_kinds[i].a = x, s_kinds[i].b = y;
        s_kinds[i].count++;
        if (s_kinds[i].count <= 3) print_call("kind: libs", a), print_call("kind: game", b);
    } else s_kinds_lost++;
    __atomic_store_n(&s_kind_lock, 0, __ATOMIC_RELEASE);
}
static void print_kinds(void) {
    for (int i = 0; i < 128 && s_kinds[i].name; i++)
        hos_log("spine check kind: %s, pass %#llx: %s %#x %#x: %d calls differ", s_kinds[i].what, (unsigned long long)s_kinds[i].pass, s_kinds[i].name,
                s_kinds[i].a, s_kinds[i].b, s_kinds[i].count);
    if (s_kinds_lost) hos_log("spine check kind: %d calls of kinds that had no place", s_kinds_lost);
}
int spine_check_end(void) {
    static volatile int32_t runs, differ, calls, printed, moved_calls, moved_shown, skipped, skipped_shown, states;
    if (!t.mode) return 0;
    state libs;
    get_state(&libs);
    put_state(&t.game);
    for (int i = 0; i < t.kept_count; i++) memcpy(t.kept[i].memory, t.kept[i].game, t.kept[i].size), note_kept(t.kept[i].memory, -1);
    t.mode = SPINE_CHECK_OFF;
    int i = 0, k = 0, moved = 0, skips = 0, value_differs = 0, first_i = -1, first_k = -1;   /* (i: libs' call, k: the game's) */
    while (i < t.n[0] && k < t.n[1]) {
        const call *a = &t.calls[0][i], *b = &t.calls[1][k];
        if (!same(a, b) && only_address(a, b)) {
            moved++;
            if (os_atomic_inc(&moved_shown) <= 5) print_call("moved: libs", a), print_call("moved: game", b);
        } else if (!same(a, b)) {
            const int extra = extra_calls(i, k);
            if (!extra) {
                if (strcmp(a->name, b->name)) break;
                if (!value_differs++) first_i = i, first_k = k;
                count_kind(t.what, a, b);
                i++, k++;
                continue;
            }
            if (os_atomic_inc(&skipped_shown) <= 40)
                hos_log("spine check: %s: the game alone makes %d calls from %s (call %d), shape %s", t.what, extra, b->name, k, a->shape ? a->shape : "-");
            k += extra, skips += extra;
            continue;
        }
        i++, k++;
    }
    const int lost = i != t.n[0] || k != t.n[1];   /* (the sequences part) */
    if (lost && i < t.n[0]) count_kind(t.what, &t.calls[0][i], &t.calls[0][i]);
    const int wrong = lost || value_differs;
    const int equal = i - moved - value_differs;
    if (value_differs) i = first_i, k = first_k;
    if (wrong) os_atomic_inc(&differ);
    if ((t.out && libs.out != t.game.out) || (t.pass && libs.first_view != t.game.first_view)) {
        if (os_atomic_inc(&states) <= 10)
            hos_log("spine check: %s: results differ: out %u, game %u; first view %d, game %d", t.what, libs.out, t.game.out, libs.first_view, t.game.first_view);
    }
    __atomic_fetch_add(&calls, equal, __ATOMIC_RELAXED);
    __atomic_fetch_add(&moved_calls, moved, __ATOMIC_RELAXED);
    __atomic_fetch_add(&skipped, skips, __ATOMIC_RELAXED);
    const int32_t r = os_atomic_inc(&runs);
    const int ci = count_of(t.what);
    const int32_t own = os_atomic_inc(&s_counts[ci].runs);
    if (wrong) os_atomic_inc(&s_counts[ci].differ);
    __atomic_fetch_add(&s_counts[ci].calls, equal, __ATOMIC_RELAXED);
    __atomic_fetch_add(&s_counts[ci].extra, skips, __ATOMIC_RELAXED);
    __atomic_fetch_add(&s_counts[ci].moved, moved, __ATOMIC_RELAXED);
    if (own == 100 || own == 1000 || own % 10000 == 0)
        hos_log("spine check count: %s: %d runs, %d differ, %d calls equal, %d of the game alone, %d moved, %d results differ", t.what, own,
                s_counts[ci].differ, s_counts[ci].calls, s_counts[ci].extra, s_counts[ci].moved, s_counts[ci].results);
    if (wrong && os_atomic_inc(&printed) <= 40) {
        hos_log("spine check: %s (pass %#llx): DIFFERS at libs' call %d of %d, the game's %d of %d%s", t.what, (unsigned long long)t.pass, i, t.n[0], k,
                t.n[1], t.overflow ? " (too many to keep)" : "");
        for (int e = -2; e <= 2; e++) {
            if (i + e >= 0 && i + e < t.n[0]) print_call(e ? "  libs" : "* libs", &t.calls[0][i + e]);
            if (k + e >= 0 && k + e < t.n[1]) print_call(e ? "  game" : "* game", &t.calls[1][k + e]);
        }
    }
    if (r % 10000 == 0) print_kinds();
    if (r % 1000 == 0)
        hos_log("spine check: %d runs, %d differ, %d calls equal, %d uniform buffers at another address, %d calls of the game alone, %d results differ", r,
                differ, calls, moved_calls, skipped, states);
    return wrong;
}

/* ---- memory */
enum { MEMORY_MAX = 0x8000 };
static _Thread_local struct {
    uint64_t data;
    uint32_t size;
    uint8_t bytes[MEMORY_MAX];
} m;
int spine_check_memory_game(uint64_t data, uint32_t size) {
    if (on() != 1) return 0;
    if (!data || size > MEMORY_MAX) {
        static volatile int32_t shown;
        if (os_atomic_inc(&shown) < 3) hos_log("spine check: memory %#llx, %u bytes: not compared", (unsigned long long)data, size);
        return 0;
    }
    m.data = data, m.size = size;
    return 1;
}
void spine_check_memory_libs(void) { memcpy(m.bytes, GP(m.data), m.size); }
void spine_check_memory_end(const char *what) {
    static volatile int32_t runs, differ;
    const uint8_t *libs = (const uint8_t *)GP(m.data);
    const int32_t r = os_atomic_inc(&runs);
    if (memcmp(m.bytes, libs, m.size) && os_atomic_inc(&differ) <= 20) {
        for (uint32_t i = 0, shown = 0; i + 4 <= m.size && shown < 6; i += 4) {
            float a, b;
            memcpy(&a, libs + i, 4), memcpy(&b, m.bytes + i, 4);
            if (memcmp(&a, &b, 4)) hos_log("spine check: %s: +%#x: libs %.9g, game %.9g", what, i, (double)a, (double)b), shown++;
        }
        memcpy(GP(m.data), m.bytes, m.size);
    }
    if (r % 500 == 1) hos_log("spine check: %s: %d writes compared, %d differ (%u bytes)", what, r, differ, m.size);
}
/* ---- several places */
/* (the two words are floats that differ by less than 1/500,000 of the largest float of their 16 bytes: the game's code adds
   to a product in one step, libs' rounds the product first) */
static int is_rounding(const uint8_t *game, const uint8_t *libs, uint32_t at, uint32_t size) {
    float largest = 0.0f, g, l;
    for (uint32_t k = at & ~15u; k < (at & ~15u) + 16 && k + 4 <= size; k += 4) {
        memcpy(&g, game + k, 4);
        if (g == g && g > largest) largest = g;
        if (g == g && -g > largest) largest = -g;
    }
    memcpy(&g, game + at, 4), memcpy(&l, libs + at, 4);
    const float d = g - l, limit = largest * 2e-6f;
    return largest > 1e-20f && largest < 1e20f && d <= limit && -d <= limit;   /* (other bytes read as floats are outside) */
}
enum { PLACES_MAX = 512, PLACES_BYTES = 0x100000 };
typedef struct { const char *name; uint64_t data; uint32_t size, at; } place;
static _Thread_local struct {
    int n;
    uint32_t used, dropped;
    int second;   /* libs' version runs */
    place places[PLACES_MAX];
    uint8_t *before, *game;
} s;
/* (arrays of pointers to objects that each version allocates for itself) */
enum { FOLLOWED_MAX = 256, FOLLOWED_SIZE = 0x38 };   /* (the size of the mesh module, the smallest known) */
static _Thread_local struct {
    int n;
    struct { const char *name; uint64_t array, pointer; uint32_t index; uint64_t words[FOLLOWED_SIZE / 8]; } objects[FOLLOWED_MAX];
} f;
int spine_check_state_begin(void) {
    if (on() != 1) return 0;
    if (!s.before) s.before = malloc(PLACES_BYTES), s.game = malloc(PLACES_BYTES);
    s.n = 0, s.used = s.dropped = 0, f.n = 0;
    return 1;
}
void spine_check_state_add(const char *name, uint64_t data, uint32_t size) {
    if (!data || !size) return;
    if (s.n == PLACES_MAX || s.used + size > PLACES_BYTES) {
        s.dropped++;
        return;
    }
    s.places[s.n++] = (place){name, data, size, s.used};
    memcpy(s.before + s.used, GP(data), size);
    s.used += size;
}
void spine_check_state_libs(void) {
    s.second = 1;
    for (int i = 0; i < s.n; i++) {
        const place *p = &s.places[i];
        memcpy(s.game + p->at, GP(p->data), p->size);
        if (memcmp(s.game + p->at, s.before + p->at, p->size)) memcpy(GP(p->data), s.before + p->at, p->size);
    }
}
void spine_check_state_follow(const char *name, uint64_t array, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        if (f.n == FOLLOWED_MAX) {
            s.dropped++;
            return;
        }
        f.objects[f.n].name = name, f.objects[f.n].array = array, f.objects[f.n].index = i;
        f.objects[f.n].pointer = G64(array);
        memcpy(f.objects[f.n].words, GP(G64(G64(array) + 8 * i)), FOLLOWED_SIZE);
        f.n++;
    }
}
/* (the game's pointers take the place of libs', where the objects are equal) */
static int compare_followed(const char *what) {
    static volatile int32_t objects, shown;
    int wrong = 0;
    for (int i = 0; i < f.n; i++) {
        const uint64_t array = G64(f.objects[i].array);
        const uint8_t *game = (const uint8_t *)f.objects[i].words, *libs = array ? GP(G64(array + 8 * f.objects[i].index)) : NULL;
        for (uint32_t k = 0; k < FOLLOWED_SIZE; k += 8) {
            uint64_t g, l = 0;
            memcpy(&g, game + k, 8);
            if (libs) memcpy(&l, libs + k, 8);
            if (g == l) continue;
            wrong = 1;
            if (os_atomic_inc(&shown) <= 40)
                hos_log("spine check: %s: %s, object's table %#llx +%#x: game %#llx, libs %#llx", what, f.objects[i].name,
                        (unsigned long long)(f.objects[i].words[0] - (uint64_t)(uintptr_t)hos_image_mem + hos_image_base), k, (unsigned long long)g, (unsigned long long)l);
        }
        const int32_t n = os_atomic_inc(&objects);
        if (n == 1 || n % 20 == 0) hos_log("spine check: %d objects of their own compared, the last one's table %#llx", n,
            (unsigned long long)(f.objects[i].words[0] - (uint64_t)(uintptr_t)hos_image_mem + hos_image_base));
    }
    for (int i = 0; i < f.n && !wrong; i++) memcpy(GP(f.objects[i].array), &f.objects[i].pointer, 8);
    return wrong;
}
int spine_check_state_is_second(void) { return s.second; }
void spine_check_state_end(const char *what) {
    s.second = 0;
    enum { WHATS = 64 };
    static struct { const char *what; volatile int32_t runs, differ, rounded, wrote, written, dropped; } counts[WHATS];
    static os_mutex lock = OS_MUTEX_INIT;
    int c = 0;
    os_mutex_lock(&lock);
    while (c < WHATS - 1 && counts[c].what && strcmp(counts[c].what, what)) c++;
    counts[c].what = what;
    os_mutex_unlock(&lock);
    int wrong = compare_followed(what), rounded = 0, wrote = 0, shown = 0;
    for (int i = 0; i < s.n; i++) {
        const place *p = &s.places[i];
        if (memcmp(s.game + p->at, s.before + p->at, p->size)) wrote = 1, os_atomic_inc(&counts[c].written);
        if (!memcmp(s.game + p->at, GP(p->data), p->size)) continue;
        if (p->size & 3) wrong = 1;
        for (uint32_t k = 0; k + 4 <= p->size; k += 4) {
            uint32_t b, g, l;
            memcpy(&b, s.before + p->at + k, 4), memcpy(&g, s.game + p->at + k, 4), memcpy(&l, GP(p->data + k), 4);
            if (g == l) continue;
            if (is_rounding(s.game + p->at, (const uint8_t *)GP(p->data), k, p->size)) {
                if (rounded < 4 && !counts[c].rounded) hos_log("spine check: %s: %s +%#x: by rounding: game %#x, libs %#x", what, p->name, k, g, l);
                rounded++;
                continue;
            }
            wrong = 1;
            if (shown < 6 && counts[c].differ < 10) hos_log("spine check: %s: %s +%#x: before %#x, game %#x, libs %#x", what, p->name, k, b, g, l), shown++;
        }
        memcpy(GP(p->data), s.game + p->at, p->size);
    }
    if (wrong) os_atomic_inc(&counts[c].differ);
    if (rounded) os_atomic_inc(&counts[c].rounded);
    if (wrote) os_atomic_inc(&counts[c].wrote);
    if (s.dropped) os_atomic_inc(&counts[c].dropped);
    const int32_t r = os_atomic_inc(&counts[c].runs);
    if (r == 1 || (r < 500 && r % 10 == 0) || r % 500 == 0)
        hos_log("spine check: %s: %d runs compared, %d differ, %d by rounding; the game wrote something in %d (%d places changed); %d with places left out", what, r,
                counts[c].differ, counts[c].rounded, counts[c].wrote, counts[c].written, counts[c].dropped);
}

/* ---- the game's version in one frame, libs' in the next */
extern volatile int64_t hos_present_count;
enum { ALTERNATE_FROM = 750 };   /* (the scene of a run has been up for about 300 frames) */
enum { ALTERNATE_LIBS = 16, ALTERNATES = 256 };   /* (a mode of its own: every call is made) */
typedef struct { const char *what; uint64_t key; int32_t busy, turn, runs, differ, equal, shown, n; call *calls; } alternate;
static alternate s_alternates[ALTERNATES];
static _Thread_local alternate *t_alternate;
static os_mutex s_alternates_lock = OS_MUTEX_INIT;

static _Thread_local int t_alternate_first;
/* (what takes its turn every few frames: frames that far apart are compared. Each frame updates two faces of the
   environment's cube, so the same faces come back every third frame) */
static int frames_between(const char *what) { return strcmp(what, "pass_vegetation_compute 1") ? 1 : 3; }
int spine_alternate_begin(const char *what) { return spine_alternate_begin_for(what, 0); }
int spine_alternate_begin_for(const char *what, uint64_t key) {
    const int isControl = on() == 2;   /* (the game in both frames: what differs then is not libs' doing) */
    if ((on() != 1 && !isControl) || t.mode || hos_present_count < ALTERNATE_FROM) return 0;
    alternate *a = NULL;
    os_mutex_lock(&s_alternates_lock);
    for (int i = 0; i < ALTERNATES && !a; i++) {
        if (!s_alternates[i].what) s_alternates[i].what = what, s_alternates[i].key = key;
        if (s_alternates[i].what == what && s_alternates[i].key == key) a = &s_alternates[i];
    }
    /* (an entry is one thread's from begin to end: another thread's call is not compared) */
    if (a && a->busy) a = NULL;
    if (a) a->busy = 1;
    os_mutex_unlock(&s_alternates_lock);
    if (!a) return 0;
    const int between = frames_between(what), turn = a->turn++ % (2 * between);
    if (turn % between) {
        __atomic_store_n(&a->busy, 0, __ATOMIC_RELEASE);
        return 0;
    }
    for (int i = 0; i < 2; i++)
        if (!t.calls[i]) t.calls[i] = (call *)malloc(CALLS_MAX * sizeof(call));
    t.n[0] = t.n[1] = t.overflow = 0, t.what = what, t.shape = NULL, t.queue = t.holder = t.pass = t.out = 0;
    t_alternate = a;
    const int isGame = turn == 0;
    t_alternate_first = isGame;
    t.mode = isGame || isControl ? SPINE_CHECK_GAME : ALTERNATE_LIBS;
    return isGame || isControl ? 1 : 2;
}
int spine_alternate_pause(const char *what) {
    if (!t_alternate || t_alternate_paused || strcmp(t_alternate->what, what)) return 0;
    return t_alternate_paused = 1;
}
void spine_alternate_resume(void) { t_alternate_paused = 0; }
static int same_constants(const call *a, const call *b) {
    if (strcmp(a->name, b->name)) return 0;
    if ((!strcmp(a->name, "nvnCommandBufferUpdateUniformBuffer") || !strcmp(a->name, "nvnCommandBufferClearColor")) && a->content != b->content) return 0;
    for (size_t k = 0; k < sizeof s_procs / sizeof *s_procs; k++) {
        if (strcmp(s_procs[k].name, a->name)) continue;
        /* (what changes with each frame: an event's value, an image's handle, the place in the command memory) */
        static const struct { const char *name; int argument; } changing[] = {{"nvnCommandBufferWaitEvent", 3}, {"nvnCommandBufferSignalEvent", 5},
                                                                              {"nvnCommandBufferBindImage", 3}, {"nvnCommandBufferAddCommandMemory", 2}};
        int counted = -1;
        for (size_t c = 0; c < sizeof changing / sizeof *changing; c++)
            if (!strcmp(a->name, changing[c].name)) counted = changing[c].argument;
        for (int i = 0; i < s_procs[k].count; i++)
            if (i == counted) continue;
            else if (a->x[i] != b->x[i] && (uint32_t)a->x[i] != (uint32_t)b->x[i] && (a->x[i] < 0x10000 || b->x[i] < 0x10000)) return 0;
            else if (a->x[i] != b->x[i] && a->x[i] < 0x10000 && b->x[i] < 0x10000) return 0;
        return !memcmp(a->f, b->f, 4 * (size_t)s_procs[k].floats);
    }
    return 1;
}
void spine_alternate_end(void) {
    alternate *a = t_alternate;
    t_alternate = NULL;
    const int isGame = t.mode == SPINE_CHECK_GAME;
    t.mode = SPINE_CHECK_OFF;
    const int n = t.n[isGame];
    const call *now = t.calls[isGame];
    if (t_alternate_first) {
        free(a->calls);
        a->calls = (call *)malloc((size_t)n * sizeof(call) + 1);
        memcpy(a->calls, now, (size_t)n * sizeof(call));
        a->n = n;
        __atomic_store_n(&a->busy, 0, __ATOMIC_RELEASE);
        return;
    }
    int i = 0;
    while (i < n && i < a->n && same_constants(&now[i], &a->calls[i])) i++;
    const int wrong = i != n || i != a->n;
    a->runs++, a->differ += wrong, a->equal += i;
    if (wrong && a->shown++ < 3) {
        hos_log("spine check: alternate %s: DIFFERS at libs' call %d of %d, the game's of %d", a->what, i, n, a->n);
        if (i < n) print_call("* libs", &now[i]);
        if (i < a->n) print_call("* game", &a->calls[i]);
    }
    if (a->runs % (strstr(a->what, "cube listener") ? 5 : 100 / frames_between(a->what)) == 0) hos_log("spine check: alternate %s: %d frame pairs, %d differ, %d calls equal", a->what, a->runs, a->differ, a->equal);
    __atomic_store_n(&a->busy, 0, __ATOMIC_RELEASE);
}
