/* statecmp: what a function's calls leave, written for ounce statecmp (docs/twin.md, "When the twin can't run the body").

   A statecmp build (ounce build <game> --statecmp <label>) has the lift make f_<label> call hos_statecmp_enter, then the
   function (the game's lifted body in a reference build, a patch's entry, libs' port, in the other), then
   hos_statecmp_leave (ounce/lift part.rs). Every call that reaches f_<label> is seen: a BL, a tail branch, a code
   pointer, a GUEST_CALL's body. A libs function that calls libs' port by its C++ name does not reach it.

   Off unless debug.statecmp (the spec, its lines separated by ';') and debug.statecmp_out (the file) are set (ounce
   statecmp sets both; a reference older than this file gets a copy that reads HOS_STATECMP and HOS_STATECMP_OUT from
   the environment instead, statecmp.rs):
     calls N              the first N calls only (0: all)
     follow D S           from each object dumped, every word that points into the heap, the system region, the VAMM
                          region, an address region or a pool mapped from Vulkan is followed D levels deep, S bytes there
     obj ROOT[,OFF]... N  N bytes at ROOT (x0..x7: the register at the call; ret: x0 after it), each OFF first the
                          pointer at that offset of what the call left (x0,0x10 is what x0+0x10 points to)
   At leave, for a call within the first N, the file gets (text, one call after another):
     call <n> <entry> <thread> <lr>   range <kind> <base> <size>...   arg <k> <value>...   ret <value>
     obj <path> <address> <size> <bytes in hex>...   code <value> <guest address>...   end
   kinds: image, heap, sys, vamm, region, gpu; a code line a word that is a host function pointer the game holds (its
   guest address; it differs between builds). ounce statecmp rewrites the pointers relative to their region or to an
   object of the same call and compares the calls of two builds. The lines are written under a lock, a call whole. */
#include "hos.h"
#include "rx_nvn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void hos_statecmp_enter(Ctx *A64_NOESC c, uint64_t entry);
void hos_statecmp_leave(Ctx *A64_NOESC c, uint64_t entry);

enum { SPEC_OBJS = 16, SPEC_HOPS = 8, FRAMES = 32, OBJS = 1024, RANGES = 16384, CODES = 4096 };
static const uint64_t BYTES = 8u << 20;   /* (a call's dump at most) */
typedef struct { int root; int hops; uint64_t off[SPEC_HOPS]; uint64_t size; char text[96]; } SpecObj;
static struct { int32_t state; uint64_t calls, depth, follow; int nobj; SpecObj obj[SPEC_OBJS]; FILE *out; } sc;
static volatile int32_t sc_lock, sc_once;
static volatile int64_t sc_count;
typedef struct { uint64_t entry, n, x[8], lr; } Frame;
static _Thread_local struct { Frame f[FRAMES]; int n; } frames;

static uint64_t num(const char **p) {
    while (**p == ' ' || **p == ',') (*p)++;
    char *end;
    const uint64_t v = strtoull(*p, &end, 0);
    *p = end;
    return v;
}

/* the spec (debug.statecmp): a malformed line stops the game, naming it */
static void parse(const char *spec) {
    for (const char *p = spec; p && *p;) {
        const char *e = strchr(p, ';');
        const size_t len = e ? (size_t)(e - p) : strlen(p);
        char line[256];
        snprintf(line, sizeof line, "%.*s", (int)(len < 255 ? len : 255), p);
        const char *q = line;
        while (*q == ' ') q++;
        if (!strncmp(q, "calls ", 6)) {
            q += 6, sc.calls = num(&q);
        } else if (!strncmp(q, "follow ", 7)) {
            q += 7, sc.depth = num(&q), sc.follow = num(&q);
        } else if (!strncmp(q, "obj ", 4) && sc.nobj < SPEC_OBJS) {
            SpecObj *o = &sc.obj[sc.nobj++];
            q += 4;
            while (*q == ' ') q++;
            const char *path = q;
            if (q[0] == 'x' && q[1] >= '0' && q[1] <= '7') o->root = q[1] - '0', q += 2;
            else if (!strncmp(q, "ret", 3)) o->root = -1, q += 3;
            else hos_fatal(NULL, "statecmp: debug.statecmp: %s: the root is x0..x7 or ret", line);
            while (*q == ',' && o->hops < SPEC_HOPS) q++, o->off[o->hops++] = num(&q);
            snprintf(o->text, sizeof o->text, "%.*s", (int)(q - path), path);
            o->size = num(&q);
            if (!o->size) hos_fatal(NULL, "statecmp: debug.statecmp: %s: no size", line);
        } else if (*q) {
            hos_fatal(NULL, "statecmp: debug.statecmp: %s: calls N, follow D S or obj ROOT[,OFF]... N", line);
        }
        p = e ? e + 1 : NULL;
    }
}

