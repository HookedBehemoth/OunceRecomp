/* debug.trace=<pc>[:<item>;...],... (diagnosis only, either back end): each entry of a traced guest function logged as
   "trace: <pc> #<n> <items> lr <x30> < <frame 1> < ... (6 frames through x29) on <thread> at present <p>".

   The binary is lifted ahead of time, so a pc is traceable only where a site below hooks it (PATCH_AT before its first
   instruction, passing x0..x3, x29 and x30); a pc in the setting with no site stops the run at the first present. An
   item is a register (x0..x3: 64 bits, w0..w3: 32), or [xN+hex] / [xN-hex] (the u32 there), or [xN+hex]q (the u64).
   Without items: x0..x3. Each site logs its first 4096 entries. To trace another function, add a site (one PATCH_AT_SITE
   line with its first word) and rebuild the game. */
#include "hos.h"
#include "renderer.h"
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
    static const uint64_t sites[] = {0x83ad7c10, 0x83b0e050, 0x80623ba0, 0x806234f8, 0x80d465e0, 0x832c4e7c, 0x82e7b430, 0x83b0dcd0, 0x83ad7b60, 0x80435bc0, 0x8029fef0, 0x80265760,
                                    0x8027abf8, 0x8027ac9c, 0x8027aed4, 0x8007de00, 0x8006ec60};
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
/* (f_80622b80 after its actor_condition_can_start call: x0 the result) */
PATCH_AT(0x806234f8, word(0x36000480), before, none, diag_trace_806234f8, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x806234f8, x, x29, x30);
}
/* (actor_condition_can_start: pacibsp; x1 the condition type) */
PATCH_AT(0x80623ba0, word(0xd503237f), before, none, diag_trace_80623ba0, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x80623ba0, x, x29, x30);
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
    texwatch_root_set("player", x21);   /* ($player in debug.guestlog / debug.watch) */
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x21, x8, x19, 0};
    trace_hit(0x832c4e7c, x, x29, x30);
}
/* (bake_unit_words_update, f_83b0dcd0: pacibsp; bake_data_record_ref: ldr x8, [x0, #0x58]) */
PATCH_AT(0x82e7b430, word(0xd503237f), before, none, diag_trace_82e7b430, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x82e7b430, x, x29, x30);
}
PATCH_AT(0x83b0dcd0, word(0xd503237f), before, none, diag_trace_83b0dcd0, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x83b0dcd0, x, x29, x30);
}
static void bake_ref_log(const char *what, uint64_t base_obj, uint64_t base, uint64_t me, uint64_t x29, uint64_t x30);
static int modelwalk_on(void);
/* (bake_data_record_ref: x0 the DataElement, x2 the ModelElement; with debug.modelwalk also logs DE+0x14 (bake_ref_log)) */
PATCH_AT(0x83ad7b60, word(0xf9402c08), before, none, diag_trace_83ad7b60, x0, x1, x2, x3, x29, x30) {
    if (modelwalk_on()) bake_ref_log("datarecordref DE", x0, x0 + 0x14, x2, x29, x30);
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x83ad7b60, x, x29, x30);
}

static long long diag_dump_present(void);
/* (injection.md "Unknowns": f_8029fef0, the instanced shape item's draw (x0, w4 the count), and draw_set_render_targets
   (x0 the render buffer): pacibsp; only from debug.dump's present on, for six presents) */
static int trace_dump_window(void) {
    const long long d = diag_dump_present();
    return d >= 0 && hos_present_count >= d && hos_present_count < d + 6;
}
PATCH_AT(0x8029fef0, word(0xd503237f), before, none, diag_trace_8029fef0, x0, x1, x2, x3, x4, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE) || !trace_dump_window()) return;
    const uint64_t x[4] = {x0, x4, x2, x3};   /* (x1 slot: w4, the count; trace items name it x1 / w1) */
    trace_hit(0x8029fef0, x, x29, x30);
}
PATCH_AT(0x80265760, word(0xd503237f), before, none, diag_trace_80265760, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE) || !trace_dump_window()) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x80265760, x, x29, x30);
}

/* debug.modelwalk (diagnosis only): at the dump's present (debug.dump, else debug.blockdump, else debug.drawlog), each
   model of the render job lists: R = [[g_84ca9cc0]], R+0x30 the list count, R+0x38 the lists L; L+0x3290 the chain heads,
   L+0x3298 their count (last frame's, job_list_reset copies +0x3288 there); a node: +0 the model, +0x10 the next. Per
   model one line: its name (the string at [[model+0x78]+8]+0x14, or the char* there), +0x2d0 (12 bytes), +0x2fc,
   the byte [[model+0x48]+0x70], the u32 [[model+0x18]+8]; then per shape s (until one is unreadable, at most 64) the
   0x20 bytes at [[model+0x100] + s x 0x70 + 0x38], as floats */
static float rf(uint64_t a);
static void log_floats(const char *what, uint64_t a, int n) {
    char line[512];
    int k = snprintf(line, sizeof line, "modelwalk:     %s at %#llx:", what, (unsigned long long)a);
    for (int i = 0; i < n && k < (int)sizeof line - 24; i++) k += snprintf(line + k, sizeof line - k, " %g", rf(a + 4 * (uint64_t)i));
    hos_log("%s", line);
}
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
/* (the original guest address of a host pointer into the relocated static image) */
static uint64_t guest_of(uint64_t v) {
    const uint64_t lo = hos_img_addr(hos_image_base), hi = hos_img_addr(hos_image_end);
    return v != ~0ull && v >= lo && v < hi ? v - lo + hos_image_base : v;   /* (else as is: a guest or heap address) */
}
/* (the model's shape items and their cull bounds (shadows.md "Recipe: the per-cascade CPU cull"), once per model:
   item = [[model+0x158] + 8 x h[[model+0x30] + 2k]] for k < h[model+0x24] (0x800a033c..0x800a0360); per item h+0x18, h+0x1a, [item]'s vfuncs +0x30 / +0x38 / +0x40, byte [[item+0x68]+8]+0x5b; the entry
   [model+0x100] + h18 x 0x70: S = [entry], rec [entry+0x38] (+0, +4, +8, +0x10), the part boxes [entry+0x40], n =
   h[[S+0x18]+0x34], S's local sphere S+0x40, h[S+0x54]; the model's matrix buffer [[model+0xf8]+0x20] and its first
   two matrices' translations (+0x30)) */
static void walk_items(uint64_t m, const char *name) {
    static uint64_t seen[4096];
    static int nseen, lines;
    for (int i = 0; i < nseen; i++)
        if (seen[i] == m) return;
    if (nseen < 4096) seen[nseen++] = m;
    if (lines > 40000) return;
    const uint64_t f8 = rd(m + 0xf8, 8), mb = f8 == ~0ull ? ~0ull : rd(f8 + 0x20, 8);
    const uint64_t ni = rd(m + 0x24, 2) & 0xffff, base = rd(m + 0x158, 8), h12 = rd(m + 0x12, 2) & 0xffff;
    hos_log("modelwalk: items model %#llx %s: h12 %#llx [m+0x60]%s count %llu base %#llx; mb %#llx t0 %g %g %g t1 %g %g %g",
            (unsigned long long)m, name, (unsigned long long)h12, rd(m + 0x60, 8) == m + 0x68 ? " = m+0x68" : " own",
            (unsigned long long)ni, (unsigned long long)base, (unsigned long long)mb, mb == ~0ull ? 0.f : rf(mb + 0x30),
            mb == ~0ull ? 0.f : rf(mb + 0x34), mb == ~0ull ? 0.f : rf(mb + 0x38), mb == ~0ull ? 0.f : rf(mb + 0x70),
            mb == ~0ull ? 0.f : rf(mb + 0x74), mb == ~0ull ? 0.f : rf(mb + 0x78));
    lines++;
    const uint64_t shapes = rd(m + 0x100, 8);
    for (uint64_t k = 0; k < ni && k < 64 && base != ~0ull; k++, lines++) {
        const uint64_t ia = rd(m + 0x30, 8), idx = ia == ~0ull ? ~0ull : rd(ia + 2 * k, 2) & 0xffff;
        const uint64_t item = idx == ~0ull ? ~0ull : rd(base + 8 * idx, 8);
        if (item == ~0ull || !item) continue;
        const uint64_t vt = rd(item, 8), h18 = rd(item + 0x18, 2) & 0xffff, h1a = rd(item + 0x1a, 2) & 0xffff;
        const uint64_t i68 = rd(item + 0x68, 8), i68_8 = i68 == ~0ull ? ~0ull : rd(i68 + 8, 8);
        uint8_t b5b = 0xff;
        if (i68_8 != ~0ull) sread(i68_8 + 0x5b, &b5b, 1);
        const uint64_t entry = shapes == ~0ull ? ~0ull : shapes + h18 * 0x70;
        const uint64_t S = entry == ~0ull ? ~0ull : rd(entry, 8), rec = entry == ~0ull ? ~0ull : rd(entry + 0x38, 8),
                       e40 = entry == ~0ull ? ~0ull : rd(entry + 0x40, 8);
        const uint64_t s18 = S == ~0ull ? ~0ull : rd(S + 0x18, 8), n = s18 == ~0ull ? ~0ull : rd(s18 + 0x34, 2) & 0xffff;
        hos_log("modelwalk:   item model %#llx k %llu idx %llu %#llx +8 %s h18 %llu h1a %llu vt %#llx v30 %#llx v38 %#llx v40 %#llx 5b %u | rec %g %g %g r %g | "
                "S %#llx local %g %g %g r %g h54 %llu | parts %llu e40 %#llx | v30 %s v38 %s", (unsigned long long)m, (unsigned long long)k,
                (unsigned long long)idx, (unsigned long long)item, rd(item + 8, 8) == m ? "= model" : "!= model", (unsigned long long)h18, (unsigned long long)h1a,
                (unsigned long long)guest_of(vt), (unsigned long long)guest_of(vt == ~0ull ? ~0ull : rd(vt + 0x30, 8)),
                (unsigned long long)guest_of(vt == ~0ull ? ~0ull : rd(vt + 0x38, 8)), (unsigned long long)guest_of(vt == ~0ull ? ~0ull : rd(vt + 0x40, 8)),
                b5b, rec == ~0ull ? 0.f : rf(rec), rec == ~0ull ? 0.f : rf(rec + 4), rec == ~0ull ? 0.f : rf(rec + 8),
                rec == ~0ull ? 0.f : rf(rec + 0x10), (unsigned long long)S, S == ~0ull ? 0.f : rf(S + 0x40), S == ~0ull ? 0.f : rf(S + 0x44),
                S == ~0ull ? 0.f : rf(S + 0x48), S == ~0ull ? 0.f : rf(S + 0x4c), (unsigned long long)(S == ~0ull ? ~0ull : rd(S + 0x54, 2) & 0xffff),
                (unsigned long long)n, (unsigned long long)e40,
                vt != ~0ull && rd(vt + 0x30, 8) == IMG64(0x84cb5d60) ? "= [g_84cb5d60]" : "other",
                vt != ~0ull && rd(vt + 0x38, 8) == IMG64(0x84c29760 + 0x38) ? "= vtable 0x84c29760's" : "other");
        for (int b = 0; b < 2 && e40 != ~0ull && e40; b++) {
            float f[8];
            if (!sread(e40 + 0x20 * (uint64_t)b, f, sizeof f)) break;
            hos_log("modelwalk:     box model %#llx k %llu %d: %g %g %g %g | %g %g %g %g", (unsigned long long)m, (unsigned long long)k, b, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]);
            lines++;
        }
    }
}
/* (a model modelwalk cannot name: [model+0x78] and [[model+0x78]+8] (its first bytes, the strings near), and per shape
   entry ([model+0x100] + s x 0x70) S = [entry]: its first 4 bytes, the string [S+8]+2 (a bfres FSHP's name), and the
   string at the vertex buffer [[S+0x10]+8]+2; once per model) */
