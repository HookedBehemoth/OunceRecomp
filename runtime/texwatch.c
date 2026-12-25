/* debug.texwatch (direct mode, diagnosis only): which code writes texels into a texture's storage with
   the CPU. The direct back end never reads texture storage (docs/direct/architecture.md, "Textures"), so a texture whose
   texels the CPU stores there, with no NVN call, never gets them: each such writer needs a game patch that hands the
   bytes to the back end (gpu_texels), as the glyph writer has (docs/direct/terrain-texels.md).

   Every texture initialized (in the guest window) has its storage's pages made read-only; the first write to a page
   faults here, is noted by (texture, writer: the host place in the lifted code, the guest lr and two frames), and the
   page is made writable again; every 2 s the live textures' pages are protected again, so later writers are seen too.
   File reads straight into a texture's storage (the kernel's writes cannot fault) are noted from nn_fs.c. New pairs are
   logged by a thread of their own ("texwatch: ..."), and a summary every 600 presents. The fault costs a page's
   protection change: a debug run only. Without debug.texwatch nothing here runs. */
#include "hos.h"
#include "renderer.h"
#include "rx_nvn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "os.h"
#ifdef __linux__
#include <sys/uio.h>
#include <unistd.h>
#endif

extern volatile int64_t hos_present_count;

/* debug.memwatch=<hex>[+<hex>...] (diagnosis): the pages of those guest addresses watched the same way from the first
   texture on, every write to the 64-byte line of the address named with its writer (at most 40 lines a watch);
   debug.memfind=<hex>[+<hex>...]@<present>: at that present the resident pages of the heap are searched for those 64-bit
   values (8-byte aligned), each place logged (at most 64): which object holds an address */
#define NMW 8
static uint64_t mw_addr[NMW], mf_val[NMW];
static int n_mw, n_mf;
static int64_t mf_present = -1;
static volatile int32_t mw_logged[NMW];
static void parse_list(const char *v, uint64_t *out, int *n) {
    for (const char *p = v; *p && *n < NMW;) {
        out[(*n)++] = strtoull(p, NULL, 16);
        const char *q = strchr(p, '+');
        if (!q) break;
        p = q + 1;
    }
}

static int on_ = -1;
int texwatch_on(void) {
    if (on_ < 0) {
        char v[512];
        snprintf(v, sizeof v, "%s", setting_str(SET_DBG_MEMWATCH));
        if (*v) parse_list(v, mw_addr, &n_mw);
        snprintf(v, sizeof v, "%s", setting_str(SET_DBG_MEMFIND));
        if (*v) {
            parse_list(v, mf_val, &n_mf);
            const char *at = strchr(v, '@');
            mf_present = at ? atoll(at + 1) : 1200;
        }
        on_ = setting_bool(SET_DBG_TEXWATCH) || n_mw || n_mf;
    }
    return on_;
}
static int textures_on(void) { return texwatch_on() && setting_bool(SET_DBG_TEXWATCH); }

#define NTEX 65536
typedef struct {
    volatile uint64_t lo, hi;   /* the storage, guest addresses; lo 0: a free slot */
    uint64_t serial, init_lr, gpu;
    uint32_t w, h, d, levels, fmt, target, flags, stride;
    int64_t present;
    volatile int32_t dead;
} Tex;
static Tex tex[NTEX];
static volatile int32_t ntex;   /* (slots used: entries are filled before ntex covers them) */
static os_rwlock tex_lock = OS_RWLOCK_INIT;   /* (created / released / the re-arm; never taken by the fault handler) */

#define NPAIR 4096
typedef struct {
    volatile uint64_t key;   /* texture slot << 40 | host offset of the writer */
    uint64_t lr, f1, f2, addr;
    const char *thread;
    int64_t present;
    volatile int32_t count, logged;
} Pair;
static Pair pairs[NPAIR];
static volatile int32_t n_faults, n_outside, n_pairs_full, n_files;
static uintptr_t exe_base;

static void protect(const Tex *t, int prot) {
    const uintptr_t lo = (uintptr_t)GP(t->lo) & ~(uintptr_t)4095, hi = ((uintptr_t)GP(t->hi) + 4095) & ~(uintptr_t)4095;
    if (hi > lo) os_mem_protect((void *)lo, hi - lo, prot);
}