static int on(void) {
    int32_t s = __atomic_load_n(&sc.state, __ATOMIC_ACQUIRE);
    if (s) return s > 0;
    while (__atomic_exchange_n(&sc_once, 1, __ATOMIC_ACQUIRE)) {}
    if (!sc.state) {
        const char *spec = setting_str(SET_DBG_STATECMP), *path = setting_str(SET_DBG_STATECMP_OUT);
        s = -1;
        if (spec && *spec && path && *path) {
            parse(spec);
            sc.out = fopen(path, "w");
            if (!sc.out) hos_fatal(NULL, "statecmp: debug.statecmp_out %s cannot be written", path);
            hos_log("statecmp: on, the calls written to %s", path);
            s = 1;
        }
        __atomic_store_n(&sc.state, s, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&sc_once, 0, __ATOMIC_RELEASE);
    return sc.state > 0;
}

void hos_statecmp_enter(Ctx *A64_NOESC c, uint64_t entry) {
    if (!on()) return;
    const int d = frames.n++;
    if (d >= FRAMES) return;
    Frame *f = &frames.f[d];
    f->entry = entry, f->n = (uint64_t)__atomic_add_fetch(&sc_count, 1, __ATOMIC_RELAXED), f->lr = c->x[30];
    memcpy(f->x, c->x, sizeof f->x);
}

/* the guest's memory at the call: {base, size, kind} (kind 0 image .. 4 region, 5 a pool mapped from Vulkan) */
static uint64_t rg[RANGES][3];
static int nrg;
static const char *const KIND[] = {"image", "heap", "sys", "vamm", "region", "gpu"};
static void ranges(void) {
    static nvn_address_range g[RANGES];   /* (under sc_lock, as rg) */
    nrg = hos_mem_ranges(rg, RANGES);
    const int ng = (int)nvn_gpu_mapped_list(g, RANGES);
    /* (a range left out would leave its objects out of the comparison, unseen) */
    if (nrg + ng > RANGES) hos_fatal(NULL, "statecmp: %d memory ranges and %d mapped pools, more than RANGES (%d)", nrg, ng, RANGES);
    for (int i = 0; i < ng; i++) rg[nrg][0] = g[i].cpu, rg[nrg][1] = g[i].size, rg[nrg][2] = 5, nrg++;
}
/* the range that holds [a, a + n), -1 none (a gpu mapping first: it may lie in a region) */
static int range_of(uint64_t a, uint64_t n) {
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < nrg; i++)
            if ((rg[i][2] == 5) == (pass == 0) && a >= rg[i][0] && a - rg[i][0] < rg[i][1] && n <= rg[i][1] - (a - rg[i][0])) return i;
    return -1;
}

typedef struct { uint64_t addr, size; int depth; char path[160]; } Obj;
static Obj objs[OBJS];
static uint64_t codes[CODES][2];
static int ncodes;
static void code_of(uint64_t v) {
    if (v < 0x10000) return;
    const uint64_t g = a64_guest_of(v);
    if (g == v) return;
    for (int i = 0; i < ncodes; i++)
        if (codes[i][0] == v) return;
    if (ncodes < CODES) codes[ncodes][0] = v, codes[ncodes][1] = g, ncodes++;
}