static void walk_unnamed(uint64_t m) {
    static uint64_t seen[4096];
    static int nseen;
    for (int i = 0; i < nseen; i++)
        if (seen[i] == m) return;
    if (nseen < 4096) seen[nseen++] = m;
    const uint64_t a = rd(m + 0x78, 8), b = a == ~0ull ? ~0ull : rd(a + 8, 8);
    char nb[96], nb14[96], na[96];
    walk_name(b, nb, sizeof nb), walk_name(b == ~0ull ? 0 : b + 0x14, nb14, sizeof nb14), walk_name(a, na, sizeof na);
    hos_log("modelwalk: unnamed model %#llx: [m+0x78] %#llx (%s) [[m+0x78]+8] %#llx q %#llx %#llx %#llx %#llx (%s | +0x14 %s); +0x38 %#llx +0x18 %#llx",
            (unsigned long long)m, (unsigned long long)a, na, (unsigned long long)b, (unsigned long long)(b == ~0ull ? 0 : rd(b, 8)),
            (unsigned long long)(b == ~0ull ? 0 : rd(b + 8, 8)), (unsigned long long)(b == ~0ull ? 0 : rd(b + 0x10, 8)),
            (unsigned long long)(b == ~0ull ? 0 : rd(b + 0x18, 8)), nb, nb14, (unsigned long long)rd(m + 0x38, 8), (unsigned long long)rd(m + 0x18, 8));
    const uint64_t shapes = rd(m + 0x100, 8);
    for (int s = 0; s < 64 && shapes != ~0ull && shapes; s++) {
        const uint64_t S = rd(shapes + (uint64_t)s * 0x70, 8);
        if (S == ~0ull || !S) break;
        char magic[5] = {0}, sn[96], vn[96];
        sread(S, magic, 4);
        for (int i = 0; i < 4; i++) if (magic[i] < 0x20 || magic[i] > 0x7e) magic[i] = '.';
        const uint64_t s8 = rd(S + 8, 8), s10 = rd(S + 0x10, 8);
        walk_name(s8 == ~0ull ? 0 : s8 + 2, sn, sizeof sn);
        const uint64_t v8 = s10 == ~0ull ? ~0ull : rd(s10 + 8, 8);
        walk_name(v8 == ~0ull ? 0 : v8 + 2, vn, sizeof vn);
        hos_log("modelwalk:   unnamed model %#llx shape %d S %#llx magic %s name %s | [S+0x10] %#llx (%s) q18 %#llx h54 %llu local %g %g %g r %g",
                (unsigned long long)m, s, (unsigned long long)S, magic, sn, (unsigned long long)s10, vn, (unsigned long long)rd(S + 0x18, 8),
                (unsigned long long)(rd(S + 0x54, 2) & 0xffff), rf(S + 0x40), rf(S + 0x44), rf(S + 0x48), rf(S + 0x4c));
    }
}
/* ---- the per-view instance cull's state (debug.modelwalk, at debug.dump's present; shadows.md "Recipe: the per-view
   instance cull"): raw dumps under the run folder's cullwalk/, each named in a "cullwalk: file" log line ---- */
#ifdef _WIN32
#include <direct.h>
static void cw_mkdir(void) { _mkdir("cullwalk"); }
#else
#include <sys/stat.h>
static void cw_mkdir(void) { mkdir("cullwalk", 0755); }
#endif
/* (n bytes at a into cullwalk/<name>; unreadable 4 KiB pieces are written as zeros and counted) */
static void cw_dump(const char *name, uint64_t a, uint64_t n) {
    if (n > (64ull << 20)) {
        hos_log("cullwalk: file %s: %#llx bytes at %#llx not written (over 64 MiB)", name, (unsigned long long)n, (unsigned long long)a);
        return;
    }
    cw_mkdir();
    char path[160];
    snprintf(path, sizeof path, "cullwalk/%s", name);
    FILE *f = fopen(path, "wb");
    if (!f) {
        hos_log("cullwalk: file %s: cannot create", path);
        return;
    }
    static uint8_t buf[4096];
    uint64_t bad = 0;
    for (uint64_t o = 0; o < n; o += sizeof buf) {
        const size_t k = (size_t)(n - o < sizeof buf ? n - o : sizeof buf);
        if (!sread(a + o, buf, k)) memset(buf, 0, k), bad += k;
        fwrite(buf, 1, k, f);
    }
    fclose(f);
    hos_log("cullwalk: file %s = %#llx bytes at %#llx, %llu unreadable", path, (unsigned long long)n, (unsigned long long)a, (unsigned long long)bad);
}
/* (the view count: w3 of cull_cpu_shapes's calls at debug.dump's present, the largest seen) */
static uint32_t cw_views;
/* (per instanced model X once: w[X+0x30] the view count; per view i the record [X+0x38] + 0x10 i (16 bytes, raw) and its
   count w +0; per instance I: w I+0x6c and per view i the record [I+8] + 0x40 i: w +8, f +0xc, f +0x10, b +0x14, b +0x15.
   Lines go to cullwalk/instances.tsv) */
static float rf(uint64_t a);
static void cw_instances(uint64_t m, const char *name, uint64_t X) {
    static uint64_t seen[8192];
    static int nseen;
    for (int i = 0; i < nseen; i++)
        if (seen[i] == X) return;
    if (nseen < 8192) seen[nseen++] = X;
    static FILE *f;
    if (!f) {
        cw_mkdir();
        f = fopen("cullwalk/instances.tsv", "w");
        if (!f) return;
        fprintf(f, "kind\tmodel\tname\tX\tvalues\n");
        hos_log("cullwalk: file cullwalk/instances.tsv (per instanced model: views, lists; per instance: +0x6c, the per-view records)");
    }
    const uint64_t nv = rd(X + 0x30, 4) & 0xffffffff, lists = rd(X + 0x38, 8);
    fprintf(f, "model\t%#llx\t%s\t%#llx\tviews %llu lists %#llx\n", (unsigned long long)m, name, (unsigned long long)X,
            (unsigned long long)nv, (unsigned long long)lists);
    for (uint64_t i = 0; i < nv && i < 64 && lists != ~0ull; i++) {
        uint8_t r[16] = {0};
        const int ok = sread(lists + 0x10 * i, r, sizeof r);
        uint32_t cnt;
        uint64_t q8;
        memcpy(&cnt, r, 4), memcpy(&q8, r + 8, 8);
        fprintf(f, "list\t%#llx\t%s\t%#llx\tview %llu%s count %u raw", (unsigned long long)m, name, (unsigned long long)X, (unsigned long long)i,
                ok ? "" : " (unreadable)", cnt);
        for (int b = 0; b < 16; b++) fprintf(f, " %02x", r[b]);
        fprintf(f, "\n");
        /* (the entries: 0x28 bytes each at [list+8] (shadows.md "Instanced models"): w e+0x1c, w e+0x20, b e+0x26, and
           the raw 0x28 bytes) */
        for (uint32_t j = 0; ok && j < cnt && j < 4096 && q8 && q8 != ~0ull; j++) {
            uint8_t e[0x28];
            const int eok = sread(q8 + 0x28ull * j, e, sizeof e);
            uint32_t w1c, w20;
            memcpy(&w1c, e + 0x1c, 4), memcpy(&w20, e + 0x20, 4);
            fprintf(f, "entry\t%#llx\t%s\t%#llx\tview %llu %u%s +0x1c %#x +0x20 %#x +0x26 %u raw", (unsigned long long)m, name,
                    (unsigned long long)X, (unsigned long long)i, j, eok ? "" : " (unreadable)", w1c, w20, e[0x26]);
            for (int b = 0; b < 0x28; b++) fprintf(f, " %02x", e[b]);
            fprintf(f, "\n");
        }
    }
    const uint64_t ni = rd(X + 0x22, 2) & 0xffff, arr = rd(X + 0x10, 8);
    for (uint64_t k = 0; k < ni && k < 4096 && arr != ~0ull; k++) {
        const uint64_t I = rd(arr + 8 * k, 8);
        if (I == ~0ull || !I) continue;
        const uint64_t recs = rd(I + 8, 8);
        fprintf(f, "instance\t%#llx\t%s\t%#llx\t%llu I %#llx +0x6c %#llx [I+8] %#llx", (unsigned long long)m, name, (unsigned long long)X,
                (unsigned long long)k, (unsigned long long)I, (unsigned long long)(rd(I + 0x6c, 4) & 0xffffffff), (unsigned long long)recs);
        for (uint64_t i = 0; i < nv && i < 64 && recs != ~0ull && recs; i++) {
            const uint64_t r = recs + 0x40 * i;
            uint8_t b14 = 0xff, b15 = 0xff;
            sread(r + 0x14, &b14, 1), sread(r + 0x15, &b15, 1);
            fprintf(f, " | v%llu +8 %#llx +0xc %g +0x10 %g +0x14 %u +0x15 %u", (unsigned long long)i, (unsigned long long)(rd(r + 8, 4) & 0xffffffff),
                    rf(r + 0xc), rf(r + 0x10), b14, b15);
        }
        fprintf(f, "\n");
    }
    fflush(f);
}
/* (a DepthBufferEx DBX (re-deep.md request 5): h DBX+0x10, b DBX+0x13 (the current slot), w DBX+0x18 (the frame counter),
   and per result slot k < 2 (the buffer object DBX+0x2bb0 + 0x90 k, its memory [obj+0x18] + w[[[obj+0x10]]+4], as
   report_reader_a 0x80365f00 reads it at 0x80365fb4, 0x80365fec..0x80366004) the stamp w mem+0x1540; raw DBX+0..+0x40 and DBX+0x2cd0..+0x31c0, w DBX+0x37bc
   and +0x37c0 (GW, GH), and [DBX+0x2cd8] for 8 GW GH bytes, into cullwalk/<tag>_dbx_*.bin) */
static void cw_dbx(const char *tag, uint64_t D) {
    const uint64_t gw = rd(D + 0x37bc, 4) & 0xffffffff, gh = rd(D + 0x37c0, 4) & 0xffffffff;
    uint8_t b13 = 0xff;
    sread(D + 0x13, &b13, 1);
    uint64_t stamp[2], mem[2];
    for (int k = 0; k < 2; k++) {
        const uint64_t obj = D + 0x2bb0 + 0x90 * (uint64_t)k, o10 = rd(obj + 0x10, 8), o10p = o10 == ~0ull ? ~0ull : rd(o10, 8),
                       base = rd(obj + 0x18, 8), off = o10p == ~0ull ? ~0ull : rd(o10p + 4, 4) & 0xffffffff;
        mem[k] = base == ~0ull || off == ~0ull ? ~0ull : base + off;
        stamp[k] = mem[k] == ~0ull ? ~0ull : rd(mem[k] + 0x1540, 4) & 0xffffffff;
    }
    hos_log("cullwalk: %s DBX %#llx h+0x10 %#llx b+0x13 %u w+0x18 (counter) %lld; slot 0 mem %#llx stamp %lld; slot 1 mem %#llx stamp %lld; "
            "w+0x37bc %llu w+0x37c0 %llu [DBX+0x2cd8] %#llx", tag, (unsigned long long)D, (unsigned long long)(rd(D + 0x10, 2) & 0xffff), b13,
            (long long)(int32_t)rd(D + 0x18, 4), (unsigned long long)mem[0], (long long)(int32_t)stamp[0], (unsigned long long)mem[1],
            (long long)(int32_t)stamp[1], (unsigned long long)gw, (unsigned long long)gh, (unsigned long long)rd(D + 0x2cd8, 8));
    char name[128];
    snprintf(name, sizeof name, "%s_dbx_0.bin", tag);
    cw_dump(name, D, 0x40);
    snprintf(name, sizeof name, "%s_dbx_2cd0.bin", tag);
    cw_dump(name, D + 0x2cd0, 0x31c0 - 0x2cd0);
    if (gw != 0xffffffffull && gh != 0xffffffffull) {
        snprintf(name, sizeof name, "%s_dbx_grid.bin", tag);
        cw_dump(name, rd(D + 0x2cd8, 8), 8 * gw * gh);
    }
}
/* (an occluder O: O+0..+0x740, the cell array [O+0x668] (8 w[O+0x5c0] w[O+0x5c4] bytes), the pyramid array [O+0x6b8]
   (0xc w[O+0x6b0]), the level table [O+0x6c8] (6 w[O+0x6c0]), into cullwalk/<tag>_occluder*.bin) */
static void cw_occluder(const char *tag, uint64_t O) {
    const uint64_t cx = rd(O + 0x5c0, 4) & 0xffffffff, cy = rd(O + 0x5c4, 4) & 0xffffffff, np = rd(O + 0x6b0, 4) & 0xffffffff,
                   nl = rd(O + 0x6c0, 4) & 0xffffffff;
    hos_log("cullwalk: %s occluder %#llx: w+0 %#llx w+0x5c0 %llu w+0x5c4 %llu [+0x668] %#llx w+0x6b0 %llu [+0x6b8] %#llx w+0x6c0 %llu [+0x6c8] %#llx",
            tag, (unsigned long long)O, (unsigned long long)(rd(O, 4) & 0xffffffff), (unsigned long long)cx, (unsigned long long)cy,
            (unsigned long long)rd(O + 0x668, 8), (unsigned long long)np, (unsigned long long)rd(O + 0x6b8, 8), (unsigned long long)nl,
            (unsigned long long)rd(O + 0x6c8, 8));
    char name[128];
    snprintf(name, sizeof name, "%s_occluder.bin", tag);
    cw_dump(name, O, 0x740);
    if (cx != 0xffffffffull && cy != 0xffffffffull) {
        snprintf(name, sizeof name, "%s_occluder_cells.bin", tag);
        cw_dump(name, rd(O + 0x668, 8), 8 * cx * cy);
    }
    snprintf(name, sizeof name, "%s_occluder_pyramid.bin", tag);
    cw_dump(name, rd(O + 0x6b8, 8), 0xc * np);
    snprintf(name, sizeof name, "%s_occluder_levels.bin", tag);
    cw_dump(name, rd(O + 0x6c8, 8), 6 * nl);
}
/* (per list L, from diag_walk_frame (patches_frame, at the present; not ordered with job_calc_runner): the views
   [L+0x3280] + 0x830 v, v < cw_views: the header words, the view's 0x830 bytes, each distinct camera record ([view+0x18],
   [view+0x20]) 0x270 bytes, the view's DBX ([[L+0x1b70]+0x10] + 0x53d8 v + 0x1c0, cw_dbx) and its occluder O =
   [view+0x818] when non-null (cw_occluder); w L+0x3b14) */
