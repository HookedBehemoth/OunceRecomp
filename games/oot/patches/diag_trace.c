/* debug.trace=<pc>[:<item>;...],... (diagnosis only, either back end): each entry of a traced guest function logged as
   "trace: <pc> #<n> <items> lr <x30> < <frame 1> < ... (6 frames through x29) on <thread> at present <p>".

   The binary is lifted ahead of time, so a pc is traceable only where a site below hooks it (PATCH_AT before its first
   instruction, passing x0..x3, x29 and x30); a pc in the setting with no site stops the run at the first present. An
   item is a register (x0..x3: 64 bits, w0..w3: 32), or [xN+hex] / [xN-hex] (the u32 there), or [xN+hex]q (the u64).
   Without items: x0..x3. Each site logs its first 4096 entries. To trace another function, add a site (one PATCH_AT_SITE
   line with its first word) and rebuild the game. */
#include "hos.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __linux__
#include <sys/uio.h>
#include <unistd.h>
#endif

extern volatile int64_t hos_present_count;

enum { kMaxTraces = 16, kMaxEntries = 4096 };
typedef struct {
    uint64_t pc;
    char items[192];
    int seen;   /* (a site reached it: a pc no site has is reported) */
    long long entries;
} Trace;
static Trace traces[kMaxTraces];
static int ntraces = -1;

static void trace_parse(void) {
    static char list[1024];
    snprintf(list, sizeof list, "%s", setting_str(SET_DBG_TRACE));
    ntraces = 0;
    for (char *item = list; item && *item && ntraces < kMaxTraces;) {
        char *next = strchr(item, ',');
        if (next) *next++ = 0;
        Trace *t = &traces[ntraces++];
        t->pc = strtoull(item, NULL, 16);
        const char *c = strchr(item, ':');
        snprintf(t->items, sizeof t->items, "%s", c ? c + 1 : "x0;x1;x2;x3");
        item = next;
    }
}

/* (a read that fails instead of faulting: the walked pointers are not trusted) */
static int sread(uint64_t a, void *b, size_t n) {
    if (!hos_guest_range(a, n)) return 0;
#ifdef __linux__
    struct iovec l = {b, n}, r = {GP(a), n};
    return process_vm_readv(getpid(), &l, 1, &r, 1, 0) == (ssize_t)n;
#else
    if (!hos_mapped_range(GP(a), n)) return 0;
    memcpy(b, GP(a), n);
    return 1;
#endif
}
static uint64_t rd(uint64_t a, int n) {
    uint64_t v = 0;
    return sread(a, &v, (size_t)n) ? v : ~0ull;
}

/* (one entry: the items, then x30 and the frames through x29) */
static void trace_hit(uint64_t pc, const uint64_t x[4], uint64_t fp, uint64_t lr) {
    if (ntraces < 0) trace_parse();
    Trace *t = NULL;
    for (int i = 0; i < ntraces; i++)
        if (traces[i].pc == pc) t = &traces[i];
    if (!t || t->entries >= kMaxEntries) return;
    t->seen = 1;
    char line[1024];
    int k = snprintf(line, sizeof line, "trace: %#llx #%lld", (unsigned long long)pc, t->entries++);
    char items[192];
    snprintf(items, sizeof items, "%s", t->items);
    for (char *it = items; it && *it && k < (int)sizeof line - 64;) {
        char *next = strchr(it, ';');
        if (next) *next++ = 0;
        if ((it[0] == 'x' || it[0] == 'w') && it[1] >= '0' && it[1] <= '3' && !it[2]) {
            const uint64_t v = x[it[1] - '0'];
            k += snprintf(line + k, sizeof line - k, " %s %#llx", it, (unsigned long long)(it[0] == 'w' ? (uint32_t)v : v));
        } else if (it[0] == '[' && it[1] == 'x' && it[2] >= '0' && it[2] <= '3') {
            char *e;
            const int neg = it[3] == '-';
            const uint64_t off = it[3] == '+' || it[3] == '-' ? strtoull(it + 4, &e, 16) : 0;
            const int q = strchr(it, 'q') != NULL;
            const uint64_t a = neg ? x[it[2] - '0'] - off : x[it[2] - '0'] + off;
            const uint64_t v = rd(a, q ? 8 : 4);
            if (v == ~0ull) k += snprintf(line + k, sizeof line - k, " %s (not readable at %#llx)", it, (unsigned long long)a);
            else if (q) k += snprintf(line + k, sizeof line - k, " %s %#llx", it, (unsigned long long)v);
            else {
                float f;
                const uint32_t w = (uint32_t)v;
                memcpy(&f, &w, 4);
                k += snprintf(line + k, sizeof line - k, " %s %#x (%g)", it, w, f);
            }
        } else {
            hos_log("trace: %#llx: the item %s is not xN, wN or [xN+hex] (N 0..3)", (unsigned long long)pc, it);
            abort();
        }
        it = next;
    }
    k += snprintf(line + k, sizeof line - k, " lr %#llx", (unsigned long long)lr);
    for (int i = 0; i < 6 && fp && !(fp & 7) && k < (int)sizeof line - 32; i++) {
        uint64_t fr[2];
        if (!sread(fp, fr, sizeof fr)) break;
        k += snprintf(line + k, sizeof line - k, " < %#llx", (unsigned long long)fr[1]);
        const uint64_t up = fr[0];
        if (up <= fp) break;
        fp = up;
    }
    HosThread *th = hos_self();
    hos_log("%s on %s at present %lld", line, th ? hos_thread_name(th) : "?", (long long)hos_present_count);
}

