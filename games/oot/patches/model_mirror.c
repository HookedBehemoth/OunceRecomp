/* Game patch: the model mirror (docs/graphics/injection.md "B1 stage 1: the model mirror"). With hr.mirror, what game
   logic does to its models reaches hr's mirror (hr/mirror.h) through hookshot_hrhost.so (hr_host.c loads it at the
   first event): the ModelUnits made and destroyed, their model groups, which groups are shown in a scene, and, at each
   present, the state game logic left in each shown group (its matrix and scale, its nodes' attachments, the
   instances of an instanced model). Nothing of the engine's frame is read: no draw list, job entry or block. Nothing
   the game does changes; each hook only reads.

   The hooks (all C, labels.txt):
   - model_unit_init 0x8051c740, entry: x0 a ModelUnit initialised from a resource (every ModelUnit the gsys class
     makes: its 8 callers construct it inline, then call it).
   - f_80517880, entry: the ModelUnit destructor every ModelUnit vtable holds at +0x10 (0x84c28cd8, 0x84b41970,
     0x84c772f0).
   - cull_group_node_add 0x80ddc350, entry: x0 group, x1 ModelUnit, w2 bit 0 the group owns it.
   - f_8051b820 at 0x8051ba80, after its bl model_unit_init: the other way a ModelUnit joins a group (f_8051b820 makes
     the ModelUnit and appends its node inline, node flags 0x32, owned); x20 the group, x21 the ModelUnit. The actor
     models (the player's among them) take this path in Hyrule Field, not cull_group_node_add.
   - f_80809e00, entry: x0 scene, x1 group: the group enters the scene's list (its only caller is f_80809cb0, when
     [group+0x60] is set).
   - f_80809a60, entry: x0 scene, x1 group: the group leaves it.
   - f_80809780, entry: x0 group: the group's destructor (vfunc +0x20; the deleting one calls it).

   The snapshot, per shown group G (f_80809cb0 and f_802d0a70 read the same fields): the nodes [G+0x18] + 0x38 i for
   i < min(w[G+0x10], h[G+0x248]), each {+0 ModelUnit, h +0x18 parent node, h +0x1a parent bone, b +0x1e flags}; a root
   node with flag bit 4 gets G's 3x4 +0x1f8 times the scale G+0x228 x G+0x234 (f_802d0a70, when [G+0x48] is 0: else
   the group places its nodes itself). An instanced ModelUnit ([mu+0x48] = X, set) draws at its live instances
   (h[I+0x86] bit 6) I = [[X+0x10] + 8 i], i < h[X+0x22], each I+0x30's rows times the scale I+0x60 (shadows.md
   "Recipe: instanced models"). The ModelUnit's name is the string at [[mu+0x78]+8]+0x14.

   STOPGAP(mirror-snapshot-point): the snapshot is taken at the present, on the present's thread, while game threads
   may be writing the next frame's state; injection.md names the start of calc stage C as the point. The lifetime
   hooks hold the same lock as the snapshot, so no group or ModelUnit is freed while it is read. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "../../../hrhost/hr_host.h"
#ifdef __linux__
#include <sys/uio.h>
#include <unistd.h>
#endif

extern volatile int64_t hos_present_count;

static struct {
    void (*log_to)(void (*)(const char *));
    void (*created)(uint64_t);
    void (*destroyed)(uint64_t);
    void (*grouped)(uint64_t, uint64_t, int, const char *, uint64_t);
    void (*shown)(uint64_t, uint64_t);
    void (*group_destroyed)(uint64_t);
    uint32_t (*shown_groups)(uint64_t *, uint32_t);
    void (*frame_begin)(int64_t);
    void (*group_state)(const hr_host_group *);
    void (*frame_end)(int);
} hr;
static os_mutex m_lock;   /* (every hook and the snapshot: no group or ModelUnit is freed while the snapshot reads it) */