static void cw_views_dump(uint64_t l, uint64_t L) {
    const uint64_t va = rd(L + 0x3280, 8);
    hos_log("cullwalk: list %llu L %#llx [L+0x3270] %#llx [L+0x3280] %#llx views %u (cull_cpu_shapes w3); w L+0x3b14 %#llx at present %lld",
            (unsigned long long)l, (unsigned long long)L, (unsigned long long)rd(L + 0x3270, 8), (unsigned long long)va, cw_views,
            (unsigned long long)(rd(L + 0x3b14, 4) & 0xffffffff), (long long)hos_present_count);
    static uint64_t cams[64];
    static int ncam;
    for (uint64_t v = 0; v < cw_views && v < 64 && va != ~0ull && va; v++) {
        const uint64_t w = va + 0x830 * v;
        uint8_t b[4] = {0xff, 0xff, 0xff, 0xff};
        sread(w, b, 4);
        const uint64_t c18 = rd(w + 0x18, 8), c20 = rd(w + 0x20, 8), O = rd(w + 0x818, 8);
        hos_log("cullwalk: list %llu view %llu at %#llx: h+0 %#x b+1 %u b+2 %u b+3 %u w+0x10 %#llx q+0x18 %#llx q+0x20 %#llx q+0x180 %#llx q+0x818 %#llx",
                (unsigned long long)l, (unsigned long long)v, (unsigned long long)w, (unsigned)(b[0] | b[1] << 8), b[1], b[2], b[3],
                (unsigned long long)(rd(w + 0x10, 4) & 0xffffffff), (unsigned long long)c18, (unsigned long long)c20,
                (unsigned long long)rd(w + 0x180, 8), (unsigned long long)O);
        char name[96], tag[64];
        snprintf(name, sizeof name, "list%llu_view%llu.bin", (unsigned long long)l, (unsigned long long)v);
        cw_dump(name, w, 0x830);
        snprintf(tag, sizeof tag, "walk_list%llu_view%llu", (unsigned long long)l, (unsigned long long)v);
        const uint64_t b70 = rd(L + 0x1b70, 8), b10 = b70 == ~0ull ? ~0ull : rd(b70 + 0x10, 8);
        if (b10 != ~0ull && b10) cw_dbx(tag, b10 + 0x53d8 * v + 0x1c0);
        else hos_log("cullwalk: list %llu view %llu: [L+0x1b70] %#llx, no DBX", (unsigned long long)l, (unsigned long long)v, (unsigned long long)b70);
        for (int c = 0; c < 2; c++) {
            const uint64_t cr = c ? c20 : c18;
            if (cr == ~0ull || !cr) continue;
            int known = 0;
            for (int i = 0; i < ncam; i++) known |= cams[i] == cr;
            if (known || ncam >= 64) continue;
            cams[ncam++] = cr;
            snprintf(name, sizeof name, "camera_%llx.bin", (unsigned long long)cr);
            cw_dump(name, cr, 0x270);
        }
        if (O != ~0ull && O) cw_occluder(tag, O);
    }
}

/* (foliage.md "Recipe: the spruce trees' crowns (model LOD)", its run request: for the three tree models and
   Land_Kokiri_OuterTree_A_01, once per model and node: b[m+0x17] (the LOD count), [m+0x88] (the owner) and its vtable
   with vfuncs 0 / 1, the 0x50 bytes at [m+0x40] (view 0's LOD table T), and when the owner is read as the scene S its
   w +0xe20, w +0xe30, b +0xe36 and f +0xd84..+0xd90; Q read as [[m+0x78]+0x18] (I: the model taken as the unit U)
   +0x38..+0x48 and +0x84..+0x8b; the job node's h +0xe and its bits 6..9 (node 0: not from a job list)) */
static void walk_lod(uint64_t m, const char *name, uint64_t node) {
    static const char *const want[] = {"Land_HrlField_Tree_A_01", "Obj_Tree_A_01", "Land_LakeHrl_Tree_B_02", "Land_Kokiri_OuterTree_A_01"};
    int hit = 0;
    for (size_t i = 0; i < sizeof want / sizeof *want; i++) hit |= !strcmp(name, want[i]);
    if (!hit) return;
    static uint64_t seen[512][2];
    static int nseen;
    for (int i = 0; i < nseen; i++)
        if (seen[i][0] == m && seen[i][1] == node) return;
    if (nseen < 512) seen[nseen][0] = m, seen[nseen][1] = node, nseen++;
    uint8_t n17 = 0xff;
    sread(m + 0x17, &n17, 1);
    const uint64_t own = rd(m + 0x88, 8), vt = own == ~0ull || !own ? ~0ull : rd(own, 8);
    const uint64_t v0 = vt == ~0ull ? ~0ull : guest_of(rd(vt, 8)), v1 = vt == ~0ull ? ~0ull : guest_of(rd(vt + 8, 8));
    const uint64_t nh = node ? rd(node + 0xe, 2) & 0xffff : ~0ull;
    hos_log("lodwalk: model %#llx %s node %#llx: b[m+0x17] %u [m+0x88] %#llx vtable %#llx (%s) vfunc0 %#llx vfunc1 %#llx; node h+0xe %#llx bits 6..9 %llu",
            (unsigned long long)m, name, (unsigned long long)node, n17, (unsigned long long)own, (unsigned long long)guest_of(vt),
            vt != ~0ull && (guest_of(vt) == 0x84caa3e0) ? "g_84caa3e0" : "other", (unsigned long long)v0, (unsigned long long)v1,
            (unsigned long long)nh, nh == ~0ull ? ~0ull : (unsigned long long)(nh >> 6 & 0xf));
    const uint64_t T = rd(m + 0x40, 8);
    if (T != ~0ull && T) log_floats("lodwalk T = [m+0x40]", T, 0x50 / 4);
    // (the exact bits of the floats the instance LOD choice reads: T+0, T+8; the owner's +0xd84..+0xd90; Q+0x40..+0x48)
    if (T != ~0ull && T) {
        const uint64_t a78b = rd(m + 0x78, 8), Qb = a78b == ~0ull ? ~0ull : rd(a78b + 0x18, 8);
        const int ok_own = own != ~0ull && own, ok_q = Qb != ~0ull && Qb;
        hos_log("lodwalk:   bits T+0 %08llx T+8 %08llx S+0xd84 %08llx %08llx %08llx %08llx Q+0x40 %08llx %08llx %08llx",
                (unsigned long long)(rd(T, 4) & 0xffffffff), (unsigned long long)(rd(T + 8, 4) & 0xffffffff),
                ok_own ? (unsigned long long)(rd(own + 0xd84, 4) & 0xffffffff) : ~0ull, ok_own ? (unsigned long long)(rd(own + 0xd88, 4) & 0xffffffff) : ~0ull,
                ok_own ? (unsigned long long)(rd(own + 0xd8c, 4) & 0xffffffff) : ~0ull, ok_own ? (unsigned long long)(rd(own + 0xd90, 4) & 0xffffffff) : ~0ull,
                ok_q ? (unsigned long long)(rd(Qb + 0x40, 4) & 0xffffffff) : ~0ull, ok_q ? (unsigned long long)(rd(Qb + 0x44, 4) & 0xffffffff) : ~0ull,
                ok_q ? (unsigned long long)(rd(Qb + 0x48, 4) & 0xffffffff) : ~0ull);
    }
    if (own != ~0ull && own) {
        uint8_t e36 = 0xff;
        sread(own + 0xe36, &e36, 1);
        hos_log("lodwalk:   owner as S: w+0xe20 %#llx w+0xe30 %#llx b+0xe36 %#x f+0xd84 %g +0xd88 %g +0xd8c %g +0xd90 %g",
                (unsigned long long)(rd(own + 0xe20, 4) & 0xffffffff), (unsigned long long)(rd(own + 0xe30, 4) & 0xffffffff), e36,
                rf(own + 0xd84), rf(own + 0xd88), rf(own + 0xd8c), rf(own + 0xd90));
    }
    const uint64_t a78 = rd(m + 0x78, 8), Q = a78 == ~0ull ? ~0ull : rd(a78 + 0x18, 8);
    if (Q != ~0ull && Q) {
        uint8_t q[0x10] = {0};
        sread(Q + 0x84, q, 8);
        hos_log("lodwalk:   Q [[m+0x78]+0x18] %#llx: +0x38 %#llx +0x3c %#llx +0x40 %g +0x44 %g +0x48 %g; +0x84 %d +0x88 %#x +0x87 %u +0x8b %u",
                (unsigned long long)Q, (unsigned long long)(rd(Q + 0x38, 4) & 0xffffffff), (unsigned long long)(rd(Q + 0x3c, 4) & 0xffffffff),
                rf(Q + 0x40), rf(Q + 0x44), rf(Q + 0x48), (int)(int32_t)(q[0] | q[1] << 8 | q[2] << 16 | (uint32_t)q[3] << 24),
                (unsigned)(q[4] | q[5] << 8 | q[6] << 16 | (uint32_t)q[7] << 24), q[3], q[7]);
    }
}
static void walk_model(uint64_t m, int list, int head, int depth, uint64_t node) {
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
    if (!strcmp(name, "?") || !strcmp(name, "shape")) walk_unnamed(m);
    walk_lod(m, name, node);
    walk_items(m, name);
    if (u != ~0ull && u) cw_instances(m, name, u);
    if (u != ~0ull && u) {   /* (an instanced model: X = [model+0x48], its instances [[X+0x10] + 8i] (h[X+0x22] of them), X+0x8c the
                                AABB of their spheres; per instance I: I+0x86, the translation I+0x3c / +0x4c / +0x5c, [I+0x28]'s sphere) */
        const uint64_t ni = rd(u + 0x22, 2) & 0xffff, arr = rd(u + 0x10, 8);
        hos_log("modelwalk:   model %#llx X %#llx instances %llu at %#llx; X+0x8c %g %g %g %g %g %g", (unsigned long long)m,
                (unsigned long long)u, (unsigned long long)ni, (unsigned long long)arr, rf(u + 0x8c), rf(u + 0x90), rf(u + 0x94),
                rf(u + 0x98), rf(u + 0x9c), rf(u + 0xa0));
        for (uint64_t i = 0; i < ni && i < 512 && arr != ~0ull; i++) {
            const uint64_t I = rd(arr + 8 * i, 8);
            if (I == ~0ull || !I) continue;
            const uint64_t sp = rd(I + 0x28, 8);
            hos_log("modelwalk:     instance %llu I %#llx +0x86 %#llx t %g %g %g sphere %g %g %g %g", (unsigned long long)i,
                    (unsigned long long)I, (unsigned long long)(rd(I + 0x86, 2) & 0xffff), rf(I + 0x3c), rf(I + 0x4c), rf(I + 0x5c),
                    sp == ~0ull ? 0.f : rf(sp), sp == ~0ull ? 0.f : rf(sp + 4), sp == ~0ull ? 0.f : rf(sp + 8), sp == ~0ull ? 0.f : rf(sp + 12));
        }
    }
    {   /* (cull_cpu_shapes takes the 16 bytes at [model+0x60] as the sphere when it is not model+0x68) */
        const uint64_t q = rd(m + 0x60, 8);
        float f[4] = {0, 0, 0, 0};
        const int ok = q != ~0ull && sread(q, f, sizeof f);
        hos_log("modelwalk:   model %#llx +0x60 %#llx%s: %g %g %g %g", (unsigned long long)m, (unsigned long long)q,
                q == m + 0x68 ? " (= +0x68)" : "", ok ? f[0] : 0.f, ok ? f[1] : 0.f, ok ? f[2] : 0.f, ok ? f[3] : 0.f);
    }
    const uint64_t shapes = rd(m + 0x100, 8);
    for (int s = 0; s < 64 && shapes != ~0ull; s++) {
        const uint64_t p = rd(shapes + (uint64_t)s * 0x70 + 0x38, 8);
        float f[8];
        if (p == ~0ull || !sread(p, f, sizeof f)) break;
        hos_log("modelwalk:   model %#llx shape %d at %#llx: %g %g %g %g | %g %g %g %g", (unsigned long long)m, s, (unsigned long long)p,
                f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]);
    }
}
/* (draw_deformable_model 0x80435bc0, the drawable vtable 0x84bfbd20's +0x30, called by draw_shape 0x8008fa48 with x0 the
   drawable [item+0x88]+8, x1 draw_shape's x1, x2 a frame whose +8 is the shape item. Traced at debug.dump's present only;
   with debug.modelwalk, each model ([item+8]) once: its name, the 0xc-byte entries at [[model+0x38]+0x10] (bytes +4, +5;
   h[[model+0x38]+0x1c] of them) and the 0x14-byte entries at [[model+0x38]+8] (u32 +4 and +0x10), and the item's
   h[item+0x18] shape record [[model+0x100] + h x 0x70 + 0x38]) */