/* (called at each present: a traced pc no site has stops the run) */
void diag_trace_frame(void) {
    static int checked;
    if (checked) return;
    checked = 1;
    if (ntraces < 0) trace_parse();
    static const uint64_t sites[] = {0x83ad7c10, 0x83b0e050, 0x80d465e0, 0x832c4e7c};
    for (int i = 0; i < ntraces; i++) {
        int ok = 0;
        for (size_t s = 0; s < sizeof sites / sizeof *sites; s++) ok |= sites[s] == traces[i].pc;
        if (!ok) {
            hos_log("trace: %#llx has no trace site (games/oot/patches/diag_trace.c)", (unsigned long long)traces[i].pc);
            abort();
        }
    }
}

/* (bake_data_records_base_set: str w1, [x0, #0x14]) */
PATCH_AT(0x83ad7c10, word(0xb9001401), before, none, diag_trace_83ad7c10, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x83ad7c10, x, x29, x30);
}
/* (shape_bake_words_set: pacibsp) */
PATCH_AT(0x83b0e050, word(0xd503237f), before, none, diag_trace_83b0e050, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x83b0e050, x, x29, x30);
}
/* (f_80d465e0, a writer of the player's words: pacibsp) */
PATCH_AT(0x80d465e0, word(0xd503237f), before, none, diag_trace_80d465e0, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x80d465e0, x, x29, x30);
}

/* (f_832c4c40's load of the player object O's +0x31c, which it stores into G+0x29c at 0x832c6e30: ldr x8, [x19] with
   x19 = O + 0x31c; after it. Its slots: x0 = O (x21), x1 = the u64 loaded (x8), x2 = x19) */
PATCH_AT(0x832c4e7c, word(0xf9400268), after, none, diag_trace_832c4e7c, x21, x8, x19, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x21, x8, x19, 0};
    trace_hit(0x832c4e7c, x, x29, x30);
}

/* debug.modelwalk (diagnosis only): at the dump's present (debug.dump, else debug.blockdump, else debug.drawlog), each
   model of the render job lists: R = [[g_84ca9cc0]], R+0x30 the list count, R+0x38 the lists L; L+0x3290 the chain heads,
   L+0x3298 their count (last frame's, job_list_reset copies +0x3288 there); a node: +0 the model, +0x10 the next. Per
   model one line: its name (the string at [[model+0x78]+8]+0x14, or the char* there), +0x2d0 (12 bytes), +0x2fc,
   the byte [[model+0x48]+0x70], the u32 [[model+0x18]+8]; then per shape s (until one is unreadable, at most 64) the
   0x20 bytes at [[model+0x100] + s x 0x70 + 0x38], as floats */