/* an object of the call: [a, a + size) clamped to its range, unless one of the call's already starts there */
static int add(int *n, uint64_t *bytes, uint64_t a, uint64_t size, int depth, const char *path) {
    const int r = range_of(a, 1);
    if (r < 0 || *n >= OBJS || *bytes >= BYTES) return 0;
    for (int i = 0; i < *n; i++)
        if (objs[i].addr == a) return 0;
    const uint64_t room = rg[r][1] - (a - rg[r][0]);
    if (size > room) size = room;
    if (!hos_mapped_range(GP(a), size) && rg[r][2] != 5) return 0;
    Obj *o = &objs[(*n)++];
    o->addr = a, o->size = size, o->depth = depth;
    snprintf(o->path, sizeof o->path, "%s", path);
    *bytes += size;
    return 1;
}

void hos_statecmp_leave(Ctx *A64_NOESC c, uint64_t entry) {
    if (!on()) return;
    const int d = --frames.n;
    if (d < 0) { frames.n = 0; return; }
    if (d >= FRAMES) return;
    const Frame *f = &frames.f[d];
    if (f->entry != entry || (sc.calls && f->n > sc.calls)) return;
    while (__atomic_exchange_n(&sc_lock, 1, __ATOMIC_ACQUIRE)) {}
    ranges();
    ncodes = 0;
    int n = 0;
    uint64_t bytes = 0;
    for (int k = 0; k < sc.nobj; k++) {
        const SpecObj *s = &sc.obj[k];
        uint64_t a = s->root < 0 ? c->x[0] : f->x[s->root];
        int ok = 1;
        for (int h = 0; h < s->hops && ok; h++) {
            ok = range_of(a + s->off[h], 8) >= 0 && hos_mapped_range(GP(a + s->off[h]), 8);
            if (ok) a = G64(a + s->off[h]);
        }
        if (ok) add(&n, &bytes, a, s->size, 0, s->text);
    }
    /* (followed breadth first: every word of an object that points into memory other than the image's) */
    for (int i = 0; i < n; i++) {
        const Obj o = objs[i];
        for (uint64_t off = 0; off + 8 <= o.size; off += 8) {
            const uint64_t v = G64(o.addr + off);
            code_of(v);
            if (o.depth >= (int)sc.depth) continue;
            const int r = range_of(v, 1);
            if (r < 0 || rg[r][2] == 0) continue;
            char path[160];
            snprintf(path, sizeof path, "%s+0x%llx->", o.path, (unsigned long long)off);
            add(&n, &bytes, v, sc.follow, o.depth + 1, path);
        }
    }
    FILE *out = sc.out;
    const HosThread *t = hos_self();
    fprintf(out, "call %llu %#llx %llu %#llx\n", (unsigned long long)f->n, (unsigned long long)entry,
            (unsigned long long)(t ? hos_thread_id((HosThread *)t) : 0), (unsigned long long)f->lr);
    for (int i = 0; i < nrg; i++)
        fprintf(out, "range %s %#llx %#llx\n", KIND[rg[i][2] < 6 ? rg[i][2] : 4], (unsigned long long)rg[i][0], (unsigned long long)rg[i][1]);
    for (int k = 0; k < 8; k++) fprintf(out, "arg %d %#llx\n", k, (unsigned long long)f->x[k]);
    code_of(c->x[0]);
    fprintf(out, "ret %#llx\n", (unsigned long long)c->x[0]);
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < n; i++) {
        fprintf(out, "obj %s %#llx %#llx ", objs[i].path, (unsigned long long)objs[i].addr, (unsigned long long)objs[i].size);
        const uint8_t *p = (const uint8_t *)GP(objs[i].addr);
        for (uint64_t b = 0; b < objs[i].size; b++) fputc(hex[p[b] >> 4], out), fputc(hex[p[b] & 15], out);
        fputc('\n', out);
    }
    for (int i = 0; i < ncodes; i++) fprintf(out, "code %#llx %#llx\n", (unsigned long long)codes[i][0], (unsigned long long)codes[i][1]);
    fputs("end\n", out);
    fflush(out);
    __atomic_store_n(&sc_lock, 0, __ATOMIC_RELEASE);
}