static void terrain_entries_add(uint64_t m, uint64_t shapes);
static long long diag_dump_present(void) {
    static long long at = -2;
    if (at == -2) {
        const char *p = setting_str(SET_DBG_DUMP);
        if (!p || !*p) p = setting_str(SET_DBG_BLOCKDUMP);
        if (!p || !*p) p = setting_str(SET_DBG_DRAWLOG);
        at = p && *p ? atoll(p) : -1;
    }
    return at;
}
PATCH_AT(0x80435bc0, word(0xd503237f), before, none, diag_trace_80435bc0, x0, x1, x2, x3, x29, x30) {
    if (setting_bool(SET_DBG_MODELWALK)) {   /* (the deformable models' shape entries, for diag_terrain_sphere: in HF only the terrain) */
        const uint64_t it0 = rd(x2 + 8, 8), m0 = it0 == ~0ull ? ~0ull : rd(it0 + 8, 8), sh0 = m0 == ~0ull || !m0 ? ~0ull : rd(m0 + 0x100, 8);
        if (sh0 != ~0ull && sh0) terrain_entries_add(m0, sh0);
    }
    if (diag_dump_present() < 0 || hos_present_count != diag_dump_present()) return;
    if (*setting_str(SET_DBG_TRACE)) {
        const uint64_t x[4] = {x0, x1, x2, x3};
        trace_hit(0x80435bc0, x, x29, x30);
    }
    if (!setting_bool(SET_DBG_MODELWALK)) return;
    static uint64_t seen[256];
    static int nseen;
    const uint64_t item = rd(x2 + 8, 8), m = item == ~0ull ? ~0ull : rd(item + 8, 8);
    if (m == ~0ull || !m) return;
    const uint64_t h = rd(item + 0x18, 2) & 0xffff, shapes = rd(m + 0x100, 8);
    const uint64_t rec = shapes == ~0ull ? ~0ull : rd(shapes + h * 0x70 + 0x38, 8);
    hos_log("modelwalk: deformable item %#llx model %#llx shape %llu rec %#llx: %g %g %g | %g", (unsigned long long)item,
            (unsigned long long)m, (unsigned long long)h, (unsigned long long)rec, rec == ~0ull ? 0.f : rf(rec),
            rec == ~0ull ? 0.f : rf(rec + 4), rec == ~0ull ? 0.f : rf(rec + 8), rec == ~0ull ? 0.f : rf(rec + 0x10));
    for (int i = 0; i < nseen; i++)
        if (seen[i] == m) return;
    if (nseen < 256) seen[nseen++] = m;
    const uint64_t a = rd(m + 0x78, 8), b = a == ~0ull ? ~0ull : rd(a + 8, 8);
    char name[96];
    if (b == ~0ull) snprintf(name, sizeof name, "?");
    else walk_name(b + 0x14, name, sizeof name);
    const uint64_t t = rd(m + 0x38, 8);
    const uint64_t nm = t == ~0ull ? 0 : rd(t + 0x1c, 2) & 0xffff, e = t == ~0ull ? ~0ull : rd(t + 0x10, 8),
                   w = t == ~0ull ? ~0ull : rd(t + 8, 8);
    hos_log("modelwalk: deformable model %#llx %s: [model+0x38] %#llx materials %llu", (unsigned long long)m, name,
            (unsigned long long)t, (unsigned long long)nm);
    walk_items(m, name);
    for (uint64_t i = 0; i < nm && i < 64; i++) {
        uint8_t eb[0xc] = {0}, wb[0x14] = {0};
        const int eok = e != ~0ull && sread(e + 0xc * i, eb, sizeof eb), wok = w != ~0ull && sread(w + 0x14 * i, wb, sizeof wb);
        uint32_t w4 = 0, w10 = 0;
        memcpy(&w4, wb + 4, 4), memcpy(&w10, wb + 0x10, 4);
        hos_log("modelwalk:   material %llu: +0x10 entry%s +4 %#x +5 %#x; +8 entry%s +4 %#x +0x10 %#x", (unsigned long long)i,
                eok ? "" : " (unread)", eb[4], eb[5], wok ? "" : " (unread)", w4, w10);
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
                if (m != ~0ull && m) walk_model(m, (int)l, (int)h, d, node);
                node = rd(node + 0x10, 8);
            }
        }
    }
    /* (per list L: the culling view V = [L+0x3270]; the population: groups [L+0x3258] (L+0x3250 of them, pointers), each
       with g+0x240 / +0x241 and chains [g+0x28][i] (g+0x20 of them) through node+8, node+0 the model; the projection
       items [L+0x19c0] + i x 0x5d8 ([L+0x19b8] of them) and the scene's f32 L+0xd10, [L+0xd18], [[L+0xae8]+0x1f58]) */
    for (uint64_t l = 0; l < n && l < 16 && lists != ~0ull; l++) {
        const uint64_t L = rd(lists + 8 * l, 8);
        if (L == ~0ull) continue;
        cw_views_dump(l, L);
        const uint64_t V = rd(L + 0x3270, 8);
        uint8_t v39 = 0xff;
        if (V != ~0ull) sread(V + 0x3b39, &v39, 1);
        hos_log("modelwalk: list %llu V [L+0x3270] %#llx V+0x3b2c %#llx V+0x3b39 %u", (unsigned long long)l, (unsigned long long)V,
                (unsigned long long)(V == ~0ull ? ~0ull : rd(V + 0x3b2c, 4)), v39);
        const uint64_t ng = rd(L + 0x3250, 4), garr = rd(L + 0x3258, 8);
        hos_log("modelwalk: population list %llu groups %llu at %#llx", (unsigned long long)l, (unsigned long long)ng, (unsigned long long)garr);
        int pop = 0;
        for (uint64_t j = 0; j < ng && j < 256 && garr != ~0ull; j++) {
            const uint64_t g = rd(garr + 8 * j, 8);
            if (g == ~0ull) continue;
            uint8_t b0 = 0xff, b1 = 0xff;
            sread(g + 0x240, &b0, 1), sread(g + 0x241, &b1, 1);
            const uint64_t nc = rd(g + 0x20, 4), carr = rd(g + 0x28, 8);
            hos_log("modelwalk: population group %llu g %#llx +0x240 %u +0x241 %u chains %llu at %#llx", (unsigned long long)j,
                    (unsigned long long)g, b0, b1, (unsigned long long)nc, (unsigned long long)carr);
            for (uint64_t i = 0; i < nc && i < 65536 && carr != ~0ull; i++) {
                uint64_t node = rd(carr + 8 * i, 8);
                for (int d = 0; node && node != ~0ull && d < 100000 && models < 40000; d++, models++, pop++) {
                    const uint64_t m = rd(node, 8);
                    const uint64_t m38 = m == ~0ull ? ~0ull : rd(m + 0x38, 8);
                    uint8_t b31 = 0xff;
                    if (m38 != ~0ull) sread(m38 + 0x31, &b31, 1);
                    hos_log("modelwalk: population group %llu chain %llu node %d at %#llx +0x1e %#llx model %#llx [model+8] %#llx [[model+0x38]+0x31] %u",
                            (unsigned long long)j, (unsigned long long)i, d, (unsigned long long)node, (unsigned long long)(rd(node + 0x1e, 2) & 0xffff),
                            (unsigned long long)m, (unsigned long long)(m == ~0ull ? ~0ull : rd(m + 8, 8)), b31);
                    if (m != ~0ull && m) walk_model(m, (int)l, (int)(1000 + j), d, 0);
                    node = rd(node + 8, 8);
                }
            }
        }
        hos_log("modelwalk: population list %llu: %d nodes", (unsigned long long)l, pop);
        const uint64_t ni = rd(L + 0x19b8, 4), iarr = rd(L + 0x19c0, 8), tv = rd(L + 0xd18, 8), ae8 = rd(L + 0xae8, 8);
        hos_log("modelwalk: projection list %llu items %llu at %#llx; L+0xd10 %g; [L+0xd18] %#llx; [[L+0xae8]+0x1f58] %#llx (%g)",
                (unsigned long long)l, (unsigned long long)ni, (unsigned long long)iarr, rf(L + 0xd10), (unsigned long long)tv,
                (unsigned long long)(ae8 == ~0ull ? ~0ull : rd(ae8 + 0x1f58, 4)), ae8 == ~0ull ? 0.f : rf(ae8 + 0x1f58));
        if (tv != ~0ull) log_floats("[L+0xd18] (as floats)", tv, 8);
        for (uint64_t i = 0; i < ni && i < 32 && iarr != ~0ull; i++) {
            const uint64_t it = iarr + i * 0x5d8;
            uint8_t d1 = 0xff;
            sread(it + 0x5d1, &d1, 1);
            hos_log("modelwalk: projection item %llu at %#llx: +0x5cc %g +0x5d1 %u +0x498 %#llx %#llx", (unsigned long long)i,
                    (unsigned long long)it, rf(it + 0x5cc), d1, (unsigned long long)rd(it + 0x498, 8), (unsigned long long)rd(it + 0x4a0, 8));
            log_floats("+0x2e8..0x300", it + 0x2e8, 7);
            log_floats("M +0x2a8..0x2e4", it + 0x2a8, 16);
            log_floats("+0x498 (as floats)", it + 0x498, 16);
            log_floats("+0x578", it + 0x578, 4);
            log_floats("+0x588", it + 0x588, 4);
            log_floats("+0x5a8", it + 0x5a8, 4);
        }
    }
    hos_log("modelwalk: done");
}

/* debug.cullplanes (diagnosis only): in cull_cpu_shapes, at its per-cascade test (after 0x800a0468, x25 = the culling
   view V), the first time at each of the presents debug.dump - 1 and debug.dump: per shadow c < [V+0xd58], F = [V+0xd60]
   + c x 0x15d0: F+0x159c, the cascade count F+0x250, F+0x388, and per cascade k < F+0x250 the record R = [F+0x390] +
   k' x 0x628: its slice R+0x144 / R+0x154, R+0x178..0x180, the skip float [V+0xd88 + 8k], and the planes (R+0x490 the
   count, R+0x494 the planes) (shadows.md "Recipe: the per-cascade CPU cull") */
static float rf(uint64_t a) {
    const uint64_t v = rd(a, 4);
    float f = 0;
    const uint32_t w = (uint32_t)v;
    if (v != ~0ull) memcpy(&f, &w, 4);
    return f;
}
PATCH_AT(0x800a0468, word(0x121c06b5), after, none, diag_cullplanes, x25) {
    static int on = -1;
    static long long at;
    if (on < 0) {
        const char *p = setting_str(SET_DBG_DUMP);
        at = p && *p ? atoll(p) : -1;
        on = setting_bool(SET_DBG_CULLPLANES) && at > 0;
    }
    if (!on) return;
    static long long done[2] = {-1, -1};
    const long long pc = hos_present_count;
    const int slot = pc == at - 1 ? 0 : pc == at ? 1 : -1;
    if (slot < 0 || done[slot] == pc) return;
    done[slot] = pc;
    const uint64_t V = x25, nsh = rd(V + 0xd58, 4), fb = rd(V + 0xd60, 8);
    uint8_t v39 = 0xff;
    sread(V + 0x3b39, &v39, 1);
    hos_log("cullplanes: present %lld V %#llx shadows %llu at %#llx; V+0x3b2c %#llx V+0x3b39 %u", pc, (unsigned long long)V, (unsigned long long)nsh,
            (unsigned long long)fb, (unsigned long long)rd(V + 0x3b2c, 4), v39);
    for (uint64_t c = 0; c < nsh && c < 4 && fb != ~0ull; c++) {
        const uint64_t F = fb + c * 0x15d0;
        uint8_t b159c = 0xff;
        sread(F + 0x159c, &b159c, 1);
        const uint64_t n = rd(F + 0x250, 4), nrec = rd(F + 0x388, 4), rb = rd(F + 0x390, 8);
        hos_log("cullplanes:  shadow %llu F %#llx F+0x159c %u cascades %llu F+0x388 %llu records %#llx F+0x2b0 %#llx", (unsigned long long)c,
                (unsigned long long)F, b159c, (unsigned long long)n, (unsigned long long)nrec, (unsigned long long)rb,
                (unsigned long long)rd(F + 0x2b0, 4));
        for (uint64_t k = 0; k < n && k < 8 && rb != ~0ull; k++) {
            const uint64_t R = rb + (k < nrec ? k : 0) * 0x628, np = rd(R + 0x490, 4);
            hos_log("cullplanes:   cascade %llu R %#llx slice %g %g L-row %g %g %g skip %g planes %llu", (unsigned long long)k,
                    (unsigned long long)R, rf(R + 0x144), rf(R + 0x154), rf(R + 0x178), rf(R + 0x17c), rf(R + 0x180),
                    rf(V + 0xd88 + 8 * k), (unsigned long long)np);
            for (uint64_t i = 0; i < np && i < 24; i++) {
                const uint64_t p = R + 0x494 + 16 * i;
                hos_log("cullplanes:    plane %llu n %g %g %g d %g", (unsigned long long)i, rf(p), rf(p + 4), rf(p + 8), rf(p + 12));
            }
        }
    }
}

/* ---- debug.modelwalk's load and draw sites (shadows.md "Recipe: instanced models", "The per-instance draw test") ---- */