static void walk_name(uint64_t p, char *out, size_t n) {
    out[0] = 0;
    for (int pass = 0; pass < 2; pass++) {
        size_t k = 0;
        char ch;
        while (k + 1 < n && p && sread(p + k, &ch, 1)) {
            if (!ch) break;
            if (ch < 0x20 || ch > 0x7e) { k = 0; break; }
            out[k++] = ch;
        }
        out[k] = 0;
        if (k >= 3) return;
        p = rd(p, 8);   /* (else the char* there) */
        if (p == ~0ull) break;
    }
    snprintf(out, n, "?");
}
static void walk_model(uint64_t m, int list, int head, int depth) {
    const uint64_t a = rd(m + 0x78, 8), b = a == ~0ull ? ~0ull : rd(a + 8, 8);
    char name[96];
    if (b == ~0ull) snprintf(name, sizeof name, "?");
    else walk_name(b + 0x14, name, sizeof name);
    const uint64_t u = rd(m + 0x48, 8);
    uint8_t b70 = 0;
    const uint64_t byte70 = u != ~0ull && sread(u + 0x70, &b70, 1) ? b70 : ~0ull;
    const uint64_t it = rd(m + 0x18, 8), seed = it == ~0ull ? ~0ull : rd(it + 8, 4);
    float t[3] = {0, 0, 0};
    for (int i = 0; i < 3; i++) {
        const uint64_t w = rd(m + 0x2d0 + 4 * i, 4);
        const uint32_t v = (uint32_t)w;
        if (w != ~0ull) memcpy(&t[i], &v, 4);
    }
    hos_log("modelwalk: list %d head %d node %d model %#llx %s: +0x2d0 %g %g %g +0x2fc %#llx [[+0x48]+0x70] %#llx [[+0x18]+8] %#llx",
            list, head, depth, (unsigned long long)m, name, t[0], t[1], t[2], (unsigned long long)rd(m + 0x2fc, 4),
            (unsigned long long)byte70, (unsigned long long)seed);
    const uint64_t shapes = rd(m + 0x100, 8);
    for (int s = 0; s < 64 && shapes != ~0ull; s++) {
        const uint64_t p = rd(shapes + (uint64_t)s * 0x70 + 0x38, 8);
        float f[8];
        if (p == ~0ull || !sread(p, f, sizeof f)) break;
        hos_log("modelwalk:   model %#llx shape %d at %#llx: %g %g %g %g | %g %g %g %g", (unsigned long long)m, s, (unsigned long long)p,
                f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]);
    }
}
void diag_walk_frame(void) {
    static long long at = -2;
    if (at == -2) {
        const char *p = setting_str(SET_DBG_DUMP);
        if (!p || !*p) p = setting_str(SET_DBG_BLOCKDUMP);
        if (!p || !*p) p = setting_str(SET_DBG_DRAWLOG);
        at = setting_bool(SET_DBG_MODELWALK) && p && *p ? atoll(p) : -1;
    }
    if (at < 0 || hos_present_count != at) return;
    const uint64_t r0 = rd(hos_img_addr(0x84ca9cc0), 8), R = r0 == ~0ull ? ~0ull : rd(r0, 8);   /* (the slot holds the variable's address) */
    const uint64_t n = R == ~0ull ? 0 : rd(R + 0x30, 4), lists = R == ~0ull ? ~0ull : rd(R + 0x38, 8);
    int models = 0;   /* (at most 20000 logged) */
    hos_log("modelwalk: R %#llx lists %llu at %#llx", (unsigned long long)R, (unsigned long long)n, (unsigned long long)lists);
    for (uint64_t l = 0; l < n && l < 16 && lists != ~0ull; l++) {
        const uint64_t L = rd(lists + 8 * l, 8);
        if (L == ~0ull) continue;
        const uint64_t heads = L + 0x3290, nh = rd(L + 0x3298, 4);
        const uint64_t harr = rd(heads, 8);
        hos_log("modelwalk: list %llu L %#llx heads %#llx count %llu", (unsigned long long)l, (unsigned long long)L,
                (unsigned long long)harr, (unsigned long long)nh);
        for (uint64_t h = 0; h < nh && h < 4096 && harr != ~0ull; h++) {
            uint64_t node = rd(harr + 8 * h, 8);
            for (int d = 0; node && node != ~0ull && d < 100000 && models < 20000; d++, models++) {
                const uint64_t m = rd(node, 8);
                if (m != ~0ull && m) walk_model(m, (int)l, (int)h, d);
                node = rd(node + 0x10, 8);
            }
        }
    }
    hos_log("modelwalk: done");
}