static void log_line(const char *line) { hos_log("%s", line); }
static void bind(void *arg) {
    (void)arg;
    os_lib *m = hr_host_module();
    if (!m) return;
    void **want[] = {(void **)&hr.log_to, (void **)&hr.created, (void **)&hr.destroyed, (void **)&hr.grouped, (void **)&hr.shown,
                     (void **)&hr.group_destroyed, (void **)&hr.shown_groups, (void **)&hr.frame_begin, (void **)&hr.group_state,
                     (void **)&hr.frame_end};
    const char *names[] = {"hr_host_mirror_log", "hr_host_model_created", "hr_host_model_destroyed", "hr_host_model_grouped",
                           "hr_host_group_shown", "hr_host_group_destroyed", "hr_host_shown_groups", "hr_host_frame_begin",
                           "hr_host_group_state", "hr_host_frame_end"};
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (!(*want[i] = os_lib_sym(m, names[i]))) {
            hos_log("model mirror: the module lacks %s: off", names[i]);
            hr.frame_end = NULL;
            return;
        }
    hr.log_to(log_line);
    hos_log("model mirror: on");
}
/* (0 off, 1 on, 2 on with each event logged; the module bound at the first call) */
static int level(void) {
    static int on = -1;
    if (on < 0) on = (int)setting_int(SET_HR_MIRROR);
    if (!on) return 0;
    static os_once once;
    os_once_run(&once, bind, NULL);
    return hr.frame_end ? on : 0;
}

/* (a read that fails instead of faulting, as diag_trace.c's: the pointers walked are game state, not trusted) */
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
static uint64_t rq(uint64_t a) {
    uint64_t v = 0;
    return sread(a, &v, 8) ? v : 0;
}
/* (the guest address of a host pointer into the relocated image: a vtable's) */
static uint64_t guest_of(uint64_t v) {
    const uint64_t lo = hos_img_addr(hos_image_base), hi = hos_img_addr(hos_image_end);
    return v >= lo && v < hi ? v - lo + hos_image_base : v;
}
/* (the ModelUnit's resource name: [[mu+0x78]+8]+0x14, printable, else "") */
static void unit_name(uint64_t mu, char *out, size_t n) {
    out[0] = 0;
    const uint64_t a = rq(mu + 0x78), b = a ? rq(a + 8) : 0;
    if (!b) return;
    char s[128];
    size_t got = sizeof s;
    while (got >= 16 && !sread(b + 0x14, s, got)) got /= 2;   /* (the string may end near the end of a mapping) */
    size_t k = 0;
    for (; k + 1 < n && k < got && s[k]; k++) {
        if (s[k] < 0x20 || s[k] > 0x7e) { k = 0; break; }
        out[k] = s[k];
    }
    out[k] = 0;
}
static void event_log(const char *what, uint64_t a, uint64_t b, uint64_t fp, uint64_t lr) {
    char chain[160];
    int k = snprintf(chain, sizeof chain, "lr %#llx", (unsigned long long)guest_of(lr));
    for (int i = 0; i < 3 && fp && !(fp & 7) && k < (int)sizeof chain - 24; i++) {
        uint64_t fr[2];
        if (!sread(fp, fr, sizeof fr)) break;
        k += snprintf(chain + k, sizeof chain - k, " < %#llx", (unsigned long long)guest_of(fr[1]));
        if (fr[0] <= fp) break;
        fp = fr[0];
    }
    HosThread *th = hos_self();
    hos_log("model mirror: %s %#llx %#llx; %s on %s at present %lld", what, (unsigned long long)a, (unsigned long long)b, chain,
            th ? hos_thread_name(th) : "?", (long long)hos_present_count);
}

/* ---- the lifetime hooks */