/* (the return addresses: x30, then the frames through x29, n deep) */
static int lr_chain(char *out, size_t size, uint64_t fp, uint64_t lr, int n) {
    int k = snprintf(out, size, "lr %#llx", (unsigned long long)guest_of(lr));
    for (int i = 0; i < n - 1 && fp && !(fp & 7) && k < (int)size - 32; i++) {
        uint64_t fr[2];
        if (!sread(fp, fr, sizeof fr)) break;
        k += snprintf(out + k, size - k, " < %#llx", (unsigned long long)guest_of(fr[1]));
        if (fr[0] <= fp) break;
        fp = fr[0];
    }
    return k;
}
/* (a model's name as modelwalk reads it: [[model+0x78]+8]+0x14) */
static void model_name(uint64_t m, char *out, size_t n) {
    const uint64_t a = m == ~0ull ? ~0ull : rd(m + 0x78, 8), b = a == ~0ull ? ~0ull : rd(a + 8, 8);
    if (b == ~0ull) snprintf(out, n, "?");
    else walk_name(b + 0x14, out, n);
}
/* (an object's strings, for naming an actor whose name field is not known: the first 3 words in its first 0x400 bytes
   that point at (or through one more pointer at) 6+ printable characters, as "+off:string") */
static void object_strings(uint64_t o, char *out, size_t n) {
    int k = 0, found = 0;
    out[0] = 0;
    for (uint64_t off = 0; off < 0x400 && found < 3 && k < (int)n - 80; off += 8) {
        const uint64_t p = rd(o + off, 8);
        if (p == ~0ull || p < 0x10000 || !hos_guest_range(p, 8)) continue;
        char s[64];
        walk_name(p, s, sizeof s);
        if (strlen(s) < 6) continue;
        k += snprintf(out + k, n - k, " +%#llx:%s", (unsigned long long)off, s);
        found++;
    }
}
static int modelwalk_on(void) {
    static int on = -1;
    if (on < 0) on = setting_bool(SET_DBG_MODELWALK);
    return on;
}

/* (model_component_models_build 0x82e78ec0, at entry (ldr x8, [x0, #0x18]): x0 the component, the actor [x0+0x18]
   (else [x1], which the function stores there). Per call: the lr chain, the actor, its vtable, its strings, and its
   placement records R = [[actor+0x270]+0x120]: the count w[R+0x30] and the ids w[R+0x38 + i x 0x30], 8 a line) */
PATCH_AT(0x82e78ec0, word(0xf9400c08), before, none, diag_models_build, x0, x1, x29, x30) {
    if (!modelwalk_on()) return;
    static int lines;
    if (lines > 30000) return;
    uint64_t actor = rd(x0 + 0x18, 8);
    if (!actor || actor == ~0ull) actor = rd(x1, 8);
    char chain[256], names[400];
    lr_chain(chain, sizeof chain, x29, x30, 4);
    object_strings(actor, names, sizeof names);
    const uint64_t a270 = rd(actor + 0x270, 8), R = a270 == ~0ull ? ~0ull : rd(a270 + 0x120, 8);
    const uint64_t nrec = R == ~0ull ? 0 : rd(R + 0x30, 4) & 0xffffffff;
    hos_log("modelsbuild: component %#llx actor %#llx vt %#llx%s; [actor+0x270] %#llx R %#llx records %llu; %s at present %lld",
            (unsigned long long)x0, (unsigned long long)actor, (unsigned long long)guest_of(rd(actor, 8)), names,
            (unsigned long long)a270, (unsigned long long)R, (unsigned long long)nrec, chain, (long long)hos_present_count);
    lines++;
    for (uint64_t i = 0; i < nrec && i < 4096 && R != ~0ull; i += 8, lines++) {
        char line[512];
        int k = snprintf(line, sizeof line, "modelsbuild:   actor %#llx ids %llu:", (unsigned long long)actor, (unsigned long long)i);
        for (uint64_t j = i; j < i + 8 && j < nrec; j++) {
            const uint64_t r = rd(R + 0x38, 8);
            k += snprintf(line + k, sizeof line - k, " %#llx", (unsigned long long)(r == ~0ull ? ~0ull : rd(r + j * 0x30, 4)));
        }
        hos_log("%s", line);
    }
}

/* (cull_group_node_add 0x80ddc350 (pacibsp): x0 the group, x1 the model; the lr chain and the model's name) */
PATCH_AT(0x80ddc350, word(0xd503237f), before, none, diag_cull_group_node_add, x0, x1, x2, x3, x29, x30) {
    if (!modelwalk_on()) return;
    static int lines;
    if (lines++ > 20000) return;
    char chain[256], name[96];
    lr_chain(chain, sizeof chain, x29, x30, 4);
    model_name(x1, name, sizeof name);
    hos_log("cullgroupadd: group %#llx model %#llx %s x2 %#llx x3 %#llx; %s at present %lld", (unsigned long long)x0,
            (unsigned long long)x1, name, (unsigned long long)x2, (unsigned long long)x3, chain, (long long)hos_present_count);
}

/* (FarWheat's instance buffer records [I+0x10], from diag_instance_test at debug.dump's present: diag_ubo_bind_uniform's filter) */
static uint64_t farwheat_recs[512];
static int n_farwheat_recs;
static void farwheat_record_add(uint64_t r) {
    for (int i = 0; i < n_farwheat_recs; i++)
        if (farwheat_recs[i] == r) return;
    if (n_farwheat_recs < 512) farwheat_recs[n_farwheat_recs++] = r;
}
static int farwheat_record(uint64_t r) {
    for (int i = 0; i < n_farwheat_recs; i++)
        if (farwheat_recs[i] == r) return 1;
    return 0;
}

/* (draw_bind_object_ubo's bit 3 test, at 0x80071710 (ldrh w8, [x8, #0x10]; x8 = [X+8] just loaded at 0x8007170c),
   reached for each live instance in the mask: x23 X, x25 I. At debug.dump's present, once per model named
   *ShadowBoard*, *RockGround_B_01* or *MatsuCliff_E_01*: X, [X+8], h[[X+8]+0x10], [X+8]'s vtable and the first I) */
PATCH_AT(0x80071710, word(0x79402108), before, none, diag_bit3_test, x8, x23, x25) {
    if (!modelwalk_on() || diag_dump_present() < 0 || hos_present_count != diag_dump_present()) return;
    char name[96];
    model_name(x8, name, sizeof name);
    if (!strstr(name, "ShadowBoard") && !strstr(name, "RockGround_B_01") && !strstr(name, "MatsuCliff_E_01")) return;
    static uint64_t seen[256];
    static int nseen;
    for (int i = 0; i < nseen; i++)
        if (seen[i] == x8) return;
    if (nseen >= 256) return;
    seen[nseen++] = x8;
    hos_log("bit3test: X %#llx [X+8] %#llx %s h[+0x10] %#llx vt %#llx I %#llx at present %lld", (unsigned long long)x23,
            (unsigned long long)x8, name, (unsigned long long)(rd(x8 + 0x10, 2) & 0xffff), (unsigned long long)guest_of(rd(x8, 8)),
            (unsigned long long)x25, (long long)hos_present_count);
}

/* (draw_bind_object_ubo's per-instance test, at 0x80071718 (ldr x8, [x25, #0x28]), reached when h[[X+8]+0x10] bit 3 is
   set: x25 I, x22 the draw context D, x10 VR+0x60, x23 X, w27 the mask. At debug.dump's present, for the models named
   *FarWheat*, *ShadowBoard*, *Fence_A_02*: per hit I, h[I+0x86], [I+0x70], [I+0x80], w27, h[[X+8]+0x10], [I+0x28]'s
   sphere, b[D+0x38], b[D+0x63]; per VR once its words +0x68..+0xa4, +0x168..+0x1a4, +0x228, +0x22c) */
PATCH_AT(0x80071718, word(0xf9401728), before, none, diag_instance_test, x25, x22, x10, x23, x27) {
    if (!modelwalk_on()) return;
    static int lines, early;
    if (lines > 60000) return;
    if (early < 50) {   /* (the first 50 hits at any present) */
        early++;
        hos_log("instancetest: early hit at present %lld: I %#llx D %#llx X %#llx", (long long)hos_present_count, (unsigned long long)x25,
                (unsigned long long)x22, (unsigned long long)x23);
    }
    if (diag_dump_present() < 0 || hos_present_count != diag_dump_present()) return;
    const uint64_t model = rd(x23 + 8, 8);
    char name[96];
    model_name(model, name, sizeof name);
    if (strstr(name, "FarWheat")) farwheat_record_add(rd(x25 + 0x10, 8));
    static int any;
    if (!strstr(name, "FarWheat") && !strstr(name, "ShadowBoard") && !strstr(name, "Fence_A_02") && any++ >= 200) return;
    const uint64_t VR = x10 - 0x60;
    static uint64_t vrs[256];
    static int nvr;
    int known = 0;
    for (int i = 0; i < nvr; i++) known |= vrs[i] == VR;
    if (!known && nvr < 256) {
        vrs[nvr++] = VR;
        log_floats("instancetest VR+0x68", VR + 0x68, 16);
        log_floats("instancetest VR+0x168", VR + 0x168, 16);
        hos_log("instancetest: VR %#llx +0x228 %g +0x22c %g", (unsigned long long)VR, rf(VR + 0x228), rf(VR + 0x22c));
        lines += 3;
    }
    const uint64_t sp = rd(x25 + 0x28, 8);
    uint8_t d38 = 0xff, d63 = 0xff;
    sread(x22 + 0x38, &d38, 1), sread(x22 + 0x63, &d63, 1);
    hos_log("instancetest: D %#llx b38 %u b63 %u VR %#llx X %#llx %s I %#llx h86 %#llx w70 %#llx w80 %#llx mask %#llx x10h %#llx sphere %g %g %g %g",
            (unsigned long long)x22, d38, d63, (unsigned long long)VR, (unsigned long long)x23, name, (unsigned long long)x25,
            (unsigned long long)(rd(x25 + 0x86, 2) & 0xffff), (unsigned long long)rd(x25 + 0x70, 4), (unsigned long long)rd(x25 + 0x80, 4),
            (unsigned long long)(uint32_t)x27, (unsigned long long)(model == ~0ull ? ~0ull : rd(model + 0x10, 2) & 0xffff),
            sp == ~0ull ? 0.f : rf(sp), sp == ~0ull ? 0.f : rf(sp + 4), sp == ~0ull ? 0.f : rf(sp + 8), sp == ~0ull ? 0.f : rf(sp + 12));
    lines++;
}

/* (shape_sphere_world_update 0x800a8400 (ldr x9, [x0, #0x38]): x0 the shape entry, x1 the matrix holder ([x1+0x20] the
   matrices, 0x40 each). For the deformable models' entries (registered at their first draw, diag_trace_80435bc0:
   [model+0x100] .. + 64 x 0x70; in HF only the terrain's), at each later call: the entry, S, h[S+0x54], S+0x40, the rec before, and the matrix's 16 floats) */
static uint64_t terrain_lo[16], terrain_hi[16];
static int nterrain;
static void terrain_entries_add(uint64_t m, uint64_t shapes) {
    for (int i = 0; i < nterrain; i++)
        if (terrain_lo[i] == shapes) return;
    if (nterrain >= 16) return;
    terrain_lo[nterrain] = shapes, terrain_hi[nterrain++] = shapes + 64 * 0x70;
    hos_log("terrainsphere: terrain model %#llx entries %#llx registered at present %lld", (unsigned long long)m, (unsigned long long)shapes,
            (long long)hos_present_count);
}
PATCH_AT(0x800a8400, word(0xf9401c09), before, none, diag_terrain_sphere, x0, x1, x29, x30) {
    if (!nterrain) return;
    int hit = 0;
    for (int i = 0; i < nterrain; i++) hit |= x0 >= terrain_lo[i] && x0 < terrain_hi[i];
    if (!hit) return;
    static int lines;
    if (lines > 3000) return;
    const uint64_t rec = rd(x0 + 0x38, 8), S = rd(x0, 8), h = S == ~0ull ? 0 : rd(S + 0x54, 2) & 0xffff;
    const uint64_t mb = rd(x1 + 0x20, 8);
    char chain[256];
    lr_chain(chain, sizeof chain, x29, x30, 3);
    hos_log("terrainsphere: entry %#llx x1 %#llx S %#llx h54 %llu local %g %g %g r %g rec %#llx before %g %g %g r %g; %s at present %lld",
            (unsigned long long)x0, (unsigned long long)x1, (unsigned long long)S, (unsigned long long)h, rf(S + 0x40), rf(S + 0x44),
            rf(S + 0x48), rf(S + 0x4c), (unsigned long long)rec, rec == ~0ull ? 0.f : rf(rec), rec == ~0ull ? 0.f : rf(rec + 4),
            rec == ~0ull ? 0.f : rf(rec + 8), rec == ~0ull ? 0.f : rf(rec + 0x10), chain, (long long)hos_present_count);
    if (mb != ~0ull && mb) log_floats("terrainsphere matrix", mb + h * 0x40, 16);
    lines += 2;
}

/* (actor_display_judge 0x8036e940, at entry (ldrh w8, [x1, #0x9c]): the judge J = x0, the actor x1. The first J seen
   sets the debug.watch root $judge. At debug.dump's present, once per J: its 14 slots J+0x10 + 12k (x, y, z floats;
   0x7fc00000 an unused slot), the word J+0xb8 (the slot bits), [J] and the caller's lr chain) */