static void note(int slot, uint64_t where, uint64_t addr, const char *thread_name) {
    Ctx *c = hos_ctx();
    const uint64_t key = (uint64_t)slot << 40 | (where & ((1ull << 40) - 1));
    for (uint32_t i = (uint32_t)((key ^ key >> 23) * 2654435761u) % NPAIR, n = 0; n < NPAIR; n++, i = (i + 1) % NPAIR) {
        uint64_t k = __atomic_load_n(&pairs[i].key, __ATOMIC_ACQUIRE);
        if (!k) {
            Pair *p = &pairs[i];
            p->lr = c ? c->x[30] : 0;
            uint64_t fp = c ? c->x[29] : 0;
            p->f1 = p->f2 = 0;
            if (fp && !(fp & 7) && hos_guest_range(fp, 16)) {
                p->f1 = G64(fp + 8);
                const uint64_t up = G64(fp);
                if (up > fp && !(up & 7) && hos_guest_range(up, 16)) p->f2 = G64(up + 8);
            }
            p->addr = addr, p->thread = thread_name, p->present = hos_present_count;
            uint64_t expect = 0;
            if (__atomic_compare_exchange_n(&pairs[i].key, &expect, key, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) k = key;
            else k = expect;
        }
        if (k == key) {
            os_atomic_inc(&pairs[i].count);
            return;
        }
    }
    os_atomic_inc(&n_pairs_full);
}

static int handler(const os_fault *f) {
    if (f->kind != OS_FAULT_ACCESS || !f->write) return OS_FAULT_PASS;
    const uint64_t a = (uint64_t)f->addr, page = a & ~4095ull;
    int found = 0, inside = 0;
    const int32_t n = __atomic_load_n(&ntex, __ATOMIC_ACQUIRE);
    HosThread *th = hos_self();
    const char *tn = th ? hos_thread_name(th) : "?";
    const uint64_t where = (uint64_t)f->pc - exe_base;
    for (int i = 0; i < n_mw; i++)
        if ((mw_addr[i] & ~4095ull) == page) {
            found = 1;
            if ((a & ~63ull) == (mw_addr[i] & ~63ull) && os_atomic_inc(&mw_logged[i]) <= 40) {
                hos_log("memwatch: %#llx written at %#llx by exe+%#llx on %s at present %lld (it held %#llx)", (unsigned long long)mw_addr[i],
                        (unsigned long long)a, (unsigned long long)where, tn, (long long)hos_present_count,
                        (unsigned long long)G64(mw_addr[i] & ~7ull));
                void hos_backtrace(void);
                hos_backtrace();
            }
        }
    for (int32_t i = 0; i < n; i++) {
        const uint64_t lo = tex[i].lo, hi = tex[i].hi;
        if (!lo || tex[i].dead || page >= ((hi + 4095) & ~4095ull) || page + 4096 <= (lo & ~4095ull)) continue;
        found = 1;
        if (a >= lo && a < hi) inside = 1, note((int)i, where, a, tn);
    }
    if (!found) return OS_FAULT_PASS;
    os_atomic_inc(&n_faults);
    if (!inside) os_atomic_inc(&n_outside);
    os_mem_protect((void *)(uintptr_t)page, 4096, OS_PROT_RW);
    return OS_FAULT_RESUME;
}

static void log_pairs(void) {
    for (int i = 0; i < NPAIR; i++) {
        Pair *p = &pairs[i];
        const uint64_t k = __atomic_load_n(&p->key, __ATOMIC_ACQUIRE);
        if (!k || p->logged) continue;
        p->logged = 1;
        const Tex *t = &tex[k >> 40];
        hos_log("texwatch: texture %#llx (+%#llx) %ux%ux%u, %u levels, NVN format %#x, target %d, flags %#x, stride %u, %llu bytes "
                "(serial %llu, initialized by lr %#llx at present %lld) written by exe+%#llx (guest lr %#llx < %#llx < %#llx) "
                "on %s at present %lld",
                (unsigned long long)t->lo, (unsigned long long)(p->addr - t->lo), t->w, t->h, t->d, t->levels, t->fmt, t->target,
                t->flags, t->stride, (unsigned long long)(t->hi - t->lo), (unsigned long long)t->serial,
                (unsigned long long)t->init_lr, (long long)t->present, (unsigned long long)(k & ((1ull << 40) - 1)),
                (unsigned long long)p->lr, (unsigned long long)p->f1, (unsigned long long)p->f2, p->thread ? p->thread : "?",
                (long long)p->present);
    }
}

static void rearm(void *arg) {
    (void)arg;
    for (int k = 0;; k++) {
        os_sleep_ns(500LL * 1000000);
        log_pairs();
        if (k % 4) continue;
        os_rwlock_lock_shared(&tex_lock);
        const int32_t n = ntex;
        for (int32_t i = 0; i < n; i++)
            if (tex[i].lo && !tex[i].dead) protect(&tex[i], OS_PROT_R);
        os_rwlock_unlock_shared(&tex_lock);
        for (int i = 0; i < n_mw; i++) os_mem_protect(GP(mw_addr[i] & ~4095ull), 4096, OS_PROT_R);
    }
}

static void start(void) {
    static volatile int32_t done;
    if (os_atomic_xchg(&done, 1)) return;
    exe_base = os_exe_base();
    os_fault_add(handler, true);
    os_thread_release(os_thread_start(rearm, NULL, 0, "texwatch"));
    hos_log("texwatch: CPU writes into texture storage are watched (debug.texwatch; writers named as exe+offset: "
            "tools/re/samap.py)");
}

void texwatch_created(const void *texture, uint64_t init_lr) {
    if (!texwatch_on()) return;
    start();
    if (!textures_on()) return;
    const nvn_tex *o = (const nvn_tex *)texture;
    if (!o->gpu || o->gpu >= 0x10000000000ull || o->d.target == NVN_TEXTURE_TARGET_BUFFER) return;   /* (virtual pools: not watched) */
    const uint64_t g = (uint64_t)(uintptr_t)nvn_gpu_host(o->gpu);
    if (!g || !o->L.size || !hos_guest_range(g, o->L.size)) return;
    start();
    os_rwlock_lock(&tex_lock);
    int32_t at = -1;
    for (int32_t i = 0; i < ntex; i++)
        if (tex[i].lo && tex[i].dead) { at = i; break; }
    if (at < 0 && ntex < NTEX) at = ntex;
    if (at >= 0) {
        Tex *t = &tex[at];
        t->lo = 0;
        t->hi = g + o->L.size;
        t->gpu = o->gpu, t->serial = o->serial, t->init_lr = init_lr, t->present = hos_present_count;
        t->w = o->d.width, t->h = o->d.height, t->d = o->d.depth, t->levels = o->d.levels, t->fmt = (uint32_t)o->d.format;
        t->target = (uint32_t)o->d.target, t->flags = (uint32_t)o->d.flags;
        t->stride = nvn_tex_is_linear(&o->d) ? nvn_tex_linear_stride(&o->d) : 0;
        __atomic_store_n(&t->dead, 0, __ATOMIC_RELEASE);
        __atomic_store_n(&t->lo, g, __ATOMIC_RELEASE);
        if (at == ntex) __atomic_store_n(&ntex, ntex + 1, __ATOMIC_RELEASE);
        protect(t, OS_PROT_R);
    }
    os_rwlock_unlock(&tex_lock);
}

/* (a released slot is reused by a later texture, which overwrites its description: pairs are logged within 0.5 s of
   their fault, normally before that) */
void texwatch_released(const void *texture) {
    if (!texwatch_on()) return;
    const nvn_tex *o = (const nvn_tex *)texture;
    os_rwlock_lock(&tex_lock);
    for (int32_t i = 0; i < ntex; i++)
        if (tex[i].lo && !tex[i].dead && tex[i].serial == o->serial && tex[i].gpu == o->gpu) {
            tex[i].dead = 1;
            protect(&tex[i], OS_PROT_RW);
            break;
        }
    os_rwlock_unlock(&tex_lock);
}

/* nn_fs.c: a file read into [guest, guest + n): its pages made writable first (the kernel cannot fault), the texture noted */
static int n_wt = -1;
static os_rwlock wt_io = OS_RWLOCK_INIT;   /* (debug.watch: file reads in flight (shared) against the re-arm (exclusive)) */
static __thread int wt_io_held;
void texwatch_kernel_write(uint64_t guest, uint64_t n, const char *what) {
    if (n && n_wt > 0) {   /* (debug.watch: the kernel cannot fault, so the pages stay open until texwatch_kernel_write_done) */
        os_rwlock_lock_shared(&wt_io);
        wt_io_held = 1;
        const uintptr_t plo = (uintptr_t)GP(guest) & ~(uintptr_t)4095, phi = ((uintptr_t)GP(guest + n) + 4095) & ~(uintptr_t)4095;
        os_mem_protect((void *)plo, phi - plo, OS_PROT_RW);
    }
    if (!texwatch_on() || !n) return;
    for (int i = 0; i < n_mw; i++)
        if (mw_addr[i] >= guest && mw_addr[i] < guest + n) hos_log("memwatch: %#llx in a file read: %s", (unsigned long long)mw_addr[i], what);
    os_rwlock_lock_shared(&tex_lock);
    for (int32_t i = 0; i < ntex; i++) {
        const uint64_t lo = tex[i].lo, hi = tex[i].hi;
        if (!lo || tex[i].dead || guest >= ((hi + 4095) & ~4095ull) || guest + n <= (lo & ~4095ull)) continue;
        if (guest < hi && guest + n > lo && os_atomic_inc(&n_files) <= 40)
            hos_log("texwatch: a file read into texture %#llx %ux%ux%u NVN format %#x: %s, %llu bytes to %#llx", (unsigned long long)lo,
                    tex[i].w, tex[i].h, tex[i].d, tex[i].fmt, what, (unsigned long long)n, (unsigned long long)guest);
    }
    os_rwlock_unlock_shared(&tex_lock);
    const uintptr_t plo = (uintptr_t)GP(guest) & ~(uintptr_t)4095, phi = ((uintptr_t)GP(guest + n) + 4095) & ~(uintptr_t)4095;
    os_mem_protect((void *)plo, phi - plo, OS_PROT_RW);
}
void texwatch_kernel_write_done(void) {
    if (wt_io_held) wt_io_held = 0, os_rwlock_unlock_shared(&wt_io);
}

static void mem_find(void) {
    uint64_t lo, hi;
    hos_heap_range(&lo, &hi);
    hi += lo;
    const long pg = 4096;
    uint8_t v[256];
    int found = 0;
    const int64_t t0 = hos_now_ns();
    for (uint64_t a = lo; a < hi && found < 64; a += sizeof v * (uint64_t)pg) {
        const uint64_t len = hi - a < sizeof v * (uint64_t)pg ? hi - a : sizeof v * (uint64_t)pg;
        if (os_mem_resident(GP(a), (size_t)len, v)) continue;
        for (uint64_t k = 0; k < len / (uint64_t)pg && found < 64; k++) {
            if (!(v[k] & 1)) continue;
            const uint64_t *w = (const uint64_t *)GP(a + k * (uint64_t)pg);
            for (int j = 0; j < 512; j++)
                for (int i = 0; i < n_mf; i++)
                    if (w[j] == mf_val[i] && found++ < 64)
                        hos_log("memfind: %#llx at %#llx", (unsigned long long)mf_val[i], (unsigned long long)(a + k * (uint64_t)pg + 8 * (uint64_t)j));
        }
    }
    hos_log("memfind: done at present %lld (%d places, %.0f ms)", (long long)hos_present_count, found, (hos_now_ns() - t0) / 1e6);
}

/* debug.guestlog=<expr>[:<bytes>],... (diagnosis): at debug.dump's present (else debug.blockdump's, else debug.drawlog's)
   each item's bytes (default 8, at most 64) logged as "guestlog: <expr> = <address>: <hex bytes>", with their u32 and float
   words when whole: an RE question as a line of a run's settings. An expression is a hex number or [<expr>] (the 64-bit
   value at that address), each followed by +<hex> or -<hex> terms; e.g. [[0x84c9e740]+0x2e9]:1. A number in the static
   image is an address of labels.txt's layout (relocated as IMG_PTR does). An address that
   cannot be read ends the item ("not readable at ..."). */
/* n bytes at host address a copied into b; 0: not readable (a guest object may live in host memory: no guest mapping
   names it, so Linux reads it through process_vm_readv, which fails instead of faulting) */
static int gl_read(uint64_t a, void *b, size_t n) {
#ifdef __linux__
    struct iovec l = {b, n}, r = {(void *)(uintptr_t)a, n};
    return process_vm_readv(getpid(), &l, 1, &r, 1, 0) == (ssize_t)n;
#else
    if (!hos_mapped_range(GP(a), n)) return 0;
    memcpy(b, GP(a), n);
    return 1;
#endif
}
static int gl_quiet;   /* (debug.watch's retries: an unreadable pointer is not logged) */
/* (the named roots: "$name", set by patches with texwatch_root_set) */
static struct { char name[24]; uint64_t value; } gl_roots[8];
void texwatch_root_set(const char *name, uint64_t value) {
    for (int i = 0; i < 8; i++) {
        if (!gl_roots[i].name[0]) snprintf(gl_roots[i].name, sizeof gl_roots[i].name, "%s", name);
        if (!strcmp(gl_roots[i].name, name)) {
            __atomic_store_n(&gl_roots[i].value, value, __ATOMIC_RELAXED);
            return;
        }
    }
}
static const char *gl_expr(const char *s, uint64_t *out, int *ok) {
    uint64_t v = 0;
    while (*s == ' ') s++;
    if (*s == '$') {
        size_t n = 0;
        while (s[1 + n] && (s[1 + n] == '_' || (s[1 + n] >= 'a' && s[1 + n] <= 'z') || (s[1 + n] >= '0' && s[1 + n] <= '9'))) n++;
        int found = 0;
        for (int i = 0; i < 8 && !found; i++)
            if (gl_roots[i].name[0] && strlen(gl_roots[i].name) == n && !strncmp(gl_roots[i].name, s + 1, n))
                v = __atomic_load_n(&gl_roots[i].value, __ATOMIC_RELAXED), found = 1;
        if (!found || !v) *ok = 0;
        s += 1 + n;
    } else if (*s == '@') {   /* (@<hex>: the guest address an NVN GPU address maps to; unmapped: not resolved yet) */
        char *e;
        const uint64_t gpu = strtoull(s + 1, &e, 16);
        if (e == s + 1) *ok = 0;
        v = (uint64_t)(uintptr_t)nvn_gpu_host(gpu);
        if (!v) *ok = 0;
        s = e;
    } else if (*s == '[') {
        s = gl_expr(s + 1, &v, ok);
        if (*s == ']') s++;
        else *ok = 0;
        uint64_t p = 0;
        if (*ok && !gl_read(v, &p, 8)) {
            if (!gl_quiet) hos_log("guestlog: not readable at %#llx", (unsigned long long)v);
            *ok = 0;
        }
        v = p;
    } else {
        char *e;
        v = strtoull(s, &e, 16);
        if (e == s) *ok = 0;
        if (v >= hos_image_base && v < hos_image_end) v = hos_img_addr(v);   /* (a static-image address, as labels.txt names it) */
        s = e;
    }
    for (;;) {
        while (*s == ' ') s++;
        if (*s != '+' && *s != '-') break;
        const int neg = *s == '-';
        char *e;
        const uint64_t t = strtoull(s + 1, &e, 16);
        if (e == s + 1) *ok = 0;
        v = neg ? v - t : v + t;
        s = e;
    }
    *out = v;
    return s;
}
static void guestlog_frame(void) {
    static long long at = -2;
    static char list[1024];
    if (at == -2) {
        snprintf(list, sizeof list, "%s", setting_str(SET_DBG_GUESTLOG));
        const char *p = setting_str(SET_DBG_DUMP);
        if (!p || !*p) p = setting_str(SET_DBG_BLOCKDUMP);
        if (!p || !*p) p = setting_str(SET_DBG_DRAWLOG);
        at = *list && p && *p ? atoll(p) : -1;
    }
    if (at < 0 || hos_present_count != at) return;
    for (char *item = list; item && *item;) {
        char *next = strchr(item, ',');
        if (next) *next++ = 0;
        uint64_t a = 0;
        int ok = 1;
        const char *e = gl_expr(item, &a, &ok);
        int n = *e == ':' ? atoi(e + 1) : 8;
        if (n < 1) n = 1;
        if (n > 64) n = 64;
        uint8_t b[64];
        if (!ok || !gl_read(a, b, (size_t)n)) {
            hos_log("guestlog: %s: not read (%s)", item, ok ? "not readable" : "a bad expression or pointer");
        } else {
            char line[1024];
            int k = snprintf(line, sizeof line, "guestlog: %s = %#llx:", item, (unsigned long long)a);
            for (int i = 0; i < n; i++) k += snprintf(line + k, sizeof line - k, " %02x", b[i]);
            for (int i = 0; i + 4 <= n && n % 4 == 0; i += 4) {
                uint32_t w;
                float f;
                memcpy(&w, b + i, 4), memcpy(&f, b + i, 4);
                k += snprintf(line + k, sizeof line - k, "%s %#x (%g)", i ? "," : " |", w, f);
            }
            hos_log("%s", line);
        }
        item = next;
    }
}

/* debug.watch=<expr>[:<bytes>],... (diagnosis): guest writes that change an item's bytes (default 4, at most 64; at
   most 16 items), each logged with its writer: "watch: <expr> = <address>: <old> -> <new> by exe+<host pc> (guest lr
   <lr> < <f1> < <f2>) on <thread> at present <n>", the old and new bytes with their u32 and float words when whole. The
   expressions are guestlog's. Each present every item is evaluated again (quietly: a root not there yet is no error):
   the first address it gives is watched, and a later different one (the object rebuilt) moves the watch, which is
   logged. The item's pages are made read-only. Where the host single-steps (os_fault_step: Linux on x86-64) every write
   into such a page opens it for that one instruction: the items on the page are compared before and after, a change
   logged with that writer when the write reaches the item (a store of up to 64 bytes; else "by a writer not seen, while
   the page was open for" that writer: another thread's), and the page is closed again. Elsewhere a write that may touch
   an item is noted with its writer and leaves its page open until the watch thread ("watch", every 1 ms) compares the
   bytes, logs a change with the writers noted since the compare before, and protects the pages again. Either way the
   watch thread's compare also catches a change no fault saw, logged "by a writer not seen" (another thread's write
   while the page was open, or a file read: nn_fs.c opens its pages and holds the re-arm off until it is done, since the
   kernel's writes cannot fault). At most 400 changes an item are logged. A watched page also holding a debug.memwatch
   address or a watched texture is reported to one of the two only. */
#define NW 16
#define NREC 4096
typedef struct {
    char expr[160];
    int n;
    volatile uint64_t want;   /* (the present thread's evaluation; the watch thread moves addr to it) */
    volatile uint64_t addr;   /* (the watched address, 0: none; read by the fault handler) */
    volatile uint64_t old;    /* (the address before a move: its pages' faults still resumed) */
    uint64_t seen, bad;       /* (records up to seen reported for the item; the last address logged as not guest memory) */
    uint8_t last[64];
    int32_t changes;
} Watch;
typedef struct {
    volatile uint64_t seq;   /* (the record's index + 1 once written) */
    uint32_t mask;           /* (the items the write may touch) */
    uint64_t pc, lr, f1, f2;
    const char *thread;
    int64_t present;
} WatchRec;
static Watch wt[NW];
static WatchRec wrec[NREC];
static volatile uint64_t wrec_head;   /* (records taken) */
static volatile int32_t wrec_lost;

static int watch_touches(const Watch *w, uint64_t addr, uint64_t a) {
    return addr && a + 16 > addr && a < addr + (uint64_t)w->n;
}
static int watch_page(uint64_t page) {
    for (int i = 0; i < n_wt; i++)
        for (int j = 0; j < 2; j++) {
            const uint64_t a = j ? wt[i].old : wt[i].addr;
            if (a && page >= (a & ~4095ull) && page <= ((a + (uint64_t)wt[i].n - 1) & ~4095ull)) return 1;
        }
    return 0;
}
/* (the writer as the fault found it: the host pc as exe+offset, the guest lr and two frames' return addresses) */
static void watch_writer(WatchRec *r, uintptr_t pc) {
    Ctx *c = hos_ctx();
    HosThread *th = hos_self();
    r->pc = (uint64_t)pc - exe_base, r->lr = c ? c->x[30] : 0, r->f1 = r->f2 = 0;
    const uint64_t fp = c ? c->x[29] : 0;
    if (fp && !(fp & 7) && hos_guest_range(fp, 16)) {
        r->f1 = G64(fp + 8);
        const uint64_t up = G64(fp);
        if (up > fp && !(up & 7) && hos_guest_range(up, 16)) r->f2 = G64(up + 8);
    }
    r->thread = th ? hos_thread_name(th) : "?", r->present = hos_present_count;
}
/* (the single step: per thread, the write's pages opened and the items' bytes before it; after the step each item it
   changed is a change record, and the pages are protected again) */
typedef struct {
    WatchRec w;
    uint32_t touched;   /* (items the faulting address reaches: a store of up to 64 bytes) */
    uint64_t pages[4];
    int npages;
    uint8_t old[NW][64];
} WatchStep;
typedef struct {
    volatile uint64_t seq;
    int item, touched;   /* (touched 0: another thread's write while the page was open for w's step) */
    uint8_t old[64], now[64];
    WatchRec w;
} WatchChg;
#define NCHG 1024
static WatchChg wchg[NCHG];
static volatile uint64_t wchg_head;
static __thread WatchStep wstep;
static __thread int wstep_on;
static int wstep_ok = -1;   /* (os_fault_step available: set before the handler is added) */
static void watch_stepped(void *arg) {
    (void)arg;
    for (int i = 0; i < n_wt; i++) {
        const uint64_t a = wt[i].addr;
        if (!(wstep.w.mask >> i & 1) || !a || !memcmp(GP(a), wstep.old[i], (size_t)wt[i].n)) continue;
        const uint64_t k = __atomic_fetch_add(&wchg_head, 1, __ATOMIC_ACQ_REL);
        WatchChg *c = &wchg[k % NCHG];
        c->item = i, c->touched = (int)(wstep.touched >> i & 1), c->w = wstep.w;
        memcpy(c->old, wstep.old[i], (size_t)wt[i].n), memcpy(c->now, GP(a), (size_t)wt[i].n);
        __atomic_store_n(&c->seq, k + 1, __ATOMIC_RELEASE);
    }
    for (int i = 0; i < wstep.npages; i++)
        if (watch_page(wstep.pages[i])) os_mem_protect((void *)(uintptr_t)wstep.pages[i], 4096, OS_PROT_R);
    wstep_on = 0;
}
static int watch_fault(const os_fault *f) {
    if (f->kind != OS_FAULT_ACCESS || !f->write) return OS_FAULT_PASS;
    const uint64_t a = (uint64_t)f->addr, page = a & ~4095ull;
    if (!watch_page(page)) return OS_FAULT_PASS;
    uint32_t mask = 0;
    for (int i = 0; i < n_wt; i++)
        if (watch_touches(&wt[i], wt[i].addr, a)) mask |= 1u << i;
    if (wstep_ok > 0) {   /* (every write into a watched page stepped: the page is closed again right after it; every item
                             on the page compared, whatever the store's width) */
        mask = 0;
        for (int i = 0; i < n_wt; i++) {
            const uint64_t ia = wt[i].addr;
            if (ia && page >= (ia & ~4095ull) && page <= ((ia + (uint64_t)wt[i].n - 1) & ~4095ull)) mask |= 1u << i;
        }
        if (!wstep_on) {
            wstep_on = 1, wstep.npages = 0, wstep.w.mask = 0, wstep.touched = 0;
            watch_writer(&wstep.w, f->pc);
        }
        for (int i = 0; i < n_wt; i++)
            if ((mask >> i & 1) && !(wstep.w.mask >> i & 1)) memcpy(wstep.old[i], GP(wt[i].addr), (size_t)wt[i].n);
        wstep.w.mask |= mask;
        for (int i = 0; i < n_wt; i++)
            if (wt[i].addr && a + 64 > wt[i].addr && a < wt[i].addr + (uint64_t)wt[i].n) wstep.touched |= 1u << i;
        if (wstep.npages < 4) wstep.pages[wstep.npages++] = page;
        os_fault_step(watch_stepped, NULL);
    } else if (mask) {
        const uint64_t k = __atomic_fetch_add(&wrec_head, 1, __ATOMIC_ACQ_REL);
        WatchRec *r = &wrec[k % NREC];
        r->mask = mask;
        watch_writer(r, f->pc);
        __atomic_store_n(&r->seq, k + 1, __ATOMIC_RELEASE);
    }
    os_mem_protect((void *)(uintptr_t)page, 4096, OS_PROT_RW);
    return OS_FAULT_RESUME;
}
static int watch_bytes(char *s, size_t m, const uint8_t *b, int n) {
    int k = 0;
    for (int i = 0; i < n; i++) k += snprintf(s + k, m - k, "%s%02x", i ? " " : "", b[i]);
    for (int i = 0; i + 4 <= n && n % 4 == 0; i += 4) {
        uint32_t w;
        float f;
        memcpy(&w, b + i, 4), memcpy(&f, b + i, 4);
        k += snprintf(s + k, m - k, "%s %#x (%g)", i ? "," : " |", w, f);
    }
    return k;
}
static void watch_protect(const Watch *w, uint64_t a, int prot) {
    const uint64_t lo = a & ~4095ull, hi = (a + (uint64_t)w->n + 4095) & ~4095ull;
    os_mem_protect(GP(lo), hi - lo, prot);
}
static void watch_thread(void *arg) {
    (void)arg;
    uint64_t done = 0, prev = 0;   /* (records reported or dropped; the head at the compare before) */
    uint64_t chg_done = 0;
    for (;;) {
        os_sleep_ns(1000000);
        const uint64_t head = __atomic_load_n(&wrec_head, __ATOMIC_ACQUIRE);
        if (head - done > NREC) os_atomic_inc(&wrec_lost), done = head - NREC;
        /* (the stepped writes' changes, in order: each with its writer) */
        const uint64_t chg_head = __atomic_load_n(&wchg_head, __ATOMIC_ACQUIRE);
        if (chg_head - chg_done > NCHG) {
            hos_log("watch: %llu changes lost (the change records overran)", (unsigned long long)(chg_head - chg_done - NCHG));
            chg_done = chg_head - NCHG;
        }
        for (; chg_done < chg_head; chg_done++) {
            const WatchChg *c = &wchg[chg_done % NCHG];
            if (__atomic_load_n(&c->seq, __ATOMIC_ACQUIRE) != chg_done + 1) break;   /* (still being written: the next tick) */
            Watch *w = &wt[c->item];
            if (w->changes++ < 400) {
                char line[1024];
                int k = snprintf(line, sizeof line, "watch: %s = %#llx: ", w->expr, (unsigned long long)w->addr);
                k += watch_bytes(line + k, sizeof line - k, c->old, w->n);
                k += snprintf(line + k, sizeof line - k, " -> ");
                k += watch_bytes(line + k, sizeof line - k, c->now, w->n);
                snprintf(line + k, sizeof line - k, "%s exe+%#llx (guest lr %#llx < %#llx < %#llx) on %s at present %lld",
                         c->touched ? " by" : " by a writer not seen, while the page was open for", (unsigned long long)c->w.pc,
                         (unsigned long long)c->w.lr, (unsigned long long)c->w.f1, (unsigned long long)c->w.f2, c->w.thread ? c->w.thread : "?",
                         (long long)c->w.present);
                hos_log("%s", line);
                if (w->changes == 400) hos_log("watch: %s: 400 changes logged, no more", w->expr);
            }
            memcpy(w->last, c->now, (size_t)w->n);
        }
        for (int i = 0; i < n_wt; i++) {
            Watch *w = &wt[i];
            const uint64_t want = __atomic_load_n(&w->want, __ATOMIC_ACQUIRE);
            if (want != w->addr) {   /* (the first address, or the object moved) */
                const uint64_t old = w->addr;
                __atomic_store_n(&w->old, old, __ATOMIC_RELEASE);
                if (old) watch_protect(w, old, OS_PROT_RW);   /* (a page another item shares: protected again below) */
                memcpy(w->last, GP(want), (size_t)w->n);
                char s[512];
                watch_bytes(s, sizeof s, w->last, w->n);
                hos_log("watch: %s %s %#llx at present %lld: %s", w->expr, old ? "moved to" : "at", (unsigned long long)want,
                        (long long)hos_present_count, s);
                __atomic_store_n(&w->addr, want, __ATOMIC_RELEASE);
                continue;
            }
            if (!w->addr) continue;
            uint8_t now[64];
            memcpy(now, GP(w->addr), (size_t)w->n);
            if (!memcmp(now, w->last, (size_t)w->n)) continue;
            if (w->changes++ < 400) {
                char line[2048];
                int k = snprintf(line, sizeof line, "watch: %s = %#llx: ", w->expr, (unsigned long long)w->addr);
                k += watch_bytes(line + k, sizeof line - k, w->last, w->n);
                k += snprintf(line + k, sizeof line - k, " -> ");
                k += watch_bytes(line + k, sizeof line - k, now, w->n);
                int writers = 0;
                for (uint64_t q = done > w->seen ? done : w->seen; q < head && k < (int)sizeof line - 200; q++) {
                    const WatchRec *r = &wrec[q % NREC];
                    if (__atomic_load_n(&r->seq, __ATOMIC_ACQUIRE) != q + 1 || !(r->mask >> i & 1)) continue;
                    k += snprintf(line + k, sizeof line - k, "%s exe+%#llx (guest lr %#llx < %#llx < %#llx) on %s at present %lld",
                                  writers++ ? ";" : " by", (unsigned long long)r->pc, (unsigned long long)r->lr, (unsigned long long)r->f1,
                                  (unsigned long long)r->f2, r->thread ? r->thread : "?", (long long)r->present);
                }
                if (!writers) snprintf(line + k, sizeof line - k, " by a writer not seen at present %lld", (long long)hos_present_count);
                hos_log("%s", line);
                w->seen = head;
                if (w->changes == 400) hos_log("watch: %s: 400 changes logged, no more", w->expr);
            }
            memcpy(w->last, now, (size_t)w->n);
        }
        /* (records from before the compare before: their writes are done, reported or not a change; later ones may
           still be on their way) */
        done = prev > done ? prev : done;
        prev = head;
        os_rwlock_lock(&wt_io);
        for (int i = 0; i < n_wt; i++)
            if (wt[i].addr) watch_protect(&wt[i], wt[i].addr, OS_PROT_R);
        os_rwlock_unlock(&wt_io);
    }
}
static void watch_frame(void) {
    static char list[1024];
    if (n_wt < 0) {
        n_wt = 0;
        snprintf(list, sizeof list, "%s", setting_str(SET_DBG_WATCH));
        for (char *item = list; *item && n_wt < NW;) {
            char *next = strchr(item, ',');
            if (next) *next++ = 0;
            Watch *w = &wt[n_wt++];
            snprintf(w->expr, sizeof w->expr, "%s", item);
            char *colon = strchr(w->expr, ':');
            w->n = colon ? atoi(colon + 1) : 4;
            if (colon) *colon = 0;
            if (w->n < 1) w->n = 1;
            if (w->n > 64) w->n = 64;
            if (!next) break;
            item = next;
        }
        if (!n_wt) return;
        exe_base = os_exe_base();
        wstep_ok = os_fault_step(NULL, NULL) ? 1 : 0;   /* (a probe: the request lapses, no resume follows it) */
        os_fault_add(watch_fault, true);
        os_thread_release(os_thread_start(watch_thread, NULL, 0, "watch"));
        hos_log("watch: %d items watched (debug.watch; writers named as exe+offset: tools/re/samap.py)", n_wt);
    }
    gl_quiet = 1;
    for (int i = 0; i < n_wt; i++) {
        Watch *w = &wt[i];
        uint64_t a = 0;
        int ok = 1;
        const char *e = gl_expr(w->expr, &a, &ok);
        if (!ok || *e || !a || a == w->want) continue;
        if (!hos_guest_range(a, (uint64_t)w->n)) {   /* (host memory: a kernel write into a protected page would fail) */
            if (a == w->bad) continue;
            w->bad = a;
            hos_log("watch: %s = %#llx is not guest memory: not watched", w->expr, (unsigned long long)a);
            continue;
        }
        __atomic_store_n(&w->want, a, __ATOMIC_RELEASE);
    }
    gl_quiet = 0;
}

void texwatch_frame(void) {
    guestlog_frame();
    watch_frame();
    if (!texwatch_on()) return;
    if (n_mf && hos_present_count == mf_present) mem_find();
    if (!textures_on() || hos_present_count % 600) return;
    int32_t pairs_n = 0;
    for (int i = 0; i < NPAIR; i++) pairs_n += pairs[i].key != 0;
    hos_log("texwatch: %ld textures watched (slots), %ld faults (%ld outside a texture), %ld (texture, writer) pairs (%ld not kept), "
            "%ld file reads into one", (long)ntex, (long)n_faults, (long)n_outside, (long)pairs_n, (long)n_pairs_full, (long)n_files);
}