PATCH_AT(0x8051c740, word(0xd503237f), before, none, mirror_unit_init, x0, x29, x30) {
    const int on = level();
    if (!on) return;
    os_mutex_lock(&m_lock);
    hr.created(x0);
    os_mutex_unlock(&m_lock);
    if (on > 1) event_log("ModelUnit init", x0, 0, x29, x30);
}
PATCH_AT(0x80517880, word(0xd503237f), before, none, mirror_unit_destroy, x0, x29, x30) {
    const int on = level();
    if (!on) return;
    os_mutex_lock(&m_lock);
    hr.destroyed(x0);
    os_mutex_unlock(&m_lock);
    if (on > 1) event_log("ModelUnit destroyed", x0, 0, x29, x30);
}
static void grouped(int on, uint64_t g, uint64_t mu, int owned, uint64_t fp, uint64_t lr) {
    char name[128];
    unit_name(mu, name, sizeof name);
    os_mutex_lock(&m_lock);
    hr.grouped(g, mu, owned, name, guest_of(rq(mu)));
    os_mutex_unlock(&m_lock);
    if (on > 1) {
        char what[192];
        snprintf(what, sizeof what, "%s joins group (vtable %#llx, %s)", *name ? name : "?", (unsigned long long)guest_of(rq(mu)),
                 owned ? "owned" : "not owned");
        event_log(what, mu, g, fp, lr);
    }
}
PATCH_AT(0x80ddc350, word(0xd503237f), before, none, mirror_node_add, x0, x1, x2, x29, x30) {
    const int on = level();
    if (on) grouped(on, x0, x1, (int)(x2 & 1), x29, x30);
}
PATCH_AT(0x8051ba80, word(0x94000330), after, none, mirror_unit_make, x20, x21, x29) {
    const int on = level();
    if (on) grouped(on, x20, x21, 1, x29, 0x8051ba84);
}
PATCH_AT(0x80809e00, word(0xd503237f), before, none, mirror_group_enter, x0, x1, x29, x30) {
    const int on = level();
    if (!on) return;
    os_mutex_lock(&m_lock);
    hr.shown(x1, x0);
    os_mutex_unlock(&m_lock);
    if (on > 1) event_log("group enters scene (group, scene)", x1, x0, x29, x30);
}
PATCH_AT(0x80809a60, word(0xd503237f), before, none, mirror_group_leave, x0, x1, x29, x30) {
    const int on = level();
    if (!on) return;
    os_mutex_lock(&m_lock);
    hr.shown(x1, 0);
    os_mutex_unlock(&m_lock);
    if (on > 1) event_log("group leaves scene (group, scene)", x1, x0, x29, x30);
}
PATCH_AT(0x80809780, word(0xd503237f), before, none, mirror_group_destroy, x0, x29, x30) {
    const int on = level();
    if (!on) return;
    os_mutex_lock(&m_lock);
    hr.group_destroyed(x0);
    os_mutex_unlock(&m_lock);
    if (on > 1) event_log("group destroyed", x0, 0, x29, x30);
}

/* ---- the snapshot */

enum { kMaxGroups = 8192, kMaxNodes = 4096, kMaxInstances = 1 << 16 };
static uint64_t s_groups[kMaxGroups];
static hr_host_model s_models[kMaxNodes];
static char s_names[kMaxNodes][128];
static hr_host_placement s_inst[kMaxInstances];

/* (rows r times diag(s): column j scaled by s[j]) */
static void scaled(const float r[12], const float s[3], float out[12]) {
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++) out[i * 4 + j] = r[i * 4 + j] * (j < 3 ? s[j] : 1.0f);
}

/* (little-endian fields of a block read in one go) */
static uint64_t fq(const uint8_t *b, size_t o) { uint64_t v; memcpy(&v, b + o, 8); return v; }
static uint32_t fw(const uint8_t *b, size_t o) { uint32_t v; memcpy(&v, b + o, 4); return v; }
static uint16_t fh(const uint8_t *b, size_t o) { uint16_t v; memcpy(&v, b + o, 2); return v; }