PATCH_AT(0x8036e940, word(0x79413828), before, none, diag_judge, x0, x1, x29, x30) {
    if (!modelwalk_on()) return;
    static uint64_t rooted, seen[8];
    static int nseen;
    static long long calls, last_present = -1;
    static int presents;
    calls++;
    if (hos_present_count != last_present) {
        if (presents < 12) hos_log("judge: called at present %lld (%lld calls before)", (long long)hos_present_count, calls - 1);
        presents++, last_present = hos_present_count;
    }
    if (!rooted) {
        rooted = x0, texwatch_root_set("judge", x0);
        char chain[256];
        lr_chain(chain, sizeof chain, x29, x30, 5);
        hos_log("judge: $judge = %#llx (guest %#llx) at present %lld; %s", (unsigned long long)x0, (unsigned long long)guest_of(x0),
                (long long)hos_present_count, chain);
    }
    if (diag_dump_present() < 0 || hos_present_count != diag_dump_present()) return;
    for (int k = 0; k < nseen; k++)
        if (seen[k] == x0) return;
    if (nseen >= 8) return;
    seen[nseen++] = x0;
    char line[1600], chain[256];
    int k = snprintf(line, sizeof line, "judge: J %#llx [J] %#llx w[J+0xb8] %#llx slots", (unsigned long long)x0,
                     (unsigned long long)guest_of(rd(x0, 8)), (unsigned long long)rd(x0 + 0xb8, 4));
    for (int i = 0; i < 14; i++) {
        float v[3];
        if (!sread(x0 + 0x10 + 12 * i, v, sizeof v)) break;
        k += snprintf(line + k, sizeof line - k, " %d:(%g %g %g)", i, v[0], v[1], v[2]);
    }
    lr_chain(chain, sizeof chain, x29, x30, 5);
    hos_log("%s; actor %#llx at present %lld; %s", line, (unsigned long long)x1, (long long)hos_present_count, chain);
}
/* (f_8036d850 0x8036d850, at entry (ldr s1, [x0]): the judge's point-6 call (lr 0x8036ed98) only; the point [x0],
   the actor's position [x1], the mode w2, and the lr chain; 20 calls, then 20 more at debug.dump's present) */
PATCH_AT(0x8036d850, word(0xbd400001), before, none, diag_point6, x0, x1, x2, x29, x30) {
    if (!modelwalk_on() || guest_of(x30) != 0x8036ed98) return;
    static int early, late;
    const int dump = diag_dump_present() >= 0 && hos_present_count == diag_dump_present();
    if (dump ? late++ >= 20 : early++ >= 20) return;
    float p[3] = {0}, a[3] = {0};
    sread(x0, p, sizeof p), sread(x1, a, sizeof a);
    char chain[256];
    lr_chain(chain, sizeof chain, x29, x30, 6);
    hos_log("point6: point (%g %g %g) actor at (%g %g %g) mode %u at present %lld; %s", p[0], p[1], p[2], a[0], a[1], a[2],
            (unsigned)(x2 & 0xffffffff), (long long)hos_present_count, chain);
}

/* (f_80652490's tail jump 0x806524d4 (br x4): x0 = [x20+8], x1, x2 = [x20+0x10], w3 = [x20+0x28], x4 = [[x0]]. Each
   distinct (x0, x1, x2) kept (16384) with [x0], x4, the present and 3 return addresses (x29 / x30 as the epilogue
   restored them: f_80652490's caller's); the 20 first calls logged. When
   diag_seed_unit roots $seed (x19), seed_calls_log logs the kept calls whose x0, x1 or x2 is within 0x100 of x19) */
typedef struct {
    uint64_t x0, x1, x2, vt, x4;
    uint32_t w3;
    long long present;
    uint64_t lr[3];
} SeedCall;
static SeedCall seed_calls[16384];
static int n_seed_calls;
static long long seed_calls_total;
static void seed_calls_log(uint64_t x19) {
    int n = 0;
    hos_log("seedcall: %lld calls of f_80652490's tail jump, %d distinct kept", seed_calls_total, n_seed_calls);
    for (int i = 0; i < n_seed_calls && n < 40; i++) {
        const SeedCall *c = &seed_calls[i];
        const int near0 = c->x0 + 0x100 > x19 && c->x0 < x19 + 0x100, near1 = c->x1 + 0x100 > x19 && c->x1 < x19 + 0x100,
                  near2 = c->x2 + 0x100 > x19 && c->x2 < x19 + 0x100;
        if (!near0 && !near1 && !near2) continue;
        n++;
        hos_log("seedcall: x0 %#llx [x0] %#llx x1 %#llx x2 %#llx w3 %#x target %#llx at present %lld (x19 %+lld/%+lld/%+lld); lr %#llx < %#llx < %#llx",
                (unsigned long long)c->x0, (unsigned long long)c->vt, (unsigned long long)c->x1, (unsigned long long)c->x2, c->w3,
                (unsigned long long)c->x4, c->present, (long long)(c->x0 - x19), (long long)(c->x1 - x19), (long long)(c->x2 - x19),
                (unsigned long long)c->lr[0], (unsigned long long)c->lr[1], (unsigned long long)c->lr[2]);
    }
    if (!n) hos_log("seedcall: no kept call names x19 %#llx", (unsigned long long)x19);
}
PATCH_AT(0x806524d4, word(0xd61f0080), before, none, diag_seed_call, x0, x1, x2, x3, x4, x29, x30) {
    if (!modelwalk_on()) return;
    seed_calls_total++;
    for (int i = 0; i < n_seed_calls; i++)
        if (seed_calls[i].x0 == x0 && seed_calls[i].x1 == x1 && seed_calls[i].x2 == x2) return;
    if (n_seed_calls >= 16384) return;
    SeedCall *c = &seed_calls[n_seed_calls++];
    c->x0 = x0, c->x1 = x1, c->x2 = x2, c->w3 = (uint32_t)x3, c->vt = guest_of(rd(x0, 8)), c->x4 = guest_of(x4), c->present = hos_present_count;
    c->lr[0] = guest_of(x30), c->lr[1] = c->lr[2] = 0;
    uint64_t fr[2], fp = x29;
    for (int i = 1; i < 3 && fp && !(fp & 7) && sread(fp, fr, sizeof fr); i++) c->lr[i] = guest_of(fr[1]), fp = fr[0];
    if (n_seed_calls <= 20)
        hos_log("seedcall: call %d at present %lld: x0 %#llx [x0] %#llx x1 %#llx x2 %#llx w3 %#x target %#llx", n_seed_calls,
                (long long)hos_present_count, (unsigned long long)x0, (unsigned long long)c->vt, (unsigned long long)x1, (unsigned long long)x2,
                (unsigned)x3, (unsigned long long)c->x4);
}

/* (ubo_object_bind 0x80296c30, after its pacibsp (sub sp, sp, #0x70; the entry is a tail-call target): at debug.dump's
   present, once per distinct return address, x0, and, by draw_bind_object_ubo's register convention at 0x80071718
   (x22 the draw context D, x23 X with its model at [X+8]) b[x22+0x38] and the model's name: the caller may not keep
   that convention, so both are read only if readable) */
PATCH_AT(0x80296c34, word(0xd101c3ff), before, none, diag_ubo_bind, x0, x22, x23, x29, x30) {
    if (!modelwalk_on() || diag_dump_present() < 0 || hos_present_count != diag_dump_present()) return;
    static uint64_t lrs[4096];
    static int nlr;
    const uint64_t lr = guest_of(x30);
    for (int i = 0; i < nlr; i++)
        if (lrs[i] == lr) return;
    if (nlr >= 4096) return;
    lrs[nlr++] = lr;
    uint8_t d38 = 0xff;
    const int d_ok = sread(x22 + 0x38, &d38, 1);
    char name[96], chain[256];
    model_name(rd(x23 + 8, 8), name, sizeof name);
    lr_chain(chain, sizeof chain, x29, x30, 5);
    hos_log("uboobject: x0 %#llx x22 %#llx b[x22+0x38] %s%u x23 %#llx model %s; %s", (unsigned long long)x0, (unsigned long long)x22,
            d_ok ? "" : "(not readable) ", d_ok ? d38 : 0, (unsigned long long)x23, name, chain);
}

/* (the proj_shadow_bias_animate call 0x8052847c (bl), reached when b[x28+0x5d1] == 1: x20 the item, its dt s0 =
   s[x28+0x5cc] * s[x19+0x230]. At debug.dump's present, the first 3 calls per item: x20, the dt's factors, f[x20+0x3a0],
   +0x3a4, +0x440, w[x20+0x3c0], +0x3e0, w[x28+0x2c4] and +0x2d4 before; diag_proj_after (0x80528480, the return) logs
   the same two words after) */
static int proj_logged(uint64_t item, int bump) {
    static uint64_t items[64];
    static int counts[64], n;
    for (int i = 0; i < n; i++)
        if (items[i] == item) return bump ? counts[i]++ : counts[i];
    if (n >= 64) return 99;
    items[n] = item, counts[n] = bump;
    return n++, 0;
}
PATCH_AT(0x8052847c, word(0x940000f9), before, none, diag_proj_animate, x19, x20, x28) {
    if (!modelwalk_on()) return;
    static int proj_rooted;
    if (!proj_rooted) {   /* (the first item animated: item 0 ($proj0, debug.watch +0x420 BiasTrans)) */
        proj_rooted = 1, texwatch_root_set("proj0", x20);
        hos_log("projanim: $proj0 = %#llx at present %lld", (unsigned long long)x20, (long long)hos_present_count);
    }
    if (diag_dump_present() < 0 || hos_present_count != diag_dump_present()) return;
    if (proj_logged(x20, 1) >= 3) return;
    if (proj_logged(x20, 0) == 1)
        hos_log("projanim: item %#llx +0x2e8 %g +0x2ec %g +0x2f4 %g +0x2f8 %g +0x420 %g +0x424 %g", (unsigned long long)x20, rf(x20 + 0x2e8),
                rf(x20 + 0x2ec), rf(x20 + 0x2f4), rf(x20 + 0x2f8), rf(x20 + 0x420), rf(x20 + 0x424));
    uint8_t b5d1 = 0xff;
    sread(x28 + 0x5d1, &b5d1, 1);
    const float a = rf(x28 + 0x5cc), c = rf(x19 + 0x230);
    hos_log("projanim: item %#llx b[x28+0x5d1] %u dt %g (s[x28+0x5cc] %g * s[x19+0x230] %g) f3a0 %g f3a4 %g f440 %g w3c0 %#llx w3e0 %#llx "
            "before: w[x28+0x2c4] %#llx (%g) w[x28+0x2d4] %#llx (%g) x28 %#llx at present %lld",
            (unsigned long long)x20, b5d1, a * c, a, c, rf(x20 + 0x3a0), rf(x20 + 0x3a4), rf(x20 + 0x440), (unsigned long long)rd(x20 + 0x3c0, 4),
            (unsigned long long)rd(x20 + 0x3e0, 4), (unsigned long long)rd(x28 + 0x2c4, 4), rf(x28 + 0x2c4), (unsigned long long)rd(x28 + 0x2d4, 4),
            rf(x28 + 0x2d4), (unsigned long long)x28, (long long)hos_present_count);
}
PATCH_AT(0x80528480, word(0xf9424e88), before, none, diag_proj_after, x20, x28) {
    if (!modelwalk_on() || diag_dump_present() < 0 || hos_present_count != diag_dump_present()) return;
    if (proj_logged(x20, 0) > 3) return;
    hos_log("projanim: item %#llx after: w[x28+0x2c4] %#llx (%g) w[x28+0x2d4] %#llx (%g)", (unsigned long long)x20,
            (unsigned long long)rd(x28 + 0x2c4, 4), rf(x28 + 0x2c4), (unsigned long long)rd(x28 + 0x2d4, 4), rf(x28 + 0x2d4));
}

/* ---- bake_entry_resolve 0x80431960's lookups (debug.modelwalk; the first 300 hits of each, any present) ---- */
static int bake_cap(int *n) { return (*n)++ < 300; }
/* (0x80431964, after the entry's pacibsp (stp x29, x30): x0 the entry, q[x0+8], w[x0+0x10], the lr chain) */
PATCH_AT(0x80431964, word(0xa9ba7bfd), before, none, diag_bake_resolve, x0, x29, x30) {
    static int n;
    if (!modelwalk_on() || !bake_cap(&n)) return;
    char chain[256];
    lr_chain(chain, sizeof chain, x29, x30, 4);
    hos_log("bakeresolve: entry x0 %#llx q[x0+8] %#llx w[x0+0x10] %#llx at present %lld; %s", (unsigned long long)x0,
            (unsigned long long)rd(x0 + 8, 8), (unsigned long long)rd(x0 + 0x10, 4), (long long)hos_present_count, chain);
}
/* (0x80431a28, blr x8 = [[DE]+0x48]: x0 DE, x1 (= x20), x2) */
PATCH_AT(0x80431a28, word(0xd63f0100), before, none, diag_bake_de, x0, x1, x2) {
    static int n;
    if (!modelwalk_on() || !bake_cap(&n)) return;
    hos_log("bakeresolve: DE %#llx [DE] %#llx w[DE+0x14] %#llx q[DE+0x58] %#llx q[DE+0x18] %#llx x1 %#llx x2 %#llx at present %lld",
            (unsigned long long)x0, (unsigned long long)guest_of(rd(x0, 8)), (unsigned long long)rd(x0 + 0x14, 4), (unsigned long long)rd(x0 + 0x58, 8),
            (unsigned long long)rd(x0 + 0x18, 8), (unsigned long long)x1, (unsigned long long)x2, (long long)hos_present_count);
}
/* (0x80431a44, cbz x0 after [[DE]+0x50]: x0 ME or 0) */
PATCH_AT(0x80431a44, word(0xb4000280), before, none, diag_bake_me, x0) {
    static int n;
    if (!modelwalk_on() || !bake_cap(&n)) return;
    hos_log("bakeresolve: ME %#llx w[ME+0x20] %#llx at present %lld", (unsigned long long)x0, x0 ? (unsigned long long)rd(x0 + 0x20, 4) : 0ull,
            (long long)hos_present_count);
}
/* (0x80431a60, tbz w0 after [[DE]+0x68](DE, x21, ME): w0, x21, w[x21+8]) */
PATCH_AT(0x80431a60, word(0x360001a0), before, none, diag_bake_match, x0, x21) {
    static int n;
    if (!modelwalk_on() || !bake_cap(&n)) return;
    hos_log("bakeresolve: match w0 %#x x21 %#llx w[x21+8] %#llx at present %lld", (unsigned)x0, (unsigned long long)x21,
            (unsigned long long)rd(x21 + 8, 4), (long long)hos_present_count);
}
/* (f_83b0dcd0's store 0x83b0dda8 (stp s0, s1, [x9, #4]; s0, s1 = [x1] at the entry), at the next instruction: x0 (w0 =
   0x100 here, set at 0x83b0dd90), x8, x9, x17, x18 and the 16 bytes at x9 after the store) */
PATCH_AT(0x83b0ddac, word(0xb9000d3f), before, none, diag_bake_ubo, x0, x8, x9, x17, x18) {
    static int n;
    if (!modelwalk_on() || !bake_cap(&n)) return;
    hos_log("bakeubo: x0 %#llx x8 %#llx x9 %#llx w17 %#x w18 %#x [x9] %#llx %g %g at present %lld", (unsigned long long)x0, (unsigned long long)x8,
            (unsigned long long)x9, (unsigned)x17, (unsigned)x18, (unsigned long long)rd(x9, 4), rf(x9 + 4), rf(x9 + 8), (long long)hos_present_count);
}

/* (shape_block_lod_seed_write 0x800a9540, at entry (ldrsw x8, [x0]): the units [x0+8] + 32i, i < w[x0]; per unit the
   item model m = [unit+8], x19 = [m+0x18], the seed word [x19+8]. At debug.dump's present, once per model: its name,
   x19 (and whether in the image), [x19+8], [x19], [x19+0x58], x19's strings. The first Land_HrlField_CastleGate_A_01
   seen (any present) sets the debug.watch root $seed = its x19) */
PATCH_AT(0x800a9540, word(0xb9800008), before, none, diag_seed_unit, x0, x29, x30) {
    if (!modelwalk_on()) return;
    const int dump = diag_dump_present() >= 0 && hos_present_count == diag_dump_present();
    static int rooted, early;
    const uint64_t n = rd(x0, 4), units = rd(x0 + 8, 8);
    if (early < 50) {
        early++;
        char nm[96];
        model_name(units == ~0ull ? ~0ull : rd(units + 8, 8), nm, sizeof nm);
        hos_log("seedunit: early call at present %lld: units %llu at %#llx, the first's model %s", (long long)hos_present_count,
                (unsigned long long)(n & 0xffffffff), (unsigned long long)units, nm);
    }
    if (n == ~0ull || units == ~0ull) return;
    for (uint64_t i = 0; i < (n & 0xffffffff) && i < 4096; i++) {
        const uint64_t unit = units + 32 * i, m = rd(unit + 8, 8), x19 = m == ~0ull ? ~0ull : rd(m + 0x18, 8);
        if (m == ~0ull || !m || x19 == ~0ull) continue;
        if (rooted && !dump) continue;
        char name[96];
        model_name(m, name, sizeof name);
        if (!rooted && (float)(uint32_t)rd(x19 + 8, 4) * 0x1p-32f == 0.4390580654144287f) {   /* (CastleGate_A_01's c4 +0x34 in verify_hf_seed) */
            rooted = 1;
            char chain[256], names[400];
            lr_chain(chain, sizeof chain, x29, x30, 4);
            object_strings(x19, names, sizeof names);
            hos_log("seedunit: u 0x70661c00 at unit %llu %#llx m %#llx x19 %#llx [x19] %#llx%s; m's strings follow; %s", (unsigned long long)i,
                    (unsigned long long)unit, (unsigned long long)m, (unsigned long long)x19, (unsigned long long)guest_of(rd(x19, 8)), names, chain);
            object_strings(m, names, sizeof names);
            hos_log("seedunit: m %#llx [m] %#llx%s", (unsigned long long)m, (unsigned long long)guest_of(rd(m, 8)), names);
            texwatch_root_set("seed", x19);
            seed_calls_log(x19);
            hos_log("seedunit: $seed = %#llx (%s model %#llx) at present %lld, [x19+8] %#llx", (unsigned long long)x19, name,
                    (unsigned long long)m, (long long)hos_present_count, (unsigned long long)rd(x19 + 8, 4));
        }
        if (!dump) continue;
        static uint64_t seen[4096];
        static int nseen;
        int known = 0;
        for (int k = 0; k < nseen; k++) known |= seen[k] == m;
        if (known || nseen >= 4096) continue;
        seen[nseen++] = m;
        char chain[256], names[400];
        lr_chain(chain, sizeof chain, x29, x30, 3);
        object_strings(x19, names, sizeof names);
        hos_log("seedunit: model %#llx %s unit %#llx x19 %#llx (guest %#llx) [x19+8] %#llx [x19] %#llx [x19+0x58] %#llx%s; %s",
                (unsigned long long)m, name, (unsigned long long)unit, (unsigned long long)x19, (unsigned long long)guest_of(x19),
                (unsigned long long)rd(x19 + 8, 4), (unsigned long long)guest_of(rd(x19, 8)), (unsigned long long)rd(x19 + 0x58, 8), names, chain);
    }
}

/* (model_component_calc at 0x82dfc17c (ldr s9, [x20, #0x64]), after the node chain: x27 the component a0, x20 the last
   node n, x21 the model holder. At debug.dump's present, per component: the actor's strings, n's vtable and f[n+0x64],
   D = [A+0x460] (A = [[a0+0x18]+0x270]) w[D+0xa8] f[D+0x11c4], w[[A+0x1b0]+0x154], f[a0+0x15c], f[a0+0x160], and the list
   elements from a0+0x48 (sentinel a0+0x40, next +8; node offset w[a0+0x54]): the node, node - offset, E = [node+0x10],
   E's vtable, b[E+0x261] and the floats E+0x70 + b x 0xf8 + 0x28..+0x30) */
PATCH_AT(0x82dfc17c, word(0xbd406689), before, none, diag_wind_ratio, x27, x20, x21) {
    if (!modelwalk_on()) return;
    static int lines, early;
    if (lines > 20000) return;
    char an[96];
    {
        const uint64_t ac = rd(x27 + 0x18, 8), np = ac == ~0ull ? ~0ull : rd(ac + 0x20, 8);
        walk_name(np == ~0ull ? 0 : np, an, sizeof an);
    }
    const int wanted = strstr(an, "FlagEmblem") || strstr(an, "Grass") || strstr(an, "Plant") || strstr(an, "Weed") || strstr(an, "Flower");
    if (!(diag_dump_present() >= 0 && hos_present_count == diag_dump_present()) && !wanted && early++ >= 100) return;
    hos_log("windratio: at present %lld", (long long)hos_present_count);
    const uint64_t actor = rd(x27 + 0x18, 8), A = actor == ~0ull ? ~0ull : rd(actor + 0x270, 8);
    const uint64_t D = A == ~0ull ? ~0ull : rd(A + 0x460, 8), b0 = A == ~0ull ? ~0ull : rd(A + 0x1b0, 8);
    char names[400], mname[96];
    object_strings(actor, names, sizeof names);
    const uint64_t m0 = rd(x21 + 0x28, 8), mat0 = m0 == ~0ull ? ~0ull : rd(m0, 8);
    model_name(rd(x21 + 8, 8), mname, sizeof mname);
    hos_log("windratio: a0 %#llx actor %#llx%s; holder %#llx (+8 model %s) materials %llu [[+0x28]] %#llx; n %#llx vt %#llx n+0x64 %g; A %#llx D %#llx "
            "w[D+0xa8] %#llx f[D+0x11c4] %g; [A+0x1b0] %#llx w+0x154 %#llx; a0+0x15c %g a0+0x160 %g",
            (unsigned long long)x27, (unsigned long long)actor, names, (unsigned long long)x21, mname,
            (unsigned long long)(rd(x21 + 0x20, 4) & 0xffffffff), (unsigned long long)mat0, (unsigned long long)x20,
            (unsigned long long)guest_of(rd(x20, 8)), rf(x20 + 0x64), (unsigned long long)A, (unsigned long long)D,
            (unsigned long long)(D == ~0ull || !D ? ~0ull : rd(D + 0xa8, 4)), D == ~0ull || !D ? 0.f : rf(D + 0x11c4),
            (unsigned long long)b0, (unsigned long long)(b0 == ~0ull || !b0 ? ~0ull : rd(b0 + 0x154, 4)), rf(x27 + 0x15c), rf(x27 + 0x160));
    lines++;
    const uint64_t off = rd(x27 + 0x54, 4) & 0xffffffff;
    uint64_t node = rd(x27 + 0x48, 8);
    for (int i = 0; i < 16 && node && node != ~0ull && node != x27 + 0x40; i++, lines++) {
        const uint64_t E = rd(node + 0x10, 8);
        uint8_t b = 0xff;
        if (E != ~0ull && E) sread(E + 0x261, &b, 1);
        const uint64_t f = E == ~0ull || !E || b == 0xff ? ~0ull : E + 0x70 + (uint64_t)b * 0xf8 + 0x28;
        hos_log("windratio:   a0 %#llx element %d node %#llx node-off %#llx E %#llx vt %#llx b261 %u floats %g %g %g",
                (unsigned long long)x27, i, (unsigned long long)node, (unsigned long long)(node - off), (unsigned long long)E,
                (unsigned long long)guest_of(E == ~0ull || !E ? ~0ull : rd(E, 8)), b, f == ~0ull ? 0.f : rf(f),
                f == ~0ull ? 0.f : rf(f + 4), f == ~0ull ? 0.f : rf(f + 8));
        node = rd(node + 8, 8);
    }
}

/* (model_component_calc 0x82dfa8a0's entries (pacibsp): the count per present, logged for the first 3 presents and the dump's) */
PATCH_AT(0x82dfa8a0, word(0xd503237f), before, none, diag_component_calc, x0) {
    if (!modelwalk_on()) return;
    static long long at = -1, count;
    static int logged;
    if (hos_present_count != at) {
        if (at >= 0 && (logged < 3 || at == diag_dump_present())) {
            hos_log("componentcalc: present %lld: %lld calls", at, count);
            logged++;
        }
        at = hos_present_count, count = 0;
    }
    count++;
}

/* ---- run items: the cascade binder, the real-actor presence judge, the wind speed, the projection item ---- */
static int at_dump(void) { return diag_dump_present() >= 0 && hos_present_count == diag_dump_present(); }
/* (per-lr call counts at debug.dump's present: one table per site, logged at the next present) */
typedef struct {
    const char *what;
    uint64_t lr[64];
    long long n[64];
    int k, done;
} LrCount;
static void lr_count(LrCount *c, uint64_t lr) {
    if (c->done) return;
    if (hos_present_count > diag_dump_present()) {
        for (int i = 0; i < c->k; i++) hos_log("%s: lr %#llx: %lld calls at present %lld", c->what, (unsigned long long)c->lr[i], c->n[i], diag_dump_present());
        c->done = 1;
        return;
    }
    if (!at_dump()) return;
    for (int i = 0; i < c->k; i++)
        if (c->lr[i] == lr) return (void)c->n[i]++;
    if (c->k < 64) c->lr[c->k] = lr, c->n[c->k++] = 1;
}

/* (ubo_object_bind_uniform 0x8029f590 (pacibsp): x0 the UBO object, w1. At debug.dump's present: every caller lr
   counted; for FarWheat's instance records (farwheat_record), the lr chain, w1, h[x0+0x48], b[x0+0x4a]) */
PATCH_AT(0x8029f590, word(0xd503237f), before, none, diag_ubo_bind_uniform, x0, x1, x29, x30) {
    if (!modelwalk_on()) return;
    static LrCount c = {"ubobinduniform"};
    lr_count(&c, x30);
    if (!at_dump() || !farwheat_record(x0)) return;
    static int lines;
    if (lines++ > 400) return;
    char chain[256];
    lr_chain(chain, sizeof chain, x29, x30, 4);
    uint8_t b4a = 0xff;
    sread(x0 + 0x4a, &b4a, 1);
    hos_log("ubobinduniform: FarWheat record %#llx w1 %#x h48 %#llx b4a %u; %s", (unsigned long long)x0, (unsigned)x1,
            (unsigned long long)(rd(x0 + 0x48, 2) & 0xffff), b4a, chain);
}

/* (actor_slot_create_update 0x800b6c20 (pacibsp): x1 the slot; [x1+0x58]+0x10 the type, w[x1+0x98], q[x1+0x88] the
   banc Hash. At debug.dump's present, the first 600 calls; every present's calls counted per lr at the dump) */