/* (each object is read in one block, so a snapshot of a few thousand placements stays a few thousand reads) */
static uint8_t s_nodes[kMaxNodes * 0x38];
static uint64_t s_iptr[kMaxInstances];
static void snapshot_group(uint64_t g, uint32_t *ninst) {
    uint8_t G[0x250];
    if (!sread(g, G, sizeof G)) return;
    hr_host_group st;
    memset(&st, 0, sizeof st);
    st.group = g, st.scene = fq(G, 0x60);
    float s1[3], s2[3];
    memcpy(st.world, G + 0x1f8, sizeof st.world);
    memcpy(s1, G + 0x228, sizeof s1);
    memcpy(s2, G + 0x234, sizeof s2);
    for (int i = 0; i < 3; i++) st.scale[i] = s1[i] * s2[i];
    st.custom_placement = fq(G, 0x48) != 0;
    uint32_t n = fw(G, 0x10);
    const uint16_t used = fh(G, 0x248);
    if (used < n) n = used;
    if (n > kMaxNodes) n = kMaxNodes;
    const uint64_t nodes = fq(G, 0x18);
    if (!nodes || !sread(nodes, s_nodes, 0x38ull * n)) n = 0;
    uint32_t k = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *node = s_nodes + 0x38ull * i;
        const uint64_t mu = fq(node, 0);
        uint8_t M[0xb8];
        if (!mu || !sread(mu, M, sizeof M)) continue;
        hr_host_model *m = &s_models[k];
        memset(m, 0, sizeof *m);
        m->model = mu, m->node = i, m->impl = guest_of(fq(M, 0));
        m->parent = fh(node, 0x18), m->parent_bone = fh(node, 0x1a), m->node_flags = node[0x1e];
        m->scene_id = (int32_t)fw(M, 0xb0);
        unit_name(mu, s_names[k], sizeof s_names[k]);
        m->name = s_names[k];
        const uint64_t shapes = fq(M, 0xe8), bones = fq(M, 0xe0);
        if (!shapes || !sread(shapes, m->shape_bits, sizeof m->shape_bits)) memset(m->shape_bits, 0xff, sizeof m->shape_bits);
        if (!bones || !sread(bones, &m->bone_bits, 4)) m->bone_bits = ~0u;
        const int root = m->parent == 0xffff || m->parent_bone == 0xffff;
        m->placed_by_group = root && (m->node_flags & 0x10) && !st.custom_placement;
        if (m->placed_by_group) scaled(st.world, st.scale, m->world.world);
        const uint64_t X = fq(M, 0x48);
        uint8_t XB[0x28];
        if (X && sread(X, XB, sizeof XB)) {
            m->instanced = 1;
            const uint64_t arr = fq(XB, 0x10);
            m->instance_slots = fh(XB, 0x22);
            m->instances = &s_inst[*ninst];
            uint32_t ns = m->instance_slots;
            if (ns > kMaxInstances - *ninst) ns = kMaxInstances - *ninst;
            if (!arr || !sread(arr, s_iptr, 8ull * ns)) ns = 0;
            for (uint32_t j = 0; j < ns; j++) {
                uint8_t I[0x88];
                if (!s_iptr[j] || !sread(s_iptr[j], I, sizeof I) || !(fh(I, 0x86) & 0x40)) continue;
                float r[12], sc[3];
                memcpy(r, I + 0x30, sizeof r);
                memcpy(sc, I + 0x60, sizeof sc);
                scaled(r, sc, s_inst[*ninst].world);
                (*ninst)++, m->ninstances++;
            }
        }
        k++;
    }
    st.nmodels = k, st.models = s_models;
    hr.group_state(&st);
}

/* (debug.dump's present, as diag_trace.c reads it; -1: none) */
static long long dump_present(void) {
    static long long at = -2;
    if (at == -2) {
        const char *p = setting_str(SET_DBG_DUMP);
        if (!p || !*p) p = setting_str(SET_DBG_DRAWLOG);
        at = p && *p ? atoll(p) : -1;
    }
    return at;
}

/* (hr_host.c's hr_host_frame, at each present: at debug.dump's present for now. A snapshot each frame comes with hr's
   drawing of the mirror, at the snapshot point injection.md names) */
void model_mirror_frame(void) {
    if (!level() || hos_present_count != dump_present()) return;
    os_mutex_lock(&m_lock);
    uint32_t n = hr.shown_groups(s_groups, kMaxGroups), ninst = 0;
    if (n > kMaxGroups) n = kMaxGroups;
    hr.frame_begin(hos_present_count);
    for (uint32_t i = 0; i < n; i++) snapshot_group(s_groups[i], &ninst);
    hr.frame_end(1);
    os_mutex_unlock(&m_lock);
}