PATCH_AT(0x800b6c20, word(0xd503237f), before, none, diag_slot_create, x0, x1, x29, x30) {
    if (!modelwalk_on()) return;
    static LrCount c = {"slotcreate"};
    lr_count(&c, x30);
    static int lines;
    if (!at_dump() || lines++ > 600) return;
    const uint64_t info = rd(x1 + 0x58, 8);
    char chain[256], name[96] = "";
    lr_chain(chain, sizeof chain, x29, x30, 3);
    if (info != ~0ull && info) walk_name(rd(info + 0x10, 8), name, sizeof name);
    hos_log("slotcreate: x0 %#llx slot %#llx type %#llx %s w98 %#llx hash %#llx; %s", (unsigned long long)x0, (unsigned long long)x1,
            (unsigned long long)(info == ~0ull || !info ? ~0ull : rd(info + 0x10, 8)), name, (unsigned long long)rd(x1 + 0x98, 4),
            (unsigned long long)rd(x1 + 0x88, 8), chain);
}
/* (its return 0x800b6c7c (retab): w0) */
PATCH_AT(0x800b6c7c, word(0xd65f0fff), before, none, diag_slot_create_ret, x0) {
    static int lines;
    if (!modelwalk_on() || !at_dump() || lines++ > 600) return;
    hos_log("slotcreate: returns w0 %#x", (unsigned)x0);
}

/* (actor_presence_distance 0x800bcd80: at 0x800bceec (fmov s0, w0) x0 packs R' (low) and the next float (high); at the
   joined return, at 0x800bda44 (ldp d11, d10): w0 and x22 the slot. At debug.dump's present, the first 600 of each) */
PATCH_AT(0x800bceec, word(0x1e270000), before, none, diag_presence_r, x0, x22) {
    static int lines;
    if (!modelwalk_on() || !at_dump() || lines++ > 600) return;
    float lo, hi;
    const uint32_t l = (uint32_t)x0, h = (uint32_t)(x0 >> 32);
    memcpy(&lo, &l, 4), memcpy(&hi, &h, 4);
    hos_log("presence: R' %g (x0 high %g) x22 %#llx hash %#llx", lo, hi, (unsigned long long)x22, (unsigned long long)rd(x22 + 0x88, 8));
}
PATCH_AT(0x800bda44, word(0x6d412beb), before, none, diag_presence_ret, x0, x22) {
    static int lines;
    if (!modelwalk_on() || !at_dump() || lines++ > 600) return;
    hos_log("presence: returns w0 %u slot %#llx hash %#llx w98 %#llx", (unsigned)x0 & 1, (unsigned long long)x22,
            (unsigned long long)rd(x22 + 0x88, 8), (unsigned long long)rd(x22 + 0x98, 4));
}

/* (f_800b7330 (ldr w8, [x0, #0x98]): x0 and the lr; at debug.dump's present, the first 300; calls counted per lr) */
PATCH_AT(0x800b7330, word(0xb9409808), before, none, diag_800b7330, x0, x30) {
    if (!modelwalk_on()) return;
    static LrCount c = {"f800b7330"};
    lr_count(&c, x30);
    static int lines;
    if (!at_dump() || lines++ > 300) return;
    hos_log("f800b7330: x0 %#llx w98 %#llx hash %#llx lr %#llx", (unsigned long long)x0, (unsigned long long)rd(x0 + 0x98, 4),
            (unsigned long long)rd(x0 + 0x88, 8), (unsigned long long)x30);
}

/* (f_803e9130's wind speed vcall 0x803e95c4 (blr x8): x21 = W, p = s[x29-0x30..-0x28]. The first hit roots $wind = W
   (debug.watch); at debug.dump's present, the first 4: p, b[W+0xe80], f[W+0xe88..+0xec4]; the after site 0x803e95c8
   logs s0) */
PATCH_AT(0x803e95c4, word(0xd63f0100), before, none, diag_wind_speed, x21, x29) {
    if (!modelwalk_on()) return;
    static int rooted, lines;
    if (!rooted) {
        rooted = 1, texwatch_root_set("wind", x21);
        hos_log("windspeed: $wind = %#llx at present %lld", (unsigned long long)x21, (long long)hos_present_count);
    }
    if (!at_dump() || lines++ >= 4) return;
    uint8_t b = 0xff;
    sread(x21 + 0xe80, &b, 1);
    hos_log("windspeed: W %#llx p %g %g %g b[W+0xe80] %u", (unsigned long long)x21, rf(x29 - 0x30), rf(x29 - 0x2c), rf(x29 - 0x28), b);
    log_floats("windspeed W+0xe88", x21 + 0xe88, 16);
}
PATCH_AT(0x803e95c8, word(0x9001d3c8), before, none, diag_wind_speed_after, s0) {
    static int lines;
    if (!modelwalk_on() || !at_dump() || lines++ >= 4) return;
    hos_log("windspeed: after: s0 %g", s0);
}

/* (f_832c4c40 0x832c53d4, after 0x832c53d0 (ldr s0, [x8, #0x188c], a branch target): x8 = P = [[O+0x270]+0x358], the player word env 0x2ac takes (G+0x2ac).
   At debug.dump's present, the first 4: P, P's vtable, f[P+0x188c]) */
PATCH_AT(0x832c53d4, word(0xb000cec8), before, none, diag_player_g2ac, x8) {
    static int lines;
    if (!modelwalk_on() || !at_dump() || lines++ >= 4) return;
    hos_log("playerg2ac: P %#llx vt %#llx f[P+0x188c] %g (%#llx)", (unsigned long long)x8, (unsigned long long)guest_of(rd(x8, 8)), rf(x8 + 0x188c),
            (unsigned long long)rd(x8 + 0x188c, 4));
}

/* (cull_cpu_shapes 0x8009bb80 (pacibsp): x0, w1 the cull flags, w2, w3 the view count. Once per distinct (w1, w3) at any
   present, with x0, w2 and the lr chain; at debug.dump's present the largest w3 is kept for cw_views_dump) */
PATCH_AT(0x8009bb80, word(0xd503237f), before, none, diag_cull_flags, x0, x1, x2, x3, x29, x30) {
    if (!modelwalk_on()) return;
    if (at_dump() && (uint32_t)x3 > cw_views) cw_views = (uint32_t)x3;
    static uint64_t pairs[256];
    static int npairs;
    const uint64_t key = (uint64_t)(uint32_t)x1 << 32 | (uint32_t)x3;
    for (int i = 0; i < npairs; i++)
        if (pairs[i] == key) return;
    if (npairs >= 256) return;
    pairs[npairs++] = key;
    char chain[256];
    lr_chain(chain, sizeof chain, x29, x30, 4);
    hos_log("cullflags: w1 %#x w3 %u (x0 %#llx w2 %#x) first at present %lld; %s", (unsigned)x1, (unsigned)x3, (unsigned long long)x0, (unsigned)x2,
            (long long)hos_present_count, chain);
}

/* (the bake record base B a ModelElement's sub-entry gets: per distinct (base object, ME), at most 4000 lines, any present:
   the object, w at the base (W+0x28 or DE+0x14), [obj+8], ME, w ME+0x20, w ME+0x24, ME+0x28 (q and its string), ME+0x30's
   string, the lr chain. Per distinct W of bake_slot_record_ref once: the slot object (W-8 or W-0x38, by its vtable
   0x84c7d680), its index +0x70, its resource +0x68 and that resource's strings. The first W roots $bakew (debug.watch)) */
static void bake_ref_log(const char *what, uint64_t obj, uint64_t base, uint64_t me, uint64_t x29, uint64_t x30) {
    static uint64_t seen[8192][2];
    static int nseen, lines;
    for (int i = 0; i < nseen; i++)
        if (seen[i][0] == obj && seen[i][1] == me) return;
    if (nseen >= 8192 || lines >= 4000) return;
    seen[nseen][0] = obj, seen[nseen++][1] = me, lines++;
    char chain[256], guid[96], mname[96];
    lr_chain(chain, sizeof chain, x29, x30, 4);
    walk_name(rd(me + 0x28, 8), guid, sizeof guid);
    walk_name(rd(me + 0x30, 8), mname, sizeof mname);
    hos_log("bakebase: %s %#llx base w %#llx (%llu) [obj+8] %#llx ME %#llx +0x20 %#llx +0x24 %#llx +0x28 q %#llx (%s) +0x30 (%s); %s at present %lld",
            what, (unsigned long long)obj, (unsigned long long)(rd(base, 4) & 0xffffffff), (unsigned long long)(rd(base, 4) & 0xffffffff),
            (unsigned long long)rd(obj + 8, 8), (unsigned long long)me, (unsigned long long)(rd(me + 0x20, 4) & 0xffffffff),
            (unsigned long long)(rd(me + 0x24, 4) & 0xffffffff), (unsigned long long)rd(me + 0x28, 8), guid, mname, chain, (long long)hos_present_count);
}
/* (bake_slot_record_ref 0x83b12340 (ldr x8, [x0, #8]): x0 the wrapper W, x2 the ModelElement) */
PATCH_AT(0x83b12340, word(0xf9400408), before, none, diag_bake_slot_ref, x0, x2, x29, x30) {
    if (!modelwalk_on()) return;
    static int rooted;
    if (!rooted) {
        rooted = 1, texwatch_root_set("bakew", x0);
        hos_log("bakebase: $bakew = %#llx at present %lld", (unsigned long long)x0, (long long)hos_present_count);
    }
    static uint64_t ws[256];
    static int nws;
    int known = 0;
    for (int i = 0; i < nws; i++) known |= ws[i] == x0;
    if (!known && nws < 256) {
        ws[nws++] = x0;
        const int first = guest_of(rd(x0 - 8, 8)) == 0x84c7d680;
        const uint64_t slot = first ? x0 - 8 : x0 - 0x38, res = rd(slot + 0x68, 8);
        char names[400];
        object_strings(res, names, sizeof names);
        hos_log("bakebase: W %#llx is W%d of slot %#llx (vt %#llx) index %lld; W+0x10 %#llx W+0x28 %#llx; resource [slot+0x68] %#llx vt %#llx%s at present %lld",
                (unsigned long long)x0, first ? 0 : 1, (unsigned long long)slot, (unsigned long long)guest_of(rd(slot, 8)),
                (long long)(int32_t)rd(slot + 0x70, 4), (unsigned long long)rd(x0 + 0x10, 8), (unsigned long long)(rd(x0 + 0x28, 4) & 0xffffffff),
                (unsigned long long)res, (unsigned long long)guest_of(rd(res, 8)), names, (long long)hos_present_count);
    }
    bake_ref_log("slotrecordref W", x0, x0 + 0x28, x2, x29, x30);
}

/* (cull_grid_occluder 0x80822260, at 0x80822650 (add sp, sp, #0x280), right after its call of cull_cpu_objects
   0x808226e0 (x0 = x19 = O, x1 = x20 + 0x2f50, so x20 = DBX), inside job_calc_runner: at debug.dump's present, each
   call: O (cw_occluder) and DBX (cw_dbx), tagged calc<n>, with the thread and the lr chain) */
PATCH_AT(0x80822650, word(0x910a03ff), before, none, diag_occluder_built, x19, x20, x29, x30) {
    if (!modelwalk_on() || !at_dump()) return;
    static int n;
    if (n >= 8) return;
    char tag[32], chain[256];
    snprintf(tag, sizeof tag, "calc%d", n++);
    lr_chain(chain, sizeof chain, x29, x30, 3);
    HosThread *th = hos_self();
    hos_log("cullwalk: %s: after cull_cpu_objects: O %#llx DBX %#llx on %s at present %lld; %s", tag, (unsigned long long)x19, (unsigned long long)x20,
            th ? hos_thread_name(th) : "?", (long long)hos_present_count, chain);
    cw_occluder(tag, x19);
    cw_dbx(tag, x20);
}
/* (layer3d_frame_output, path A: add x0, x20, #0x200 (run-requests A3)) */
PATCH_AT(0x8027abf8, word(0x91080280), before, none, diag_trace_8027abf8, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x8027abf8, x, x29, x30);
}
/* (layer3d_frame_output, path B: ldr w8, [x22, #8], the instruction after 0x8027ac98 (a branch target, not hookable) (A3)) */
PATCH_AT(0x8027ac9c, word(0xb9400ac8), before, none, diag_trace_8027ac9c, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x8027ac9c, x, x29, x30);
}
/* (layer3d_frame_output, path C: ldr x19, [sp, #0x18], the instruction after 0x8027aed0 (a branch target, not hookable) (A3)) */
PATCH_AT(0x8027aed4, word(0xf9400ff3), before, none, diag_trace_8027aed4, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x8027aed4, x, x29, x30);
}
/* (job_gpu_sync: pacibsp (A13)) */
PATCH_AT(0x8007de00, word(0xd503237f), before, none, diag_trace_8007de00, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x8007de00, x, x29, x30);
}
/* (pass_pause_texture: pacibsp (A13)) */
PATCH_AT(0x8006ec60, word(0xd503237f), before, none, diag_trace_8006ec60, x0, x1, x2, x3, x29, x30) {
    if (!*setting_str(SET_DBG_TRACE)) return;
    const uint64_t x[4] = {x0, x1, x2, x3};
    trace_hit(0x8006ec60, x, x29, x30);
}
