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

   The calls (docs/graphics/injection.md "1b: the calls, through the vtables"): per-frame state reaches the mirror
   through the setters game logic calls on the ModelUnit (hr.model_call), not through the engine's fields. At
   model_unit_init (and again at registration, for one whose vtable changed since) each ModelUnit of the three gsys vtables (0x84c28cc8, the game's 0x84b41960, the engine:: module's
   0x84c772e0) gets a copy of its vtable whose setter slots (kSlots) hold thunks: a thunk hands the call's arguments
   to the mirror, then runs the slot's own function on the same context. The game's devirtualised copies compare the
   object's slot with the default-pointer table 0x84ca3078 and run inline only when they are equal, so with a thunk in
   the slot every caller takes the virtual call. The read slots (+0x78 the bone world matrix, +0x98, ...) keep their
   default, so their inline copies still run. model_unit_init's own +0x298 (the identity) is the first call seen.

   The stage marks: in a running frame module_calc runs three job graphs on the main thread (0x80706d3c the graph
   built from [M+0x4c8], 0x80707314 from [M+0x4d0], the tail call 0x807074b4 from [M+0x4d8]; its other runs are at
   boot). They set the stage each call is counted under: A, after A, B, after B, C, and after C from the fence on.

   The fence: the entry of frame_wait_present_acquire 0x81207a50 (main thread), the frame's next step after the calc.
   The late BaseProc step runs inside stage C, and
   the next frame's game logic starts at frame end, so here no setter runs (the census counts calls during the
   fence's work to check that). At debug.dump's frame the fence snapshots the engine's fields as a cross-check only:
   per shown group G (f_80809cb0 and f_802d0a70 read the same fields) the nodes [G+0x18] + 0x38 i for
   i < min(w[G+0x10], h[G+0x248]), each {+0 ModelUnit, h +0x18 parent node, h +0x1a parent bone, b +0x1e flags}; a root
   node with flag bit 4 gets G's 3x4 +0x1f8 times the scale G+0x228 x G+0x234 (f_802d0a70, when [G+0x48] is 0); an
   instanced ModelUnit ([mu+0x48] = X) its live instances (h[I+0x86] bit 6) I = [[X+0x10] + 8 i], i < h[X+0x22]; per
   ModelUnit the bone local records [[mu+0xf8]+0x18] + 0x60 b (scale +0x10, columns +0x20 + 0x10 j) for
   b < h[[[mu+0xf8]]+0x38], the bone visibility words [mu+0xe0] and the shape visibility words [mu+0xe8]. The mirror
   compares them with the calls' state (Mirror::check_*). The lifetime hooks hold the same lock as the snapshot, so no
   group or ModelUnit is freed while it is read. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hos.h"
#include "os.h"
#include "renderer.h"
#include "rx_nvn.h"
#include "patches.h"
#include "image_symbols.h"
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
    void (*group_cleared)(uint64_t);
    uint32_t (*shown_groups)(uint64_t *, uint32_t);
    void (*frame_begin)(int64_t);
    void (*group_state)(const hr_host_group *);
    void (*frame_end)(int);
    void (*call)(uint64_t, uint32_t, uint32_t, uint32_t, uint64_t, const float *, uint32_t);
    void (*check_begin)(void);
    void (*check_bone)(uint64_t, uint32_t, const float *, const float *, uint32_t);
    void (*check_visibility)(uint64_t, const uint32_t *, uint32_t, const uint32_t *, uint32_t);
    void (*instance)(uint64_t, uint64_t, const float *, const float *, uint32_t);
    void (*instances_commit)(uint64_t);
    void (*camera_view)(uint64_t, uint64_t, const float *, const float *, const float *, const float *);
    void (*camera_projection)(uint64_t, uint64_t, float, float, float, float, const float *);
    void (*check_camera)(uint64_t, const float *, uint64_t, const float *);
    void (*resource_model)(uint64_t, const char *, const char *);
    void (*model_resource)(uint64_t, uint64_t);
    void (*unit_info)(uint64_t, uint32_t, float, float);
    void (*unit_lod)(uint64_t, const uint8_t *, uint64_t, uint64_t, const uint32_t *);
    void (*unit_lod_coef)(uint64_t, uint32_t, uint32_t);
    void (*model_views)(uint64_t, uint32_t);
    void (*instance_shown)(uint64_t, int);
    void (*group_flags)(uint64_t, uint32_t);
    void (*group_released)(uint64_t);
    void (*model_skeleton)(uint64_t, uint64_t);
    void (*pose_record)(uint64_t, uint32_t, uint32_t, const float *, const float *);
    int (*pose_anim)(uint64_t, uint64_t);
    void (*pose_bind)(uint64_t, uint64_t);
    void (*pose_callback)(uint64_t);
    void (*blend_clear)(uint64_t);
    void (*blend_begin)(uint64_t, uint32_t, uint32_t);
    void (*blend_add)(uint64_t, float, uint64_t, uint64_t);
    void (*blend_weight)(int32_t, float);
    void (*blend_end)(uint64_t);
    void (*blend_callback)(uint64_t);
    void (*blend_apply)(uint64_t);
    int (*blend_result)(uint64_t, uint64_t);
    void (*apply_material_anim)(uint64_t, uint64_t, float);
    void (*apply_bone_visibility_anim)(uint64_t, uint64_t);
    void (*check_applied_anim)(void);
    void (*check_bone_world)(uint64_t, uint32_t, const float *);
    void (*model_view_bit0)(uint64_t, int);
    void (*walk_add)(uint64_t, uint8_t);
    void (*walk_frame)(void);
    void (*check_walk)(uint64_t, uint8_t);
    void (*check_walk_end)(void);
    void (*terrain_scene)(uint64_t, const char *);
    void (*terrain_view)(uint64_t, uint32_t, float);
    void (*terrain_centre_set)(uint64_t, uint64_t, const float *);
    void (*terrain_centre_take)(uint64_t, uint64_t);
    void (*terrain_scene_unload)(uint64_t);
    void (*camera_bind)(uint64_t, uint32_t, uint64_t, uint64_t, uint32_t);
    void (*env_set)(uint64_t, int, const char *, uint32_t, uint32_t);
    void (*env_palette)(const uint32_t *, const float *, uint32_t, const uint32_t *, const float *, uint32_t, uint32_t,
                        const float *, uint32_t);
    void (*world_param)(const char *);
    void (*probe_folder)(const char *);
    void (*shape_param)(uint64_t, uint32_t, const uint32_t *);
    void (*probe_point)(uint32_t, const float *);
    void (*instance_bake)(uint64_t, uint32_t, uint32_t, uint32_t);
    void (*bake_key)(uint64_t, int, uint64_t, uint32_t);
    void (*bake_option)(uint32_t, const char *, uint32_t);
    void (*instance_probe)(uint64_t, uint32_t);
    void (*terrain_scene_placed)(uint64_t, const float *, const char *);
    void (*hidden_boxes_input)(const hr_host_hidden_boxes *);
    void (*hidden_boxes_check)(const hr_host_hidden_boxes_result *);
    void (*stream_position)(uint32_t, const float *);
    void (*material_param)(uint64_t, uint32_t, uint32_t, const uint8_t *, uint32_t);
    void (*foliage_scene)(const char *, const char *, const char *, uint32_t);
    void (*foliage_frame)(const float *, float, const uint8_t *);
    void (*unit_seed)(uint64_t, float);
    void (*instance_seed)(uint64_t, float);
    void (*scene_clocks)(const uint8_t *);
    void (*player_wind)(const float *);
    void (*engine_block)(uint32_t, long long, const uint8_t *, uint32_t);
    void (*model_cull_flags)(uint64_t, uint32_t);
    void (*model_sphere)(uint64_t, const float *);
    void (*model_shape_flags)(uint64_t, uint32_t, uint32_t, const uint32_t *);
} hr;
static os_mutex m_lock;   /* (every hook and the snapshot: no group or ModelUnit is freed while the snapshot reads it) */

static void log_line(const char *line) { hos_log("%s", line); }

/* ---- the engine blocks' ids: one registry. Each hand-over owns [id, id + span); bind checks that no two overlap and
   every send goes through eb_checked, which drops (and names once) an id no entry holds ---- */
#include "../../../hrhost/engine_blocks.h"
static void (*eb_raw)(uint32_t, long long, const uint8_t *, uint32_t);
static int eb_registry_check(void) {
    const size_t n = sizeof s_eb / sizeof *s_eb;
    for (size_t i = 0; i < n; i++)
        for (size_t j = i + 1; j < n; j++)
            if (s_eb[i].id < s_eb[j].id + s_eb[j].span && s_eb[j].id < s_eb[i].id + s_eb[i].span) {
                hos_log("model mirror: engine blocks %#x+%#x (%s) and %#x+%#x (%s) share ids: off", s_eb[i].id, s_eb[i].span, s_eb[i].name,
                        s_eb[j].id, s_eb[j].span, s_eb[j].name);
                return 0;
            }
    return 1;
}
static void eb_checked(uint32_t id, long long present, const uint8_t *bytes, uint32_t size) {
    for (size_t i = 0; i < sizeof s_eb / sizeof *s_eb; i++)
        if (id - s_eb[i].id < s_eb[i].span) return eb_raw(id, present, bytes, size);
    static int told;
    if (told++ < 4) hos_log("model mirror: engine block %#x is in no registry entry: not sent", id);
}

static void bind(void *arg) {
    (void)arg;
    os_lib *m = hr_host_module();
    if (!m) return;
    void **want[] = {(void **)&hr.log_to, (void **)&hr.created, (void **)&hr.destroyed, (void **)&hr.grouped, (void **)&hr.shown,
                     (void **)&hr.group_destroyed, (void **)&hr.shown_groups, (void **)&hr.frame_begin, (void **)&hr.group_state,
                     (void **)&hr.frame_end, (void **)&hr.call, (void **)&hr.check_begin, (void **)&hr.check_bone,
                     (void **)&hr.check_visibility, (void **)&hr.instance, (void **)&hr.instances_commit,
                     (void **)&hr.camera_view, (void **)&hr.camera_projection, (void **)&hr.check_camera,
                     (void **)&hr.resource_model, (void **)&hr.model_resource, (void **)&hr.unit_info, (void **)&hr.unit_lod, (void **)&hr.unit_lod_coef,
                     (void **)&hr.model_views, (void **)&hr.instance_shown, (void **)&hr.group_flags, (void **)&hr.group_released,
                     (void **)&hr.model_skeleton, (void **)&hr.pose_record, (void **)&hr.pose_anim, (void **)&hr.pose_bind, (void **)&hr.pose_callback, (void **)&hr.blend_clear, (void **)&hr.blend_begin, 
                     (void **)&hr.blend_add, (void **)&hr.blend_weight, (void **)&hr.blend_end, (void **)&hr.blend_callback, 
                     (void **)&hr.blend_apply, (void **)&hr.blend_result, (void **)&hr.apply_material_anim, (void **)&hr.apply_bone_visibility_anim, (void **)&hr.check_applied_anim,
                     
                     (void **)&hr.check_bone_world,
                     (void **)&hr.model_view_bit0, (void **)&hr.walk_add, (void **)&hr.walk_frame, (void **)&hr.check_walk,
                     (void **)&hr.check_walk_end, (void **)&hr.terrain_scene, (void **)&hr.terrain_view,
                     (void **)&hr.terrain_centre_set, (void **)&hr.terrain_centre_take, (void **)&hr.terrain_scene_unload,
                     (void **)&hr.camera_bind, (void **)&hr.env_set, (void **)&hr.env_palette,
                     (void **)&hr.world_param, (void **)&hr.probe_folder,
                     (void **)&hr.shape_param, (void **)&hr.probe_point, (void **)&hr.instance_bake, (void **)&hr.bake_key, (void **)&hr.bake_option, (void **)&hr.instance_probe, (void **)&hr.terrain_scene_placed, (void **)&hr.hidden_boxes_input, (void **)&hr.hidden_boxes_check, (void **)&hr.stream_position,
                     (void **)&hr.material_param, (void **)&hr.foliage_scene, (void **)&hr.foliage_frame,
                     (void **)&hr.unit_seed, (void **)&hr.instance_seed, (void **)&hr.scene_clocks, (void **)&hr.player_wind, (void **)&hr.engine_block, (void **)&hr.model_cull_flags, (void **)&hr.model_sphere, (void **)&hr.model_shape_flags, (void **)&hr.group_cleared};
    const char *names[] = {"hr_host_mirror_log", "hr_host_model_created", "hr_host_model_destroyed", "hr_host_model_grouped",
                           "hr_host_group_shown", "hr_host_group_destroyed", "hr_host_shown_groups", "hr_host_frame_begin",
                           "hr_host_group_state", "hr_host_frame_end", "hr_host_model_call", "hr_host_check_begin",
                           "hr_host_check_bone", "hr_host_check_visibility", "hr_host_instance", "hr_host_instances_commit",
                           "hr_host_camera_view", "hr_host_camera_projection", "hr_host_check_camera",
                           "hr_host_resource_model", "hr_host_model_resource", "hr_host_unit_info", "hr_host_unit_lod", "hr_host_unit_lod_coef",
                           "hr_host_model_views", "hr_host_instance_shown", "hr_host_group_flags", "hr_host_group_released",
                           "hr_host_model_skeleton", "hr_host_pose_record", "hr_host_pose_anim", "hr_host_pose_bind", "hr_host_pose_callback", "hr_host_blend_clear", "hr_host_blend_begin", 
                           "hr_host_blend_add", "hr_host_blend_weight", "hr_host_blend_end", "hr_host_blend_callback", 
                           "hr_host_blend_apply", "hr_host_blend_result", "hr_host_apply_material_anim", "hr_host_apply_bone_visibility_anim", "hr_host_check_applied_anim",
                           
                           "hr_host_check_bone_world",
                           "hr_host_model_view_bit0", "hr_host_walk_add", "hr_host_walk_frame", "hr_host_check_walk",
                           "hr_host_check_walk_end", "hr_host_terrain_scene", "hr_host_terrain_view",
                           "hr_host_terrain_centre_set", "hr_host_terrain_centre_take", "hr_host_terrain_scene_unload",
                           "hr_host_camera_bind", "hr_host_env_set", "hr_host_env_palette",
                           "hr_host_world_param", "hr_host_probe_folder",
                           "hr_host_shape_param", "hr_host_probe_point", "hr_host_instance_bake", "hr_host_bake_key", "hr_host_bake_option", "hr_host_instance_probe", "hr_host_terrain_scene_placed", "hr_host_hidden_boxes_input", "hr_host_hidden_boxes_check", "hr_host_stream_position",
                           "hr_host_material_param", "hr_host_foliage_scene", "hr_host_foliage_frame",
                           "hr_host_unit_seed", "hr_host_instance_seed", "hr_host_scene_clocks", "hr_host_player_wind", "hr_host_engine_block", "hr_host_model_cull_flags", "hr_host_model_sphere", "hr_host_model_shape_flags", "hr_host_group_cleared"};
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (!(*want[i] = os_lib_sym(m, names[i]))) {
            hos_log("model mirror: the module lacks %s: off", names[i]);
            hr.frame_end = NULL;
            return;
        }
    hr.log_to(log_line);
    if (!eb_registry_check()) {
        hr.frame_end = NULL;
        return;
    }
    eb_raw = hr.engine_block, hr.engine_block = eb_checked;   /* (every send checked against the registry) */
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


/* ---- the calls: thunks in a copy of the ModelUnit's vtable */

/* (the setter slots wrapped; the read slots are left alone) */
static const uint32_t kSlots[] = {0x50, 0x58, 0x60, 0x70, 0x80, 0x90, 0xb8, 0xf8, 0x108, 0x118, 0x128, 0x138, 0x148,
                                  0x158, 0x168, 0x178, 0x188, 0x198, 0x1a0, 0x1a8, 0x1c8, 0x298};
enum { kNSlots = sizeof kSlots / sizeof *kSlots, kVtBytes = 0x340 /* (-0x10 .. +0x330: 102 slots) */ };
static const uint64_t kVtables[] = {0x84c28cc8, 0x84b41960, 0x84c772e0};
enum { kNVt = sizeof kVtables / sizeof *kVtables };
static struct {
    uint64_t orig;      /* (the original address point: a host pointer into the relocated image) */
    uint64_t *copy;     /* (the copy's address point) */
} s_vt[kNVt];

/* (the census: calls per slot, per thread, per stage) */
enum { kStages = 7, kThreads = 48 };
static const char *const kStageNames[kStages] = {"before A", "A", "after A", "B", "after B", "C", "after C"};
static volatile int s_stage;   /* (index into kStageNames; set on the main thread) */
static volatile int s_fencing;  /* (the fence's work is running) */
static uint32_t s_census[kNSlots][kThreads][kStages];
static uint32_t s_census_fencing;
static char s_tnames[kThreads][40];
static int s_ntnames;
static os_mutex s_tlock;
static __thread int t_thread = -1;
static int thread_index(void) {
    if (t_thread >= 0) return t_thread;
    HosThread *th = hos_self();
    const char *name = th ? hos_thread_name(th) : "?";
    os_mutex_lock(&s_tlock);
    int i = 0;
    for (; i < s_ntnames && strcmp(s_tnames[i], name); i++) {}
    if (i == s_ntnames && s_ntnames < kThreads - 1) snprintf(s_tnames[s_ntnames++], sizeof s_tnames[0], "%s", name);
    if (i >= s_ntnames) i = kThreads - 1, snprintf(s_tnames[i], sizeof s_tnames[0], "(other)");
    os_mutex_unlock(&s_tlock);
    return t_thread = i;
}

static float s0_of(const Ctx *c) {
    float f;
    memcpy(&f, &c->vreg[0][0], 4);
    return f;
}
/* (the kWorld calls by return address: which game-logic code places models) */
enum { kCallers = 128 };
static uint64_t s_wc_lr[kCallers];
static uint32_t s_wc_n[kCallers];
static void world_caller(uint64_t lr) {
    for (uint32_t h = (uint32_t)(lr >> 2) * 2654435761u >> 25, i = 0; i < kCallers; i++, h = (h + 1) & (kCallers - 1)) {
        uint64_t cur = __atomic_load_n(&s_wc_lr[h], __ATOMIC_RELAXED);
        if (!cur && __atomic_compare_exchange_n(&s_wc_lr[h], &cur, lr, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) cur = lr;
        if (cur == lr) {
            __atomic_add_fetch(&s_wc_n[h], 1, __ATOMIC_RELAXED);
            return;
        }
    }
}
/* (the call's arguments as the mirror takes them; the pointers are the call's own, which the slot's function reads) */
static void record(Ctx *c, int k) {
    const uint32_t slot = kSlots[k];
    const uint64_t mu = c->x[0];
    uint32_t a = (uint32_t)c->x[1], b = 0, n = 0;
    uint64_t other = 0;
    float v[15];
    switch (slot) {
    case 0x50: memcpy(v, GP(c->x[1]), 48), memcpy(v + 12, GP(c->x[2]), 12), n = 15, a = (uint32_t)c->x[3]; break;
    case 0x58: case 0x70: memcpy(v, GP(c->x[1]), 48), n = 12, a = (uint32_t)c->x[2]; break;
    case 0x60: memcpy(v, GP(c->x[1]), 12), n = 3, a = (uint32_t)c->x[2]; break;
    case 0x80: case 0xb8: case 0x1a0: break;
    case 0x90: case 0x1c8: b = (uint32_t)c->x[2]; break;
    case 0xf8: b = (uint32_t)c->x[2], v[0] = (float)(c->x[3] & 1), n = 1; break;
    case 0x108: case 0x118: b = (uint32_t)c->x[2], memcpy(v, &c->x[3], 4), n = 1; break;
    case 0x128: case 0x198: b = (uint32_t)c->x[2], v[0] = s0_of(c), n = 1; break;
    case 0x138: b = (uint32_t)c->x[2], memcpy(v, GP(c->x[3]), 8), n = 2; break;
    case 0x148: case 0x178: b = (uint32_t)c->x[2], memcpy(v, GP(c->x[3]), 12), n = 3; break;
    case 0x158: case 0x168: b = (uint32_t)c->x[2], memcpy(v, GP(c->x[3]), 16), n = 4; break;
    case 0x188: b = (uint32_t)c->x[2], v[0] = s0_of(c), memcpy(v + 1, GP(c->x[3]), 8), memcpy(v + 3, GP(c->x[4]), 8), n = 5; break;
    case 0x1a8: other = c->x[2], b = (uint32_t)c->x[3]; break;
    case 0x298: memcpy(v, GP(c->x[1]), 48), memcpy(v + 12, GP(c->x[2]), 12), n = 15, a = 0; break;
    }
    hr.call(mu, slot, a, b, other, v, n);
    if (slot == 0x298) world_caller(guest_of(c->x[30]));
    __atomic_add_fetch(&s_census[k][thread_index()][s_stage], 1, __ATOMIC_RELAXED);
    if (s_fencing) __atomic_add_fetch(&s_census_fencing, 1, __ATOMIC_RELAXED);
}
/* (the slot's own function: the original vtable's, found by the copy the object holds) */
static void call_orig(Ctx *c, int k) {
    const uint64_t vt = G64(c->x[0]);
    for (int i = 0; i < kNVt; i++)
        if (s_vt[i].copy && (uint64_t)(uintptr_t)s_vt[i].copy == vt) {
            ((A64Fn)(uintptr_t)((const uint64_t *)(uintptr_t)s_vt[i].orig)[kSlots[k] / 8])(c);
            return;
        }
    hos_fatal(NULL, "model mirror: a thunk for slot %#x reached with vtable %#llx", kSlots[k], (unsigned long long)vt);
}
#define THUNK(k) \
    static void thunk_##k(Ctx *A64_NOESC c) { record(c, k); call_orig(c, k); }
THUNK(0) THUNK(1) THUNK(2) THUNK(3) THUNK(4) THUNK(5) THUNK(6) THUNK(7) THUNK(8) THUNK(9) THUNK(10) THUNK(11) THUNK(12)
THUNK(13) THUNK(14) THUNK(15) THUNK(16) THUNK(17) THUNK(18) THUNK(19) THUNK(20) THUNK(21)
static const A64Fn kThunks[kNSlots] = {thunk_0, thunk_1, thunk_2, thunk_3, thunk_4, thunk_5, thunk_6, thunk_7, thunk_8,
                                       thunk_9, thunk_10, thunk_11, thunk_12, thunk_13, thunk_14, thunk_15, thunk_16,
                                       thunk_17, thunk_18, thunk_19, thunk_20, thunk_21};

/* (under m_lock: the ModelUnit's vtable swapped for its copy with the thunks; 1 when it holds one now) */
static uint64_t s_wrapped, s_unwrapped;
static int wrap(uint64_t mu) {
    const uint64_t vt = rq(mu);
    if (!vt) return 0;
    const uint64_t g = guest_of(vt);
    for (int i = 0; i < kNVt; i++) {
        if (s_vt[i].copy && vt == (uint64_t)(uintptr_t)s_vt[i].copy) return 1;
        if (g != kVtables[i]) continue;
        if (!s_vt[i].copy) {
            uint64_t *mem = malloc(kVtBytes);
            memcpy(mem, (const uint8_t *)(uintptr_t)vt - 0x10, kVtBytes);
            uint64_t *ap = mem + 2;
            for (int k = 0; k < kNSlots; k++) ap[kSlots[k] / 8] = (uint64_t)(uintptr_t)kThunks[k];
            s_vt[i].orig = vt, s_vt[i].copy = ap;
        }
        __atomic_store_n((uint64_t *)GP(mu), (uint64_t)(uintptr_t)s_vt[i].copy, __ATOMIC_RELEASE);
        s_wrapped++;
        return 1;
    }
    s_unwrapped++;
    return 0;
}

/* (the class of a ModelUnit: its vtable's guest address, the original's for a copy) */
static uint64_t impl_of(uint64_t vt) {
    for (int i = 0; i < kNVt; i++)
        if (s_vt[i].copy && vt == (uint64_t)(uintptr_t)s_vt[i].copy) return kVtables[i];
    return guest_of(vt);
}

static void census_log(void) {
    for (int i = 0; i < kCallers; i++)
        if (s_wc_lr[i]) hos_log("model mirror:   world calls (+0x298) returning to %#llx: %u", (unsigned long long)s_wc_lr[i], s_wc_n[i]);
    hos_log("model mirror: calls by slot, thread and stage (the stage marks are module_calc's job graph runs; %u calls "
            "arrived during the fence's work); %llu ModelUnits wrapped, %llu of other classes not",
            s_census_fencing, (unsigned long long)s_wrapped, (unsigned long long)s_unwrapped);
    for (int k = 0; k < kNSlots; k++)
        for (int t = 0; t < kThreads; t++) {
            char line[256];
            int n = 0, any = 0;
            n += snprintf(line + n, sizeof line - n, "model mirror:   slot +%#x on %s:", kSlots[k], s_tnames[t]);
            for (int st = 0; st < kStages; st++)
                if (s_census[k][t][st]) any = 1, n += snprintf(line + n, sizeof line - n, " %s %u", kStageNames[st], s_census[k][t][st]);
            if (any) hos_log("%s", line);
        }
}

/* ---- the model setup ports' inputs (hr/port/model: shape_item_create / shape_item_init / instance_setup_path_flags):
   per live unit, kept from its setup and sent as engine block EB_MODEL_SETUP_IN at the dump present's fence, one
   struct model_setup_rec each:
   - model_unit_init 0x8051c740 (x0 unit, x1 the init record R): b[R+0x1a], b[R+0x1b], [R+0x20] != 0 and its
     InstancingBlock {w+0, b+4, b+6};
   - shape_item_init 0x80511fd0 (x1 unit, w2 index k): b[[unit+0x100] + 0x70·k + 0xd] (the entry byte; stride: the
     umaddl at 0x8051205c with w10 = 0x70);
   - model_instance_setup at 0x80514dc0 (after the material loop, entering the occluder fragment; x19 the model, x25 its
     ModelUnit cast, setup = [x29-0x38]): w[setup+0x190], [sp+0x20] bit 0 (record_bit9_set), the info Q = [[x19+0x78]+
     0x18] records' flags h[[Q+0x18] + 0xc·i + 8], i < w[Q+0x10], and S = [[x25+0xd8]+0x60] (the unit's owner: its name
     is the actor's, e.g. "Animal_Cucco"): w[S+0x3dc] (the overrides' hash) and the C string at [S+0x3d0] (their name).
   The unit is the key (x25 for the setup; ModelUnits cast to themselves). The bfres user data is file data, not sent */
enum { kMsSlots = 16384, kMsRecords = 64, kMsShapes = 128 };
struct model_setup_rec {
    uint64_t unit;
    uint8_t init_seen, view_lists, unk_1b, has_instancing;
    int32_t inst_count;
    uint8_t inst_flags, inst_unk6, setup_seen, record_bit9_set;
    uint32_t setup_190, scene_hash;
    uint16_t n_records, n_shapes;
    char scene_name[64];
    uint16_t record_flags[kMsRecords];
    uint8_t entry_0d[kMsShapes];
};
static struct model_setup_rec s_ms[kMsSlots];
static os_mutex s_ms_lock;
static uint32_t s_ms_live;
/* (the slot of unit, made when `make`; 1 marks a freed slot (probing passes it)) */
static struct model_setup_rec *ms_slot(uint64_t unit, int make) {
    uint32_t h = (uint32_t)((unit >> 4) * 0x9e3779b1u) % kMsSlots;
    struct model_setup_rec *free_at = 0;
    for (uint32_t n = 0; n < kMsSlots; n++, h = (h + 1) % kMsSlots) {
        struct model_setup_rec *r = &s_ms[h];
        if (r->unit == unit) return r;
        if (r->unit == 1 && !free_at) free_at = r;
        if (r->unit == 0) {
            if (!make) return 0;
            if (!free_at) free_at = r;
            break;
        }
    }
    if (!make || !free_at) return 0;
    memset(free_at, 0, sizeof *free_at);
    free_at->unit = unit;
    s_ms_live++;
    return free_at;
}
static void mc_forget(uint64_t unit);
static void ms_forget(uint64_t unit) {
    os_mutex_lock(&s_ms_lock);
    struct model_setup_rec *r = ms_slot(unit, 0);
    if (r) r->unit = 1, s_ms_live--;
    os_mutex_unlock(&s_ms_lock);
    mc_forget(unit);
}
/* ---- the cascade setup's inputs (ModelSetupInputs::cascade; hr/port/model/instance_setup_tail.h step 4 and f_80513080,
   cascade_mask.h, shape_pass_bits.h): per unit, taken at model_instance_setup 0x8051502c (ldrb w8, [x9, #0xe20]; not a
   branch target: 0x80515028 is), x9 the env ([sp+0x48]), x19 the unit, x22 Q = [[unit+0x78]+0x18], x29 the frame:
     b[unit+0xf0] (the view count, vfunc +0x228's), [env+0xe20] bit 1, q = [env+0xb30]: b+0x20, w+0x24, f+0x28 / +0x2c
     + 0x14 k (k < 4), b+0x8a; the box [x29-0x20] (6 floats, vfunc +0x2f0's); w[Q+0x88]; [unit+0x60] != unit+0x68 and
     its 16 bytes; per shape record k < h[unit+0xf4]: [[unit+0x100] + 0x70 k + 0x38] x, y, z, +0x10 r; the set
     E = [unit+0x38]: b+0x21, w+0x1c materials, b+0x20 the view entries' stride; per material k (0x14 bytes at
     [E+8]): +0, +4, +8, +0xe, +0x10, +0x12 and b[[[M]+0x88]+0x15b], M the unit's material k ([[unit+0x110] + 8k], else
     unit+0x108 + 0x80k); per (material k, view v < the view count): the entry [E+0x10] + 12 (stride k + v) +0, +4,
     +5, +8; per item i < h[unit+0xf4]: h[[[unit+0x158] + 8i] + 0x22].
   Call results, cached as the engine's calls returned them: vfunc +0x238 (unit, k, 0, 0)'s w0 at model_cascade_mask_build
   0x805102dc (x19 the unit, w21 k; made only when the env bit is set and the gates pass), the view parameter (unit, k, v)'s s0
   at model_shape_pass_bits_build 0x8051f8e0, after the join B58 0x8051f8dc of the vfunc +0x190 call and the inlined
   default f_80d12740 (x19 the unit, w21 k, w22 v; every path's value)). Sent at the compared present's fence: EB_MODEL_CASCADE_SETUP the setup's values,
   EB_MODEL_CASCADE_NOW every field re-read from the same addresses (env, unit, set) but the box and the call results
   (the setup's kept). struct mc_rec each, the counts the true ones (the arrays capped) */
enum { kMcSlots = 2048 };   /* (struct mc_rec and its caps: hrhost/engine_blocks.h) */
static struct mc_rec s_mc[kMcSlots];
static os_mutex s_mc_lock;
static uint32_t s_mc_full;
static struct mc_rec *mc_slot(uint64_t unit, int make) {
    uint32_t h = (uint32_t)((unit >> 4) * 0x9e3779b1u) % kMcSlots;
    struct mc_rec *free_at = 0;
    for (uint32_t n = 0; n < kMcSlots; n++, h = (h + 1) % kMcSlots) {
        struct mc_rec *r = &s_mc[h];
        if (r->unit == unit) return r;
        if (r->unit == 1 && !free_at) free_at = r;
        if (r->unit == 0) { if (!free_at) free_at = r; break; }
    }
    if (!make || !free_at) { if (make) s_mc_full++; return 0; }
    memset(free_at, 0, sizeof *free_at);
    free_at->unit = unit;
    return free_at;
}
/* (every field but the box and the call results, from unit and env) */
static void mc_read(struct mc_rec *r, uint64_t U, uint64_t env) {
    uint8_t b = 0;
    sread(U + 0xf0, &r->view_count, 1);
    r->env = env;
    if (env && sread(env + 0xe20, &b, 1)) r->env_cascades = b >> 1 & 1;
    const uint64_t q = env ? rq(env + 0xb30) : 0;
    if (q) {
        sread(q + 0x20, &r->q_unk_20, 1), sread(q + 0x8a, &r->q_flags_8a, 1), sread(q + 0x24, &r->q_flags, 4);
        for (int k = 0; k < 4; k++) sread(q + 0x28 + 0x14 * k, &r->q_min_extent[k], 4), sread(q + 0x2c + 0x14 * k, &r->q_min_ratio[k], 4);
    }
    const uint64_t L = rq(U + 0x78), Q = L ? rq(L + 0x18) : 0;
    if (Q) sread(Q + 0x88, &r->info_flags, 4);
    const uint64_t sp = rq(U + 0x60);
    r->sphere_override = sp != U + 0x68;
    if (sp) sread(sp, r->override_sphere, 16);
    sread(U + 0xf4, &r->n_shape, 2);
    r->n_item = r->n_shape;
    const uint64_t recs = rq(U + 0x100), items = rq(U + 0x158);
    for (uint32_t k = 0; recs && k < r->n_shape && k < kMcShape; k++) {
        const uint64_t ws = rq(recs + 0x70ull * k + 0x38);
        if (ws) sread(ws, r->shape_spheres[k], 12), sread(ws + 0x10, &r->shape_spheres[k][3], 4);
    }
    for (uint32_t i = 0; items && i < r->n_item && i < kMcItem; i++) {
        const uint64_t it = rq(items + 8ull * i);
        if (it) sread(it + 0x22, &r->item_22[i], 2);
    }
    const uint64_t E = rq(U + 0x38);
    if (!E) return;
    uint32_t nm = 0;
    sread(E + 0x30, &r->set_30, 1), sread(E + 0x21, &r->set_flags, 1), sread(E + 0x1c, &nm, 4), sread(E + 0x20, &r->view_stride, 1);
    r->n_mat = (uint16_t)nm;
    const uint64_t ma = rq(E + 8), va = rq(E + 0x10), mp = rq(U + 0x110);
    for (uint32_t k = 0; k < nm && k < kMcMat; k++) {
        uint8_t m[0x14];
        if (ma && sread(ma + 0x14ull * k, m, sizeof m)) {
            memcpy(&r->mat[k].state, m, 4), memcpy(&r->mat[k].flags, m + 4, 4), memcpy(&r->mat[k].pass_bits, m + 8, 4);
            memcpy(&r->mat[k].pass_flags, m + 0xe, 2), r->mat[k].state_class = m[0x10], r->mat[k].cascade_mask = m[0x12];
        }
        const uint64_t M = mp ? rq(mp + 8ull * k) : (rq(U + 0x108) ? rq(U + 0x108) + 0x80ull * k : 0), sh   /* ([U+0x108] a pointer: f_80d12740 0x80d12768) */ = M ? rq(M) : 0, res = sh ? rq(sh + 0x88) : 0;
        if (res) sread(res + 0x15b, &r->mat[k].res_15b, 1);
        for (uint32_t v = 0; va && v < r->view_count && v < kMcView; v++) {
            uint8_t e[12];
            if (!sread(va + 12ull * ((uint32_t)r->view_stride * k + v), e, sizeof e)) continue;
            memcpy(&r->view[k][v].flags, e, 4), r->view[k][v].draw_flags = e[4], r->view[k][v].cast_bits = e[5];
            memcpy(&r->view[k][v].pass_bits, e + 8, 4);
        }
    }
}
PATCH_AT(0x8051502c, word(0x39788128), before, none, mirror_cascade_setup, x9, x19, x29) {
    if (!level() || !hr.engine_block || !x19) return;
    os_mutex_lock(&s_mc_lock);
    struct mc_rec *r = mc_slot(x19, 1);
    if (r) {   /* (a second setup of the unit starts over: its calls come again after this) */
        memset(r, 0, sizeof *r);
        r->unit = x19, r->given = 1;
        mc_read(r, x19, x9);
        sread(x29 - 0x20, r->box, 24);
    }
    os_mutex_unlock(&s_mc_lock);
}
PATCH_AT(0x805102dc, word(0xf9401e68), before, none, mirror_cascade_vf0, x19, w21, w0) {
    if (!level() || !hr.engine_block) return;
    os_mutex_lock(&s_mc_lock);
    struct mc_rec *r = mc_slot(x19, 0);
    if (r && w21 < kMcMat) r->mat[w21].view_flag0 = w0, r->vf0_seen |= 1ull << w21;
    os_mutex_unlock(&s_mc_lock);
}
static _Thread_local uint64_t s_fin_unit;   /* (the unit of f_80513080's call from model_instance_setup, during it) */
/* (only during that call: model_shape_pass_bits_build has 4 callers, and a later call (the cull's rebuild) would overwrite
   the setup's value) */
PATCH_AT(0x8051f8e0, word(0x79000b1f), before, none, mirror_cascade_vparam, x19, w21, w22, s0) {
    if (!level() || !hr.engine_block || !x19 || s_fin_unit != x19) return;
    os_mutex_lock(&s_mc_lock);
    struct mc_rec *r = mc_slot(x19, 0);
    if (r && w21 < kMcMat && w22 < kMcView) r->view_param[w21][w22] = s0, r->vp_seen |= 1ull << w21;
    os_mutex_unlock(&s_mc_lock);
}
/* (step 3's check value: the view entries as f_80513080 (model_instance_setup_finish; x0, x1 the unit, E = [unit+0x38])
   leaves them, for its call from model_instance_setup (bl at 0x80515068): the unit kept at that call, the entries read at
   0x805131bc (the epilogue's second restore: x19 is the caller's from 0x805131b8 on, 0x805131b8 is block B17's start)
   into the unit's struct mc_rec fin (sent with it, 0x23000 / 0x23100). The cull's prepare rebuilds them later
   (model_shape_pass_bits_build on the set's rebuild flag), so the cull's reads are not this output) */
PATCH_AT(0x80515068, word(0x97fff806), before, none, mirror_setup_finish_call, x1) {
    s_fin_unit = level() && hr.engine_block ? x1 : 0;
}
PATCH_AT(0x805131bc, word(0xa94257f6), before, none, mirror_setup_finish_exit) {
    const uint64_t U = s_fin_unit;
    s_fin_unit = 0;
    if (!U) return;
    const uint64_t E = rq(U + 0x38), va = E ? rq(E + 0x10) : 0;
    uint32_t nm = 0;
    uint8_t stride = 0, vc = 0;
    if (!va) return;
    sread(E + 0x1c, &nm, 4), sread(E + 0x20, &stride, 1), sread(U + 0xf0, &vc, 1);
    os_mutex_lock(&s_mc_lock);
    struct mc_rec *r = mc_slot(U, 0);
    if (r) {
        memset(r->fin, 0, sizeof r->fin);
        for (uint32_t k = 0; k < nm && k < kMcMat; k++)
            for (uint32_t v = 0; v < vc && v < kMcView; v++) {
                uint8_t e[12];
                if (!sread(va + 12ull * ((uint32_t)stride * k + v), e, sizeof e)) continue;
                r->fin[k][v].e4 = e[4], r->fin[k][v].e5 = e[5], memcpy(&r->fin[k][v].e8, e + 8, 4);
            }
        r->fin_seen = 1;
    }
    os_mutex_unlock(&s_mc_lock);
}
static void mc_forget(uint64_t unit) {
    os_mutex_lock(&s_mc_lock);
    struct mc_rec *r = mc_slot(unit, 0);
    if (r) r->unit = 1;
    os_mutex_unlock(&s_mc_lock);
}
static void mc_send(void) {
    if (!hr.engine_block) return;
    static struct mc_rec out[kMcSlots], now[kMcSlots];
    uint32_t n = 0;
    os_mutex_lock(&s_mc_lock);
    for (uint32_t i = 0; i < kMcSlots; i++) {
        if (s_mc[i].unit <= 1 || !s_mc[i].given) continue;
        out[n] = s_mc[i];
        struct mc_rec *w = &now[n];
        memset(w, 0, sizeof *w);
        w->unit = s_mc[i].unit, w->given = 1, w->vf0_seen = s_mc[i].vf0_seen, w->vp_seen = s_mc[i].vp_seen;
        mc_read(w, s_mc[i].unit, s_mc[i].env);
        memcpy(w->box, s_mc[i].box, sizeof w->box);
        for (int k = 0; k < kMcMat; k++) w->mat[k].view_flag0 = s_mc[i].mat[k].view_flag0;
        memcpy(w->view_param, s_mc[i].view_param, sizeof w->view_param);
        w->fin_seen = s_mc[i].fin_seen, memcpy(w->fin, s_mc[i].fin, sizeof w->fin);   /* (the setup's output: kept, not re-read) */
        n++;
    }
    os_mutex_unlock(&s_mc_lock);
    hr.engine_block(EB_MODEL_CASCADE_SETUP, hos_present_count, (const uint8_t *)out, n * (uint32_t)sizeof *out);
    hr.engine_block(EB_MODEL_CASCADE_NOW, hos_present_count, (const uint8_t *)now, n * (uint32_t)sizeof *now);
    hos_log("model mirror: cascade setup inputs: %u units (record %u bytes)%s at present %lld", n, (uint32_t)sizeof *out,
            s_mc_full ? ", the table was full for some" : "", (long long)hos_present_count);
}
static void ms_send(void) {
    if (!hr.engine_block) return;
    os_mutex_lock(&s_ms_lock);
    static struct model_setup_rec out[kMsSlots];
    uint32_t n = 0;
    for (uint32_t i = 0; i < kMsSlots; i++)
        if (s_ms[i].unit > 1) out[n++] = s_ms[i];
    os_mutex_unlock(&s_ms_lock);
    hr.engine_block(EB_MODEL_SETUP_IN, hos_present_count, (const uint8_t *)out, n * (uint32_t)sizeof *out);
    hos_log("model mirror: model setup inputs: %u units at present %lld", n, (long long)hos_present_count);
}
PATCH_AT(0x80511fd0, word(0xd503237f), before, none, mirror_setup_shape_entry, x1, w2) {
    if (!level() || !x1) return;
    const uint32_t k = w2 & 0xffff;
    uint8_t b = 0;
    const uint64_t E = rq(x1 + 0x100);
    if (!E || !sread(E + 0x70ull * k + 0xd, &b, 1)) return;
    os_mutex_lock(&s_ms_lock);
    struct model_setup_rec *r = ms_slot(x1, 1);
    if (r && k < kMsShapes) {
        r->entry_0d[k] = b;
        if (k + 1 > r->n_shapes) r->n_shapes = (uint16_t)(k + 1);
    }
    os_mutex_unlock(&s_ms_lock);
}
PATCH_AT(0x80514dc0, word(0xaa1903e0), before, none, mirror_setup_occluder_inputs, x19, x25, x29, sp) {
    if (!level() || !x25) return;
    const uint64_t setup = rq(x29 - 0x38), Q = rq(rq(x19 + 0x78) + 0x18), S = rq(rq(x25 + 0xd8) + 0x60);
    uint32_t w190 = 0, hash = 0, nrec = 0;
    uint8_t bit9 = 0;
    char name[64] = {0};
    if (setup) sread(setup + 0x190, &w190, 4);
    sread(sp + 0x20, &bit9, 1);
    if (S) {
        sread(S + 0x3dc, &hash, 4);
        const uint64_t p = rq(S + 0x3d0);
        if (p) for (int i = 0; i < 63 && sread(p + i, &name[i], 1) && name[i]; i++) {}
        name[63] = 0;
    }
    uint16_t flags[kMsRecords];
    if (Q) sread(Q + 0x10, &nrec, 4);
    if (nrec > kMsRecords) nrec = kMsRecords;
    const uint64_t recs = Q ? rq(Q + 0x18) : 0;
    for (uint32_t i = 0; i < nrec; i++) {
        flags[i] = 0;
        if (recs) sread(recs + 0xcull * i + 8, &flags[i], 2);
    }
    os_mutex_lock(&s_ms_lock);
    struct model_setup_rec *r = ms_slot(x25, 1);
    if (r) {
        r->setup_seen = 1, r->setup_190 = w190, r->record_bit9_set = bit9 & 1, r->scene_hash = hash, r->n_records = (uint16_t)nrec;
        memcpy(r->scene_name, name, sizeof name), memcpy(r->record_flags, flags, 2 * nrec);
    }
    os_mutex_unlock(&s_ms_lock);
}

/* ---- the lifetime hooks */

PATCH_AT(0x8051c740, word(0xd503237f), before, none, mirror_unit_init, x0, x1, x29, x30) {
    const int on = level();
    if (!on) return;
    os_mutex_lock(&m_lock);
    hr.created(x0);
    hr.model_resource(x0, rq(x1));   /* (the init record's +0: the bfres model the unit is made from) */
    wrap(x0);   /* (at initialisation: the calls from the first on, before it joins a group) */
    os_mutex_unlock(&m_lock);
    {   /* (the setup ports' init record fields, model_setup_rec) */
        uint8_t b1a = 0, b1b = 0, iflags = 0, iunk6 = 0;
        int32_t icount = 0;
        sread(x1 + 0x1a, &b1a, 1), sread(x1 + 0x1b, &b1b, 1);
        const uint64_t I = rq(x1 + 0x20);
        if (I) sread(I, &icount, 4), sread(I + 4, &iflags, 1), sread(I + 6, &iunk6, 1);
        os_mutex_lock(&s_ms_lock);
        struct model_setup_rec *r = ms_slot(x0, 1);
        if (r) r->init_seen = 1, r->view_lists = b1a, r->unk_1b = b1b, r->has_instancing = I != 0, r->inst_count = icount, r->inst_flags = iflags, r->inst_unk6 = iunk6;
        os_mutex_unlock(&s_ms_lock);
    }
    if (on > 1) event_log("ModelUnit init", x0, 0, x29, x30);
}
PATCH_AT(0x80517880, word(0xd503237f), before, none, mirror_unit_destroy, x0, x29, x30) {
    const int on = level();
    if (!on) return;
    os_mutex_lock(&m_lock);
    hr.destroyed(x0);
    os_mutex_unlock(&m_lock);
    ms_forget(x0);
    if (on > 1) event_log("ModelUnit destroyed", x0, 0, x29, x30);
}
static void grouped(int on, uint64_t g, uint64_t mu, int owned, uint64_t fp, uint64_t lr) {
    char name[128];
    unit_name(mu, name, sizeof name);
    os_mutex_lock(&m_lock);
    hr.grouped(g, mu, owned, name, impl_of(rq(mu)));
    if (hr.model_skeleton) hr.model_skeleton(mu, rq(mu + 0xf8));   /* (SK: the pose writers name the skeleton, not the unit) */
    {   /* (debug.watch roots $carr1..$carr4: the first four units named *Carriage* as they join a group (right after their
           creation), for the writer of their view word w[mu+8]) */
        static int carr;
        if (carr < 4 && strstr(name, "Carriage")) {
            char root[8];
            snprintf(root, sizeof root, "carr%d", ++carr);
            texwatch_root_set(root, mu);
            hos_log("model mirror: $%s = %s unit %#llx (group %#llx) word %#x at present %lld", root, name, (unsigned long long)mu,
                    (unsigned long long)g, (unsigned)(rq(mu + 8) & 0xffffffffu), (long long)hos_present_count);
        }
    }

    wrap(mu);
    os_mutex_unlock(&m_lock);
    if (on > 1) {
        char what[192];
        snprintf(what, sizeof what, "%s joins group (vtable %#llx, %s)", *name ? name : "?", (unsigned long long)impl_of(rq(mu)),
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
/* actor_preactor_render_update empties its group in place before it re-adds the current models: it unlinks each
   node (0x83b0bfcc..0x83b0c048), then h[group+0x248] = 0 (0x83b0c050) and w[group+0x20] = 0; x20 the group. The
   re-adds come through cull_group_node_add (lr 0x83b0c13c). */
PATCH_AT(0x83b0c050, word(0x7904929f), before, none, mirror_group_clear, x20, x29, x30) {
    const int on = level();
    if (!on || !hr.group_cleared) return;
    os_mutex_lock(&m_lock);
    hr.group_cleared(x20);
    os_mutex_unlock(&m_lock);
    if (on > 1) event_log("group cleared in place", x20, 0, x29, x30);
}

/* (little-endian fields of a block read in one go) */
static uint64_t fq(const uint8_t *b, size_t o) { uint64_t v; memcpy(&v, b + o, 8); return v; }
static uint32_t fw(const uint8_t *b, size_t o) { uint32_t v; memcpy(&v, b + o, 4); return v; }
static uint16_t fh(const uint8_t *b, size_t o) { uint16_t v; memcpy(&v, b + o, 2); return v; }

/* ---- the model resources: what file a model comes from. model_resource_setup 0x804558a0 makes the gsys model resource
   for a loaded bfres ([x0+0]: the ResFile, which the resource keeps at +0x10). The ResFile's name (+0x20), its model
   array (+0x28, 0x78 bytes a model) and its model dictionary (+0x30, the count at +4), as f_8051b820 looks a model up
   by name; a bfres string pointer points at its u16 length, the characters follow. model_unit_init then names the
   ResModel a unit is made from (its init record's +0). */
static int bfres_string(uint64_t p, char *out, size_t n) {
    uint16_t len = 0;
    out[0] = 0;
    if (!p || !sread(p, &len, 2) || len == 0 || len >= n || !sread(p + 2, out, len)) return 0;
    out[len] = 0;
    return 1;
}
PATCH_AT(0x804558a0, word(0xd503237f), before, none, mirror_resource_setup, x0) {
    if (!level() || !hr.resource_model) return;
    const uint64_t file = rq(x0);
    char fname[128], mname[128];
    if (!file || !bfres_string(rq(file + 0x20), fname, sizeof fname)) return;
    const uint64_t models = rq(file + 0x28), dict = rq(file + 0x30);
    uint32_t n = 0;
    if (!models || !dict || !sread(dict + 4, &n, 4) || n > 4096) return;
    for (uint32_t i = 0; i < n; i++) {
        const uint64_t m = models + 0x78ull * i;
        if (bfres_string(rq(m + 8), mname, sizeof mname)) hr.resource_model(m, fname, mname);
    }
}
/* (the unit's actor-info words: model_instance_setup 0x805134c0 calls model_unit_actor_info_flags 0x80511b90 with x0 = Q =
   [[mu+0x78]+0x18] and x1 = the unit (x19). After it returns: Q+0x88 the flags, Q+0x20 the ActorInfo DisplayRadius (-1:
   no row), Q+0x24 the AABB half diagonal (written only when positive)) */
PATCH_AT(0x80513540, word(0x97fff994), after, none, mirror_actor_info, x19, x28) {
    if (!level() || !hr.unit_info) return;
    uint8_t q[0x8c];
    if (!sread(x28, q, sizeof q)) return;
    float display, half;
    memcpy(&display, q + 0x20, 4), memcpy(&half, q + 0x24, 4);
    uint32_t flags;
    memcpy(&flags, q + 0x88, 4);
    hr.unit_info(x19, flags, display, half);
}

/* (the unit's LOD words: model_lod_table_write 0x80516d50 (M = x0, mu = x1), at the end of model_instance_setup and after
   model_probe_point_update writes Q+0x40 / +0x44; Q = [[mu+0x78]+0x18] as it stands on entry, and the owner [mu+0x88] the
   instance LOD choice f_836b82e0 reads (docs/graphics/foliage.md "Recipe: the spruce trees' crowns"): its vtable and
   w+0xe20, w+0xe30, b+0xe36, f+0xd84..+0xd90, and the screen-size rule's f+0x1510, +0x1514, +0x1518..+0x1524
   (f_836b82e0 0x836b85bc..0x836b862c). STOPGAP(lod-table): those words' writers are not found) */
PATCH_AT(0x80516d50, word(0xd503237f), before, none, mirror_unit_lod, x1) {
    if (!level() || !hr.unit_lod) return;
    uint8_t q[0x98];
    const uint64_t Q = rq(rq(x1 + 0x78) + 0x18);
    if (!Q || !sread(Q, q, sizeof q)) return;
    const uint64_t S = rq(x1 + 0x88);
    uint64_t vt = 0;
    uint32_t s[13] = {0};
    if (S) {
        uint8_t e36 = 0;
        vt = rq(S);
        sread(S + 0xe20, &s[0], 4), sread(S + 0xe30, &s[1], 4), sread(S + 0xe36, &e36, 1), s[2] = e36;
        sread(S + 0xd84, &s[3], 16);
        sread(S + 0x1510, &s[7], 24);
    }
    hr.unit_lod(x1, q, S, vt, s);
}

/* (the unit's Q+0x40 / +0x44: shape_block_lod_seed_write (f_800a9540) stores the placement's
   GameModelController_LodStartDistCoef / _LodMaxLevelDistScale (w19, w27; 1.0 without them) with stp at 0x800a97e8 into
   Q = x20 = [[U+0x78]+0x18], U = x26; after it, model_lod_table_write is not called again) */
PATCH_AT(0x800a97ec, word(0xf9402748), before, none, mirror_unit_lod_coef, x26, x19, x27) {
    if (!level() || !hr.unit_lod_coef) return;
    hr.unit_lod_coef(x26, (uint32_t)x19, (uint32_t)x27);
}

/* ---- visibility, as the setters write it (docs/graphics/injection.md "What makes a model draw").
   The model component C (vtable 0x84b6cd00) holds entries [C+0x58] (count w C+0x50): a pointer with bit 0 set is a
   ModelUnit, whose views word w[mu+8] (test N3) gets -(shown) and whose record C+0x68 + 0x98 i (i below w C+0x60, else 0)
   gets bit 0 = shown; a pointer without it is an instance record, whose h+0x86 bit 0 gets shown (test M3).
   model_component_visibility_apply 0x82e7a9d0 (C, shown) writes every entry when C+0xa0 bit 3 is set;
   model_component_entry_visible_set 0x82e7b110 (C, i, shown) writes entry i when C+0xa0 bit 0 is set and i is below the
   count. */
static void component_entry(uint64_t C, uint32_t i, uint64_t e, uint32_t nrec, uint64_t recs, int shown) {
    if (e & 1) {
        if (!(e & ~1ull)) return;
        hr.instance_shown(recs + 0x98ull * (i < nrec ? i : 0), shown);
        hr.model_views(e & ~1ull, shown ? 0xffffffffu : 0);
    } else if (e) {
        hr.instance_shown(e, shown);
    }
    (void)C;
}
PATCH_AT(0x82e7a9d0, word(0x39428008), before, none, mirror_component_visibility, x0, x1) {
    if (!level() || !hr.model_views) return;
    uint8_t C[0x70];
    if (!sread(x0, C, sizeof C)) return;
    uint8_t flags = 0;
    if (!sread(x0 + 0xa0, &flags, 1) || !(flags & 8)) return;
    const uint32_t n = fw(C, 0x50), nrec = fw(C, 0x60);
    const uint64_t ents = fq(C, 0x58), recs = fq(C, 0x68);
    os_mutex_lock(&m_lock);
    for (uint32_t i = 0; i < n && i < 4096; i++) component_entry(x0, i, rq(ents + 8ull * i), nrec, recs, (int)(x1 & 1));
    os_mutex_unlock(&m_lock);
}
PATCH_AT(0x82e7b110, word(0x39428008), before, none, mirror_component_entry_visible, x0, x1, x2) {
    if (!level() || !hr.model_views) return;
    uint8_t C[0x70];
    if (!sread(x0, C, sizeof C)) return;
    uint8_t flags = 0;
    const uint32_t i = (uint32_t)x1, n = fw(C, 0x50);
    if (!sread(x0 + 0xa0, &flags, 1) || !(flags & 1) || i >= n) return;
    os_mutex_lock(&m_lock);
    component_entry(x0, i, rq(fq(C, 0x58) + 8ull * i), fw(C, 0x60), fq(C, 0x68), (int)(x2 & 1));
    os_mutex_unlock(&m_lock);
}
/* (the group's flag byte: model_group_create 0x809dcd00 builds g+0x240 = 1 | cfg+9 << 1 | cfg+0xa << 2 | cfg+0xb << 4 |
   cfg+0x19 << 7; 0x809dce84 stores the last of it (x21 the group, w8 the byte). f_835ae6e0 (g) releases a group: it
   leaves g+0x241 with bit 0 set. Test G2 skips a group with g+0x240 bit 3 or g+0x241 bit 0) */
PATCH_AT(0x809dce84, word(0x390902a8), after, none, mirror_group_flags, x21, x8) {
    if (level() && hr.group_flags) hr.group_flags(x21, (uint32_t)(x8 & 0xff));
}
PATCH_AT(0x835ae6e0, word(0x39490408), before, none, mirror_group_release, x0) {
    if (level() && hr.group_released) hr.group_released(x0);
}

/* ---- the poses (docs/graphics/injection.md "Where a pose crosses the seam"). The two writers:
   anim_skeletal_apply_records 0x802c8520 (A, SK) writes, for each animated bone i < h[A+0x64] with b = w[[A+0x58] + 4i]
   (skipped when b < 0 or (b & 0x7fff) == 0x7fff), the record [SK+0x18] + 0x60 (b & 0x7fff); anim_blend_apply_records
   0x814f9460 (B, [SK+0x18]), reached only through f_802c8380 (S, SK), writes record i for each i < h[B+0xa] whose blend
   entry ([B] + 0x50 i) has |weight +0x44| >= 1e-5. hr takes the records they wrote at their exits (after each call
   site), keyed by SK: flags +0 (bits 23-27 the writers'), scale +0x10, the 3x4 as columns +0x20..+0x5f. The census
   counts calls and records per thread and stage, and, in the ten frames before debug.dump's present, the call sites
   (the driver's return x30 and the driver's caller [x29+8]) */
static uint32_t s_pose_calls[2][kThreads][kStages];
static uint64_t s_pose_recs[2][kThreads][kStages];
enum { kPoseSites = 64 };
static struct { uint64_t lr, lr2; int w, t, st; uint32_t n; } s_pose_site[kPoseSites];
static os_mutex s_pose_lock;
static long long dump_present(void);
static void pose_count(int w, uint64_t at, uint64_t lr, uint64_t fp) {
    uint16_t n = 0;
    sread(at, &n, 2);
    const int t = thread_index(), st = s_stage;
    __atomic_add_fetch(&s_pose_calls[w][t][st], 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&s_pose_recs[w][t][st], n, __ATOMIC_RELAXED);
    const long long at_ = dump_present();
    if (at_ < 0 || hos_present_count < at_ - 10 || hos_present_count >= at_) return;
    const uint64_t lr2 = fp ? rq(fp + 8) : 0;
    os_mutex_lock(&s_pose_lock);
    int i = 0;
    for (; i < kPoseSites && s_pose_site[i].n && !(s_pose_site[i].lr == lr && s_pose_site[i].lr2 == lr2 && s_pose_site[i].w == w &&
                                                   s_pose_site[i].t == t && s_pose_site[i].st == st); i++) {}
    if (i < kPoseSites) {
        if (!s_pose_site[i].n) s_pose_site[i].lr = lr, s_pose_site[i].lr2 = lr2, s_pose_site[i].w = w, s_pose_site[i].t = t, s_pose_site[i].st = st;
        s_pose_site[i].n++;
    }
    os_mutex_unlock(&s_pose_lock);
}
static __thread uint64_t t_pose_a, t_pose_sk;
PATCH_AT(0x802c8520, word(0xd503237f), before, none, mirror_pose_skeletal, x0, x1, x29, x30) {
    if (!level()) return;
    pose_count(0, x0 + 0x64, x30, x29);
    t_pose_a = x0, t_pose_sk = x1;
}
PATCH_AT(0x802c8380, word(0xf9400c21), before, none, mirror_pose_blend, x0, x1, x29, x30) {
    if (!level()) return;
    pose_count(1, x0 + 0xa, x30, x29);
    t_pose_a = x0, t_pose_sk = x1;
    hr.blend_apply(x0);
}
/* (the bind of an animation set's slot: [args+8] is the skeleton the animation was made for) */
PATCH_AT(0x80ad5e20, word(0xd503237f), before, none, mirror_pose_bind, x0, x1) { if (level()) hr.pose_bind(x0, rq(x1 + 8)); }
/* (the steps of a mix, each before the engine's: hr makes the mix itself from the animations, frames and weights) */
PATCH_AT(0x802c8390, word(0xb9400c08), before, none, mirror_blend_clear, x0) { if (level()) hr.blend_clear(x0); }
PATCH_AT(0x802c7350, word(0xd503237f), before, none, mirror_blend_begin, x0, w1, w2) { if (level()) hr.blend_begin(x0, w1, w2); }
PATCH_AT(0x802c83c0, word(0x5298b588), before, none, mirror_blend_add, s0, x0, x1) { if (level()) hr.blend_add(x0, s0, x1, 0); }
PATCH_AT(0x814f8f60, word(0x5298b588), before, none, mirror_blend_difference, s0, x0, x1, x2) { if (level()) hr.blend_add(x0, s0, x1, x2); }
PATCH_AT(0x802c8480, word(0x7940140b), before, none, mirror_blend_end, x0) { if (level()) hr.blend_end(x0); }
/* (the weight of each bone in an animation being added: the set's 0x835b12e0 (S, {animation, bone +8, weight +0xc}) lets
   game code change it; taken at its exit) */
static __thread uint64_t t_blend_weight;
PATCH_AT(0x835b12e0, word(0xaa0003e8), before, none, mirror_blend_weight, x1) { if (level()) t_blend_weight = x1; }
PATCH_AT(0x835b1428, word(0x910103ff), before, none, mirror_blend_weight_exit) {
    uint8_t w[0x10];
    if (!level() || !t_blend_weight || !sread(t_blend_weight, w, sizeof w)) return;
    float f;
    memcpy(&f, w + 0xc, 4);
    t_blend_weight = 0;
    hr.blend_weight((int32_t)fw(w, 8), f);
}
/* (before the callback of an animation set, which may change the mix or the results: game code, taken over as an input) */
PATCH_AT(0x802c6dc0, word(0xf9400008), before, none, mirror_blend_callback_a, x20) { if (level()) hr.blend_callback(x20 + 0x18); }
PATCH_AT(0x802c76f4, word(0xf9400008), before, none, mirror_blend_callback_b, x22) { if (level()) hr.blend_callback(x22 + 0x18); }
PATCH_AT(0x802c6c48, word(0xf9400008), before, none, mirror_pose_callback_a, x24) { if (level()) hr.pose_callback(x24); }
PATCH_AT(0x802c7a68, word(0xf9400008), before, none, mirror_pose_callback_b, x26) { if (level()) hr.pose_callback(x26); }
static __thread uint8_t s_prec[0x60];   /* (the writers run on several threads) */
static void pose_hand(uint64_t sk, uint32_t b) {
    const uint64_t recs = rq(sk + 0x18);
    if (!recs || !sread(recs + 0x60ull * b, s_prec, sizeof s_prec)) return;
    float rows[12], sc[3], col[4][4];
    memcpy(sc, s_prec + 0x10, sizeof sc);
    memcpy(col, s_prec + 0x20, sizeof col);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++) rows[i * 4 + j] = col[j][i];
    hr.pose_record(sk, b, fw(s_prec, 0), rows, sc);
}
static void pose_skeletal_exit(void) {
    const uint64_t A = t_pose_a, sk = t_pose_sk;
    t_pose_a = t_pose_sk = 0;
    if (!A || !sk || !hr.pose_record) return;
    if (hr.pose_anim(A, sk)) return;   /* (libs' pose; else the writer's records) */
    uint16_t n = 0;
    sread(A + 0x64, &n, 2);
    const uint64_t tab = rq(A + 0x58);
    for (uint32_t i = 0; i < n && tab; i++) {
        int32_t b = 0;
        if (!sread(tab + 4ull * i, &b, 4) || b < 0 || (b & 0x7fff) == 0x7fff) continue;
        pose_hand(sk, (uint32_t)(b & 0x7fff));
    }
}
static void pose_blend_exit(void) {
    const uint64_t B = t_pose_a, sk = t_pose_sk;
    t_pose_a = t_pose_sk = 0;
    if (!B || !sk || !hr.pose_record) return;
    if (hr.blend_result(B, sk)) return;   /* (libs' mix; else the engine's records) */
    uint16_t n = 0;
    sread(B + 0xa, &n, 2);
    const uint64_t buf = rq(B);
    for (uint32_t i = 0; i < n && buf; i++) {
        float w = 0;
        if (!sread(buf + 0x50ull * i + 0x44, &w, 4) || !((w < 0 ? -w : w) >= 1e-5f)) continue;
        pose_hand(sk, i);
    }
}
/* The auto-play set at [mu+0x168] (docs/graphics/injection.md "Peahat's other record writer"): its skeletal objects
   apply through f_814f5000 (this = the animation object A, x1 = mu+0xd8, SK = [x1+0x20] = [mu+0xf8]), from vfunc +0x2a0
   f_835b6d70 in cull_cpu_shapes (stage C, after the handover). It writes the same bones as anim_skeletal_apply_records
   (i < h[A+0x64], b = w[[A+0x58] + 4i], skipped when b < 0 or (b & 0x7fff) == 0x7fff; 0x814f509c..0x814f50fc), so hr
   takes them at its exit (0x814f5108: 0x814f5104 is a branch target). This is engine-internal animation that hr must
   run itself later (from the resource and the scene step); stage 1 takes the records. For $peahat's SK the request's
   fields are logged: the list sizes at [mu+0x168]+0x10 / +0x18, b mu+0x2fd, mu+0x2d0..+0x2d8, the delegate
   [mu+0x170] / [mu+0x178] and the bones written */
static uint64_t s_peahat_sk;   /* ($peahat's SK, set by walk_add's roots) */
static __thread uint64_t t_auto_a, t_auto_sk;
PATCH_AT(0x814f5000, word(0xd503237f), before, none, mirror_pose_auto, x0, x1) {
    if (!level()) return;
    t_auto_a = x0, t_auto_sk = rq(x1 + 0x20);
    static uint32_t any;   /* (the first 8 calls on any unit: whether the auto-play runs at all) */
    if (__atomic_add_fetch(&any, 1, __ATOMIC_RELAXED) <= 8) {
        char name[128] = "";
        unit_name(x1 - 0xd8, name, sizeof name);
        hos_log("model mirror: auto-play f_814f5000 on %s unit %#llx (SK %#llx) at present %lld", *name ? name : "?",
                (unsigned long long)(x1 - 0xd8), (unsigned long long)t_auto_sk, (long long)hos_present_count);
    }
    if (!s_peahat_sk || t_auto_sk != s_peahat_sk) return;
    static uint32_t lines;
    const long long at = dump_present();
    if (!(lines < 8 || (at >= 0 && hos_present_count >= at - 2 && hos_present_count <= at && lines < 40))) return;
    lines++;
    const uint64_t mu = x1 - 0xd8, set = rq(mu + 0x168);
    uint8_t b2fd = 0;
    float t2d0[3] = {0, 0, 0};
    uint16_t n = 0;
    sread(mu + 0x2fd, &b2fd, 1);
    sread(mu + 0x2d0, t2d0, sizeof t2d0);
    sread(x0 + 0x64, &n, 2);
    char bones[256] = "";
    const uint64_t tab = rq(x0 + 0x58);
    for (uint32_t i = 0, o = 0; i < n && tab && o + 8 < sizeof bones; i++) {
        int32_t b = 0;
        if (!sread(tab + 4ull * i, &b, 4) || b < 0 || (b & 0x7fff) == 0x7fff) continue;
        o += (uint32_t)snprintf(bones + o, sizeof bones - o, " %d", b & 0x7fff);
    }
    hos_log("model mirror: auto-play f_814f5000 on $peahat: A %#llx mu %#llx thread %d stage %d at present %lld; [mu+0x168] %#llx "
            "+0x10 %#llx +0x18 %#llx; b mu+0x2fd %#x, mu+0x2d0 (%g, %g, %g); delegate [mu+0x170] %#llx [mu+0x178] %#llx; %u slots, bones%s",
            (unsigned long long)x0, (unsigned long long)mu, thread_index(), s_stage, (long long)hos_present_count,
            (unsigned long long)set, (unsigned long long)(set ? rq(set + 0x10) : 0), (unsigned long long)(set ? rq(set + 0x18) : 0),
            b2fd, t2d0[0], t2d0[1], t2d0[2], (unsigned long long)rq(mu + 0x170), (unsigned long long)rq(mu + 0x178), n, bones);
}
PATCH_AT(0x814f5108, word(0xa94357f6), before, none, mirror_pose_auto_exit) {
    if (!level()) return;
    const uint64_t a = t_auto_a, sk = t_auto_sk;
    t_auto_a = t_auto_sk = 0;
    if (!a || !sk) return;
    const uint64_t sa = t_pose_a, ss = t_pose_sk;   /* (an outer writer's pending exit stays as it was) */
    t_pose_a = a, t_pose_sk = sk;
    pose_skeletal_exit();
    t_pose_a = sa, t_pose_sk = ss;
}
PATCH_AT(0x802c6c6c, word(0x9400062d), after, none, mirror_pose_exit_a) { if (level()) pose_skeletal_exit(); }
PATCH_AT(0x802c6e28, word(0x940005be), after, none, mirror_pose_exit_b) { if (level()) pose_skeletal_exit(); }
PATCH_AT(0x802c7820, word(0x94000340), after, none, mirror_pose_exit_c) { if (level()) pose_skeletal_exit(); }
PATCH_AT(0x802c816c, word(0x940000ed), after, none, mirror_pose_exit_d) { if (level()) pose_skeletal_exit(); }
PATCH_AT(0x802c6de0, word(0x94000568), after, none, mirror_pose_exit_e) { if (level()) pose_blend_exit(); }
PATCH_AT(0x802c7718, word(0x9400031a), after, none, mirror_pose_exit_f) { if (level()) pose_blend_exit(); }
/* (the material and bone visibility animations, from the animation sets and the auto-play sets alike: just before each
   apply; x1 is the unit's model object mu+0xd8) */
PATCH_AT(0x814fe160, word(0x7940c808), before, none, mirror_material_anim, x0, x1) { if (level()) hr.apply_material_anim(x1 - 0xd8, x0, 1.0f); }
PATCH_AT(0x814fe6c0, word(0xd503237f), before, none, mirror_material_anim_weight, s0, x0, x1) { if (level()) hr.apply_material_anim(x1 - 0xd8, x0, s0); }
PATCH_AT(0x814fd220, word(0xd503237f), before, none, mirror_bone_visibility_anim, x0, x1) { if (level()) hr.apply_bone_visibility_anim(x1 - 0xd8, x0); }
/* (their ends: the values the game has written are compared with hr's) */
PATCH_AT(0x814fe2c0, word(0xd50323ff), before, none, mirror_material_anim_end) { if (level()) hr.check_applied_anim(); }
PATCH_AT(0x814fe848, word(0xd65f0fff), before, none, mirror_material_anim_weight_end) { if (level()) hr.check_applied_anim(); }
PATCH_AT(0x814fd2e4, word(0xd65f0fff), before, none, mirror_bone_visibility_anim_end) { if (level()) hr.check_applied_anim(); }
static void pose_census_log(void) {
    static const char *const kW[2] = {"f_802c8520 (skeletal apply)", "f_814f9460 (blend apply)"};
    for (int w = 0; w < 2; w++)
        for (int t = 0; t < kThreads; t++)
            for (int st = 0; st < kStages; st++)
                if (s_pose_calls[w][t][st])
                    hos_log("model mirror: pose writer %s on %s in %s: %u calls, %llu bone records (to the fence)", kW[w],
                            s_tnames[t], kStageNames[st], s_pose_calls[w][t][st], (unsigned long long)s_pose_recs[w][t][st]);
    for (int i = 0; i < kPoseSites && s_pose_site[i].n; i++)
        hos_log("model mirror: pose writer %s in the 10 frames before the dump: %u calls on %s in %s, returning to %#llx, its caller %#llx",
                kW[s_pose_site[i].w], s_pose_site[i].n, s_tnames[s_pose_site[i].t], kStageNames[s_pose_site[i].st],
                (unsigned long long)s_pose_site[i].lr, (unsigned long long)s_pose_site[i].lr2);
}

/* ---- the instances game logic hands over: the pre-actor manager (actor_preactor_render_update 0x83b0a9e0, the
   placement thread). Per collected slot it fills the type model's instance record (the 3x4 rows at +0x30, the scale at
   +0x60, the flags h+0x86 with bit 0 drawn, written before) at 0x83b0bc9c..0x83b0bcd4 (the block both paths, with and
   without a parent, run); at 0x83b0bcd8, the next instruction, x21 is the type's ModelUnit and x25 the record. Then, per type, it registers
   the model with cull_group_node_add at 0x83b0c138 (x1 the ModelUnit): the set is complete. */
PATCH_AT(0x83b0bcd8, word(0xb4000174), before, none, mirror_preactor_instance, x21, x25) {
    if (!level() || !hr.instance) return;
    uint8_t I[0x88];
    if (!sread(x25, I, sizeof I)) return;
    float rows[12], sc[3];
    memcpy(rows, I + 0x30, sizeof rows);
    memcpy(sc, I + 0x60, sizeof sc);
    hr.instance(x21, x25, rows, sc, fh(I, 0x86));
}
PATCH_AT(0x83b0c138, word(0x974b4086), before, none, mirror_preactor_instances_done, x1) {
    if (level() && hr.instances_commit) hr.instances_commit(x1);
}

/* ---- the camera game logic hands over (camera_view_loop 0x804e48c0, the game's camera C = x19, docs/graphics/injection.md
   "The camera handover"). The view: it writes its eye, target and up into the framework camera V = [[C+0x18]+8] (x20:
   doubles +0x60..+0x88, floats +0x38, +0x44, +0x50, 0x804e4e58..0x804e4ed0) and computes V's view matrix (+8, 3x4
   rows) inline or through V's vfunc +0x20; both join at 0x804e5068, and 0x804e506c is the next instruction. The
   projection: under the camera mutex it copies C's near +0x134, far +0x138, fovy +0x13c, aspect +0x140 and offset
   +0x144 into the framework projection P = [[C+0x18]+0x10] (x20: +0x98, +0x9c, +0xa0 with sin, cos, tan +0xa4..+0xac,
   +0xb0, +0xb4), 0x804e52e4..0x804e5348; 0x804e534c unlocks. */
PATCH_AT(0x804e506c, word(0xb4005868), before, none, mirror_camera_view, x19, x20) {
    if (!level() || !hr.camera_view) return;
    uint8_t V[0x5c];
    if (!sread(x20, V, sizeof V)) return;
    float rows[12], eye[3], at[3], up[3];
    memcpy(rows, V + 8, sizeof rows);
    memcpy(eye, V + 0x38, sizeof eye);
    memcpy(at, V + 0x44, sizeof at);
    memcpy(up, V + 0x50, sizeof up);
    hr.camera_view(x19, x20, rows, eye, at, up);
}
PATCH_AT(0x804e534c, word(0x94ddf449), before, none, mirror_camera_projection, x19, x20) {
    if (!level() || !hr.camera_projection) return;
    float p[9];
    if (!sread(x20 + 0x98, p, sizeof p)) return;
    hr.camera_projection(x19, x20, p[0], p[1], p[2], p[6], p + 7);
}
/* ---- the camera binding (docs/graphics/injection.md "The main view's camera binding"): camera_layer_bind 0x83b166e0 at
   0x83b16894, after it stored L+0x78 = V (x11) and L+0x80 = P (x10): x9 = L, x8 = the binding B (its layer index w[B+8],
   0 when out of the table's range w[[g_84ea1cf0]+0x20], 0x83b1685c..0x83b16870), w1 = the slot */
PATCH_AT(0x83b16894, word(0xb9000d01), before, none, mirror_camera_bind, x8, x9, x10, x11, w1) {
    if (!level() || !hr.camera_bind) return;
    uint32_t index = 0, count = 0;
    sread(x8 + 8, &index, 4);
    sread(g_84ea1cf0 + 0x20, &count, 4);
    if (index >= count) index = 0;
    hr.camera_bind(x9, index, x11, x10, w1);
    if (level() > 1)
        hos_log("model mirror: camera bind: layer %u (%#llx) view %#llx projection %#llx slot %u at present %lld", index, (unsigned long long)x9,
                (unsigned long long)x11, (unsigned long long)x10, w1, (long long)hos_present_count);
}

/* ---- the env set (docs/graphics/injection.md "The env set"): env_set_apply 0x80c7b590 after its store of D+0x588 (at
   0x80c7b628; 0x80c7b624 is a branch target): x21 = E, w20 = the set, w19 = the data set d, x26 = the set row R (its
   name the string [R+8]). The scene S = E - 0x1c8; the Main scene is entry 0 of [[g_84eb50a8]+0x58] */
PATCH_AT(0x80c7b628, word(0x37000b77), before, none, mirror_env_set, x21, w20, w19, x26) {
    if (!level() || !hr.env_set) return;
    const uint64_t S = x21 - 0x1c8, main_s = rq(rq(g_84eb50a8 + 0x58));
    char name[64] = {0};
    const uint64_t p = rq(x26 + 8);
    for (size_t k = 0; p && k + 1 < sizeof name; k++)
        if (!sread(p + k, &name[k], 1) || !name[k]) break;
    hr.env_set(S, S == main_s, name, w20, w19);
    hos_log("model mirror: env set: scene %#llx%s set %u \"%s\" data set %u at present %lld", (unsigned long long)S, S == main_s ? " (Main)" : "",
            w20, name, w19, (long long)hos_present_count);
}

/* ---- the weather and time environment's inputs (EB_WORLD_ENV_IN, hrhost/engine_blocks.h; hr runs gsys::WorldEnv::Update
   on them, hr/world_env_port.cpp): at scene_env_wm_update 0x803ce120's entry (x0 W, x1 its input, x2 the frame's
   request) the objects it reads; at scene_env_wm_apply's entry the palettes' values by their own getters (the sources'
   vtable: +0x30 flag, +0x38 value, +0x40 vector, +0x48 colour), and W as the engine left it (check values) */
enum { WE_BUF = 0x40000 };
static uint8_t s_we_buf[WE_BUF];
static uint32_t s_we_used, s_we_records;
static uint64_t s_we_world;
static int s_we_full;
static void *we_put(uint32_t tag, uint32_t index, uint32_t size) {
    const uint32_t need = (uint32_t)sizeof(struct we_record) + ((size + 7) & ~7u);
    if (s_we_used + need > WE_BUF) {
        s_we_full = 1;
        return NULL;
    }
    const struct we_record r = {tag, index, size, 0};
    memcpy(s_we_buf + s_we_used, &r, sizeof r);
    void *at = s_we_buf + s_we_used + sizeof r;
    memset(at, 0, need - sizeof r);
    s_we_used += need, s_we_records++;
    return at;
}
static int we_read(uint32_t tag, uint32_t index, uint64_t a, uint32_t size) {
    if (!a || !hos_guest_range(a, size)) return 0;
    void *at = we_put(tag, index, size);
    if (!at) return 0;
    if (sread(a, at, size)) return 1;
    s_we_used -= (uint32_t)sizeof(struct we_record) + ((size + 7) & ~7u), s_we_records--;
    return 0;
}
/* a parameter object's $parent (agl::utl::GetParentObject: the link's generation is the object's) */
static uint64_t we_parent(uint64_t p) {
    uint32_t want = 0, got = 1;
    const uint64_t link = rq(p + 0x18);
    if (!rq(p + 0x10) || !link || !sread(p + 0x20, &want, 4) || !sread(link + 0xc, &got, 4) || want != got) return 0;
    return rq(link);
}
static void we_chain(uint32_t tag, uint32_t index, uint64_t p, uint32_t size) {
    for (int depth = 0; p && depth < 4; depth++, p = we_parent(p))
        if (!we_read(tag, index + (uint32_t)depth, p, size)) return;
}
static uint64_t we_global_param(void) {
    const uint64_t set = g_84e8c7a8;
    int32_t count = 0;
    if (!set || !rq(set + 0x28) || !rq(rq(set + 0x28) + 0x150) || !sread(set + 0x40, &count, 4)) return 0;
    const uint64_t items = rq(set + 0x48);
    for (int32_t i = 0; i < count && i < 4096; i++) {
        uint32_t key = 0;
        const uint64_t item = rq(items + 8 * (uint64_t)i);
        if (sread(item, &key, 4) && key == 0x1a17bbc8u) return rq(item + 8) ? rq(rq(item + 8) + 0x150) : 0;
    }
    return 0;
}
static void we_settings(uint64_t W, uint32_t first) {
    for (uint32_t i = 0; i < 2; i++) {
        const uint64_t s = W + 0x448 + 0x130 * i, result = rq(s), res = rq(s + 8);
        if (result) we_read(WE_SETTINGS_RESULT, first + i, result, 0x188);
        if (res) we_chain(WE_SETTINGS_PARAM, (first + i) * 4, rq(res + 0x150), 0x258);
    }
}
PATCH_AT(0x803ce120, word(0xd503237f), before, none, mirror_world_env_in, as(x0, W), as(x1, In), as(x2, Ov)) {
    s_we_world = 0;
    if (!level() || !hr.engine_block || !hos_guest_range(W, WE_WORLD_SIZE)) return;
    s_we_used = sizeof(struct we_header), s_we_records = 0, s_we_full = 0;
    if (!we_read(WE_WORLD, 0, W, WE_WORLD_SIZE) || !we_read(WE_INPUT, 0, In, 0x280) || !we_read(WE_OVERRIDE, 0, Ov, 0x11a0)) return;
    we_read(WE_EVENT, 0, rq(In + 8), 0x7e8);
    const uint64_t manager = g_84e9eab0, scene = g_scene_owner ? rq(g_scene_owner + 0x1e8) : 0;
    we_read(WE_RANDOM, 0, manager + 0x4e8, 0x10);
    we_read(WE_MANAGER_PALETTE, 0, manager + 0x3778, 0x120);
    if (rq(W + 0x30)) we_chain(WE_WORLD_PARAM, 0, rq(rq(W + 0x30) + 0x150), 0x1a8);
    uint64_t p = we_global_param();
    we_chain(WE_GLOBAL_PARAM, 0, p, 0x8f0);
    for (uint32_t depth = 0; p && depth < 4; depth++, p = we_parent(p))
        for (uint32_t k = 0; k < 2; k++) {
            uint8_t count = 0;
            sread(p + 0x818 + 0x20 * k + 0x10, &count, 1);
            if (count) we_read(WE_CURVE, depth * 2 + k, rq(p + 0x818 + 0x20 * k + 0x18), 4u * count);
        }
    if (rq(manager + 0x588)) we_chain(WE_LENS_PARAM, 0, rq(rq(manager + 0x588) + 0x150), 0x50);
    for (uint32_t i = 0; i < 3; i++) {
        const uint64_t owner = rq(W + 0x2f0 + 0x30 + 0x60 * i);
        if (owner) we_chain(WE_CLOUD_PARAM, i * 4, rq(owner + 0x150), 0x98);
    }
    if (scene) {
        if (rq(scene + 0xb38)) we_read(WE_DOF_VIEW, 0, rq(rq(scene + 0xb38) + 0x10), 0x2e0);
        we_read(WE_ANALYZER, 0, rq(scene + 0xc00), 0x3a8);
        we_read(WE_RENDER_FLAGS, 0, scene + 0xe20, 8);
    }
    we_settings(W, 0);
    we_read(WE_BASE, 0, rq(W + 0x70), WE_BASE_SIZE);
    s_we_world = W;
}
GUEST_FN_PTR(we_source_flag, w0, as(x0, uint64_t, source), as(w1, uint32_t, index), as(w2, uint32_t, kind));
GUEST_FN_PTR(we_source_value, s0, as(x0, uint64_t, source), as(w1, uint32_t, index), as(w2, uint32_t, kind));
GUEST_FN_PTR(we_source_vector, s0_s3, as(x0, uint64_t, source), as(w1, uint32_t, index), as(w2, uint32_t, kind));
static void we_source(uint32_t index, uint64_t src) {
    const uint64_t vt = src ? rq(src) : 0;
    if (!vt) return;
    struct we_source *t = we_put(WE_SOURCE, index, sizeof *t);
    if (!t) return;
    for (uint32_t k = 0; k < WE_KINDS; k++)
        for (uint32_t i = 0; i < WE_VALUES; i++) {
            /* (the kinds that exist: the fog sets' 0x1a..0x2d and 0x7b have two, 0x34 / 0x35 four) */
            if (k && !(k < 2 && ((i >= 0x19 && i <= 0x2d) || i == 0x7b)) && i != 0x34 && i != 0x35) continue;
            t->flag[k][i] = (uint8_t)(we_source_flag(rq(vt + 0x30), src, i, k) & 1);
            t->value[k][i] = we_source_value(rq(vt + 0x38), src, i, k);
            const hos_f4 c = we_source_vector(rq(vt + 0x48), src, i, k);
            memcpy(t->color[k][i], c.s, 16);
            if (!k) {
                const hos_f4 v = we_source_vector(rq(vt + 0x40), src, i, 0);
                memcpy(t->vector[i], v.s, 12);
            }
        }
}
static void we_send(uint64_t W) {
    if (!s_we_world || s_we_world != W) return;
    s_we_world = 0;
    we_read(WE_WORLD_AFTER, 0, W, WE_WORLD_SIZE);
    we_settings(W, 2);
    const uint64_t base = rq(W + 0x70), next = rq(W + 0x78), previous = rq(W + 0x80);
    we_read(WE_BASE, 1, base, WE_BASE_SIZE);
    we_source(0, base);
    if (next != base) we_source(1, next);
    if (previous != base && previous != next) we_source(2, previous);
    if (s_we_full) {
        static int told;
        if (told++ < 4) hos_log("model mirror: the weather's hand-over is too large: not sent");
        return;
    }
    const struct we_header h = {WE_VERSION, s_we_records, W};
    memcpy(s_we_buf, &h, sizeof h);
    hr.engine_block(EB_WORLD_ENV_IN, hos_present_count, s_we_buf, s_we_used);
}

/* The frame's environment (docs/graphics/injection.md "The environment contract"): at the entry of scene_env_wm_apply
   0x803da7d0 (x0 the WorldMgr's wm env W; wm_env_scene_apply calls it once a frame on the game thread), the palette
   values and colours the apply reads, through the game's own getters on W+0x60 (they lock its mutex and blend the
   palettes by the weight and each index's mix mode), the flag 0x75 as the apply reads it (0x803dabe8..0x803dac0c: the
   vtable +0x30 of [W+0x78], else [W+0x70]: a code pointer, as the game's are, a host one), and the words the wm update left: W+0x6b0 EV', +0x6b4 EV, +0x6bc 2^-EV',
   +0xb2c..+0xb34 the light vector, +0x8a4 its least elevation, +0x2ec the blend weight, +0xb5c the sky's clock blend
   (the sky's +0x860); and, STOPGAP(mirror-rendering-mode), the engine scene's rendering mode byte [[g_84c9e740]]+0x2e5 */
static const uint32_t k_env_values[] = {0, 1, 2, 6, 0xc, 0xd, 0xe, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x3c, 0x3d, 0x3e, 0x4f, 0x50,
                                        0x5e, 0x74, 0x7e, 0xf, 0x43, 0x44, 0x45, 0x46, 0x47, 0x4d, 0x4e, 0x53, 0x81,
                                        0x12, 0x13, 0x14, 0x15, 0x16, 7, 8, 9, 0xa};
static const uint32_t k_env_colors[] = {5, 0x3b, 0x4c, 0x52, 0x72, 0x73, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71};
GUEST_FN(0x803da5b0, s0, scene_env_value_get, as(x0, uint64_t, palettes), as(w1, uint32_t, index));
GUEST_FN(0x803e2380, s0_s3, scene_env_color_get, as(x0, uint64_t, palettes), as(w1, uint32_t, index));
GUEST_FN(0x803e7020, w0, scene_env_value_mode, as(w0, uint32_t, index));
GUEST_FN(0x803da300, none, env_volume_fog_set_fill, as(x0, uint64_t, env), as(x1, uint64_t, set), as(w2, uint32_t, index));
/* (the palette holder's vtable +0x30: a flag by index) */
GUEST_FN_PTR(env_palette_flag_get, w0, as(x0, uint64_t, palette), as(w1, uint32_t, index));
PATCH_AT(0x803da7d0, word(0xd503237f), before, none, mirror_env_apply, guest(computed), sp, as(x0, W)) {
    enum { n_val = sizeof k_env_values / sizeof *k_env_values, n_col = sizeof k_env_colors / sizeof *k_env_colors };
    static int64_t applies;
    static int modes_logged;
    if (!level() || !hr.env_palette || !hos_guest_range(W, 0xb40)) return;
    const uint64_t P = W + 0x60;
    float v[n_val], c[n_col][4], w[10 + 2 * 29];
    for (int i = 0; i < n_val; i++) v[i] = scene_env_value_get(P, k_env_values[i]);
    for (int i = 0; i < n_col; i++) {
        const hos_f4 rgba = scene_env_color_get(P, k_env_colors[i]);
        memcpy(c[i], rgba.s, sizeof rgba.s);
    }
    uint32_t flags = 0;
    const uint64_t pal = rq(W + 0x78) ? rq(W + 0x78) : rq(W + 0x70);
    if (pal && hos_guest_range(pal, 8) && hos_guest_range(rq(pal) + 0x30, 8))
        flags |= env_palette_flag_get(rq(rq(pal) + 0x30), pal, 0x75) & 1;
    /* (the volume fog's flags as apply reads them by the same vtable +0x30: bit 1 0x10 VolumeFogIsEnabled, bit 2 0x11
       VolumeFogDisableScatterFog, bits 3 / 4 0x18 / 0x19 VolumeFogEnableFog1 / 2) */
    static const uint32_t k_fog_flags[4] = {0x10, 0x11, 0x18, 0x19};
    if (pal && hos_guest_range(pal, 8) && hos_guest_range(rq(pal) + 0x30, 8))
        for (int i = 0; i < 4; i++) flags |= (env_palette_flag_get(rq(rq(pal) + 0x30), pal, k_fog_flags[i]) & 1) << (1 + i);
    /* (the two fog sets as apply builds them (0x803db7e0 / 0x803db838): the stack defaults (hr::VolumeFogSet's), byte 0 the
       set's flag, env_volume_fog_set_fill 0x803da300 (W, set, index) filling the rest only when it is set; the buffer
       below the hook's sp, the call's stack below it) */
    {
        static const uint8_t k_set_flags[8] = {0, 1, 1, 1, 1, 0, 0, 0};
        static const float k_set_v[27] = {7, 1, 1, 1, 1, 7, 1, 1, 1, 1, 0.4f, 7, 7, 0, 0, 0, 1, 0.5f, 100, 0, 1, 3, 4, 1, 30, 100, 1};
        const uint64_t buf = (sp - 0x200) & ~15ull, call_sp = buf - 0x200;
        for (int i = 0; i < 2; i++) {
            uint8_t set[0x74];
            memcpy(set, k_set_flags, 8), memcpy(set + 8, k_set_v, sizeof k_set_v);
            set[0] = (uint8_t)(flags >> (3 + i) & 1);
            if (set[0] && hos_guest_range(buf, sizeof set)) {
                memcpy(GP(buf), set, sizeof set);
                env_volume_fog_set_fill_sp(call_sp, W, buf, (uint32_t)i);
                memcpy(set, GP(buf), sizeof set);
            }
            memcpy(&w[10 + 29 * i], set, sizeof set);
        }
    }
    const uint32_t wo[9] = {0x6b0, 0x6b4, 0x6bc, 0xb2c, 0xb30, 0xb34, 0x8a4, 0x2ec, 0xb5c};
    for (int i = 0; i < 9; i++) sread(W + wo[i], &w[i], 4);
    uint8_t mode = 0;
    const uint64_t G = g_scene_owner;
    if (G) sread(G + 0x2e5, &mode, 1);
    w[9] = mode;
    hr.env_palette(k_env_values, v, n_val, k_env_colors, &c[0][0], n_col, flags, w, 10 + 2 * 29);
    we_send(W);
    /* (once: each value index's mix mode, f_803e7020 (scene_env_value_get's 0 lerp, 2 step at 0.5, 4 in log2, 5 the
       min-max power blend), from the mode table the game loads) */
    if (!modes_logged) {
        modes_logged = 1;
        char line[512];
        int o = 0;
        for (int i = 0; i < n_val && o < (int)sizeof line - 16; i++)
            o += snprintf(line + o, sizeof line - o, " %#x:%u", k_env_values[i],
                          scene_env_value_mode(k_env_values[i]));
        hos_log("model mirror: env: the values' mix modes (index:mode):%s", line);
    }
    if (++applies <= 2 || applies % 300 == 0)
        hos_log("model mirror: env apply %lld at present %lld: W %#llx weight %.3f EV %.4f EV' %.4f light (%.4f, %.4f, %.4f) min el %.4f; "
                "0x2e %.1f 0x2f %.3f 6 %.4f 0x74 %.4f flag 0x75 %u; colour 5 (%.4f, %.4f, %.4f) 0x52 (%.4f, %.4f, %.4f, %.4f)",
                (long long)applies, (long long)hos_present_count, (unsigned long long)W, w[7], w[1], w[0], w[3], w[4], w[5], w[6],
                v[7], v[8], v[3], v[18], flags & 1, c[0][0], c[0][1], c[0][2], c[3][0], c[3][1], c[3][2], c[3][3]);
}

/* ---- the WorldParam (docs/graphics/injection.md "The environment contract"): wm_world_param_select 0x803edb40's entry,
   (wm, name) with the name a string object (its characters at [x1]); wm_mgr_update calls it each frame, the select
   loading Work/WorldMgr/WorldParam/<name> when the name changes. The host keeps the last name */
PATCH_AT(0x803edb40, word(0xd503237f), before, none, mirror_world_param, x1) {
    if (!level() || !hr.world_param || !x1) return;
    char name[128] = {0};
    const uint64_t p = rq(x1);
    for (size_t k = 0; p && k + 1 < sizeof name; k++)
        if (!sread(p + k, &name[k], 1) || !name[k]) break;
    hr.world_param(name);
}

/* ---- the light probes' folder (docs/graphics/light-probes.md): bake_scene_stream_update's f_80845540 formats
   "Bake/Probe/Scene/%s" and hands the request to f_80fd2c00 (0x80845bd4: x0 = [g_84ca0fa8], x1 = the request, its first
   word the path), which copies it into the probe streaming object (+0x18, read by probe_meta_parse). The entry's x1 */
PATCH_AT(0x80fd2c00, word(0xd503237f), before, none, mirror_probe_folder, x1) {
    if (!level() || !hr.probe_folder || !x1) return;
    char name[256] = {0};
    const uint64_t p = rq(x1);
    for (size_t k = 0; p && k + 1 < sizeof name; k++)
        if (!sread(p + k, &name[k], 1) || !name[k]) break;
    hr.probe_folder(name);
    hos_log("model mirror: probe folder \"%s\" at present %lld", name, (long long)hos_present_count);
}

/* ---- the models' lighting inputs (docs/graphics/injection.md "The models' lighting at the seam") */
/* (shape_user_param_write 0x800a8ae0(unit, index, words): the 16 bytes it writes into member 0xe + index of every shape
   record of the unit; model_probe_point_update writes index 6 = {slot, 0, 0, 0}, bake_unit_words_update and
   shape_bake_words_reset the bake index's words) */
/* (the bake key: bake_entry_words_build 0x83b0e200(entry, words, ..) has the entry's key at +8 (u64 guid, u32 check); its
   callers pass the words on at once, to f_83b0dcd0 (a pre-actor instance record) or to shape_bake_words_set 0x83b0e050 (a
   unit, which then calls shape_user_param_write with the unit)) */
/* (the bake options, *[g_84cd9270]: {count, rows of 0x68 bytes: +0 name, +0x60 on}; sent every 1,000 builds) */
static void bake_options_send(void) {
    static _Atomic uint32_t builds;
    if (builds++ % 1000) return;
    struct { int32_t count, pad; uint64_t rows; } t;
    if (!sread(rq(rq(hos_img_addr(0x84cd9270))), &t, sizeof t)) return;
    for (int32_t i = 0; i < t.count && i < 32; i++) {
        uint8_t row[0x68];
        if (!sread(t.rows + (uint64_t)i * sizeof row, row, sizeof row)) return;
        uint64_t at;
        uint32_t on;
        char name[64] = "";
        memcpy(&at, row, 8), memcpy(&on, row + 0x60, 4);
        if (at && !sread(at, name, sizeof name - 1)) name[0] = 0;
        hr.bake_option((uint32_t)i, name, on);
    }
}
static _Thread_local struct { uint64_t words, guid; uint32_t check, unit_next; } tl_bake;
PATCH_AT(0x83b0e200, word(0xf900003f), before, none, mirror_bake_build, x0, x1) {
    tl_bake.words = 0, tl_bake.unit_next = 0;
    if (!level() || !hr.bake_key) return;
    struct { uint64_t file, guid; uint32_t check, pad; } e;
    if (!sread(x0, &e, sizeof e) || !e.file) return;
    tl_bake.words = x1, tl_bake.guid = e.guid, tl_bake.check = e.check;
    bake_options_send();
}
/* (a pre-actor drawn as a model of its own, f_804295a0: the words at +0x10 of its record x20 go to the unit's shape param.
   The record's +0 is the placement, whose id at +0x88 makes the key) */
PATCH_AT(0x80429bd4, word(0xb90093ff), before, none, mirror_bake_record_unit, x0, x20) {
    if (!level() || !hr.bake_key || !x0) return;
    const uint64_t slot = rq(x20);
    if (slot) hr.bake_key(x0, 2, rq(slot + 0x88), 0);
}
/* (an actor's model, f_80ab5870: it builds the words itself. Its entry x21: +0 the unit, +8 the key) */
PATCH_AT(0x80ab5b74, word(0x290223ff), before, none, mirror_bake_actor_unit, x0, x21) {
    if (!level() || !hr.bake_key || !x0) return;
    struct { uint64_t guid; uint32_t check, pad; } k;
    if (sread(x21 + 8, &k, sizeof k)) hr.bake_key(x0, 0, k.guid, k.check);
    bake_options_send();
}
PATCH_AT(0x83b0e050, word(0xd503237f), before, none, mirror_bake_words_set, x1) { tl_bake.unit_next = x1 && x1 == tl_bake.words; }
PATCH_AT(0x800a8ae0, word(0xd503237f), before, none, mirror_shape_param, x0, w1, x2) {
    if (!level() || !hr.shape_param || !x0) return;
    if (tl_bake.unit_next) tl_bake.unit_next = 0, hr.bake_key(x0, 0, tl_bake.guid, tl_bake.check);
    uint32_t w[4];
    if (!sread(x2, w, sizeof w)) return;
    hr.shape_param(x0, w1, w);
}
/* (the precomputed culling, M = x19: at 0x82bdf4cc the positions are all known: the eye M+0xa0, the player's M+0xac, the base
   positions' ring M+0xf8; the list on the stack has w[sp+0x138] of them; x27: the running event. The result is read at the
   next update's entry) */
static uint32_t ru32(uint64_t a) {
    uint32_t v = 0;
    return sread(a, &v, 4) ? v : 0;
}
PATCH_AT(0x82bdf4cc, word(0x91073268), before, none, mirror_hidden_boxes_input, x19, x27, sp) {
    if (!level() || !hr.hidden_boxes_input) return;
    hr_host_hidden_boxes in = {0};
    struct { uint64_t items; int32_t capacity, first, count; } ring;
    if (!sread(x19 + 0xa0, in.eye, 12) || !sread(x19 + 0xac, in.player, 12) || !sread(x19 + 0xf8, &ring, 20)) return;
    for (int32_t i = 0; i < ring.count && i < 10; i++, in.base_count++) {
        const int32_t at = ring.first + i >= ring.capacity ? ring.first + i - ring.capacity : ring.first + i;
        if (!sread(ring.items + 12 * (uint64_t)at, in.base[i], 12)) return;
    }
    in.second_position = ru32(sp + 0x138) > 1 + (uint32_t)ring.count;
    in.event_running = x27 != 0;
    in.flags48 = ru32(x19 + 0x48), in.flags4c = ru32(x19 + 0x4c);
    in.candidates = (int32_t)ru32(x19 + 0x1b8), in.active = (int32_t)ru32(x19 + 0x1c8), in.kept = (int32_t)ru32(x19 + 0x1f8);
    in.entries = (int32_t)ru32(x19 + 0x194);
    const uint64_t stage = rq(x19 + 0x188), name = stage ? rq(stage + 0x38) : 0;
    for (size_t i = 0; name && i + 1 < sizeof in.stage && sread(name + i, in.stage + i, 1) && in.stage[i]; i++) {}
    in.stage[sizeof in.stage - 1] = 0;
    hr.hidden_boxes_input(&in);
}
PATCH_AT(0x82bde830, word(0xd503237f), before, none, mirror_hidden_boxes_check, x0) {
    if (!level() || !hr.hidden_boxes_check || !x0) return;
    static hr_host_hidden_boxes_result r;   /* (one thread runs the update) */
    memset(&r, 0, sizeof r);
    r.state = ru32(x0 + 0x50), r.flags4c = ru32(x0 + 0x4c);
    struct { uint64_t items; int32_t capacity, first, count; } ring;
    if (!sread(x0 + 0x1c0, &ring, 20)) return;
    for (int32_t i = 0; i < ring.count && i < 64; i++, r.active_count++)
        r.active[i] = rq(ring.items + 8 * (uint64_t)(ring.first + i >= ring.capacity ? ring.first + i - ring.capacity : ring.first + i));
    const uint32_t n = ru32(x0 + 0x190);
    const uint64_t list = rq(x0 + 0x198);
    for (uint32_t i = 0; i < n && i < 128; i++, r.list_count++) {
        const uint64_t e = rq(list + 8 * (uint64_t)i), set = e ? rq(e + 0x10) : 0;
        uint8_t active = 0;
        if (e) sread(e + 0xc, &active, 1);
        r.list_box[i] = e ? rq(e + 0x40) : 0;
        r.list_size[i] = (set ? ru32(set + 0x50) : 0x7fffffffu) | (active ? 0x80000000u : 0);
    }
    hr.hidden_boxes_check(&r);
}
/* (f_83b0ea10: a pre-actor record's probe point slot, x21 the record: +8 its instance, +0x18 the slot) */
PATCH_AT(0x83b0ecc8, word(0xb9001aa8), before, none, mirror_instance_probe, x21, w8) {
    if (!level() || !hr.instance_probe || !x21) return;
    const uint64_t instance = rq(x21 + 8);
    if (instance) hr.instance_probe(instance, w8);
}
/* (probe_points_set 0x82d03360(manager, slot, point): the point (x, y, z) stamped for the slot this frame) */
PATCH_AT(0x82d03360, word(0xd503237f), before, none, mirror_probe_point, w1, x2) {
    if (!level() || !hr.probe_point) return;
    float p[3];
    if (sread(x2, p, sizeof p)) hr.probe_point(w1, p);
}
/* (f_83b0dcd0(I, words): a pre-actor instance record's bake words {0, [x1], [x1+4], 0} into its object buffer at member
   0xe + n, n = [[g_84ca75f0]+0x120] (the function's own read)) */
PATCH_AT(0x83b0dcd0, word(0xd503237f), before, none, mirror_instance_bake, x0, x1) {
    if (!level() || !hr.instance_bake || !x0) return;
    if (tl_bake.words && x1 == tl_bake.words) hr.bake_key(x0, 1, tl_bake.guid, tl_bake.check);
    uint32_t w[2], n = 0;
    memcpy(&n, g_84eb1950 + 0x120, 4);
    if (sread(x1, w, sizeof w)) hr.instance_bake(x0, n, w[0], w[1]);
}
/* (bake_scene_stream_update: the player position each streaming takes, MapQuery [[g_84c9f3e0]] vfunc +0x98 then +0x30(0),
   returned in x0 (x, y) and x1 (z); NaN x: none. 0x8083fc9c the bake grid's (grid mode), 0x80840638 the probe
   streaming's (stored at [S+0x3f0]+0x20)) */
static void stream_pos(uint32_t which, uint64_t x0, uint64_t x1) {
    if (!level() || !hr.stream_position || (uint32_t)x0 == 0x7fc00000u) return;
    float p[3];
    uint32_t a = (uint32_t)x0, b = (uint32_t)(x0 >> 32), c = (uint32_t)x1;
    memcpy(&p[0], &a, 4), memcpy(&p[1], &b, 4), memcpy(&p[2], &c, 4);
    hr.stream_position(which, p);
}
PATCH_AT(0x8083fc9c, word(0x52aff808), before, none, mirror_bake_stream_pos, x0, x1) { stream_pos(0, x0, x1); }
PATCH_AT(0x80840638, word(0x52aff808), before, none, mirror_probe_stream_pos, x0, x1) { stream_pos(1, x0, x1); }

/* (the screen-space shadow's settings, engine block 0x20100: o = [scene+0xc08], w[o+0x318] (bit 0: on), f[o+0x31c] the
   ray length, w[o+0x320] the samples, f[o+0x324] the thickness, f[o+0x328] the bias, f[o+0x32c] / f[o+0x330] the start /
   end depths (0x1c bytes), read where the player and wind words are (x19 the scene, once per frame)) */
static void ss_shadow_block(uint64_t scene) {
    if (!level() || !hr.engine_block || !scene) return;
    const uint64_t o = rq(scene + 0xc08);
    uint8_t b[0x1c];
    if (o && sread(o + 0x318, b, sizeof b)) hr.engine_block(0x20100, hos_present_count, b, sizeof b);
    /* (EB_RENDERING_MODE_NOW at the compared present: the two skies' +0xa48..+0xa57 and the cube cull's +0x14 as the
       engine has them then (check values for the apply's outputs hr holds since its call)) */
    if (hos_present_count == dump_present()) {
        struct rm_now n;
        memset(&n, 0, sizeof n);
        const uint64_t sk[2] = {rq(scene + 0xc98), rq(scene + 0xca0)};
        for (int k = 0; k < 2; k++) n.sky_have[k] = sk[k] && sread(sk[k] + 0xa48, n.sky_ground[k], 0x10);
        const uint64_t cc = rq(rq(rq(g_84eb50a8 + 0x58)) + 0x30f0);
        n.cube_have = cc && sread(cc + 0x14, &n.cube_far, 4);
        sread(g_scene_owner + 0x2e5, &n.mode, 1);
        hr.engine_block(EB_RENDERING_MODE_NOW, hos_present_count, (const uint8_t *)&n, sizeof n);
    }
}

/* (the player and wind words of the procedural struct (hr/port/env_procedural_player_wind.h), as
   scene_env_procedural_update reads them at 0x804982c0..0x80498350; at 0x80498354 x19 is the scene, x9 G = *[g_84c9e740]:
   G+0x29c..+0x2ac (the player position, the PlayerGameParam word, G+0x2ac), [scene+0xb68]+0x2860..+0x287c, the wind
   speed scene+0xdf8, its direction +0xdec..+0xdf4, scene+0xeb4 and the wind clock +0xeb8 as just stored) */
PATCH_AT(0x80498354, word(0xbd550a60), before, none, mirror_player_wind, x19, x9) {
    ss_shadow_block(x19);
    if (!level() || !hr.player_wind || !x19 || !x9) return;
    float w[19];
    const uint64_t b68 = rq(x19 + 0xb68);
    if (!b68 || !sread(x9 + 0x29c, w, 20) || !sread(b68 + 0x2860, w + 5, 32) || !sread(x19 + 0xdf8, w + 13, 4) ||
        !sread(x19 + 0xdec, w + 14, 12) || !sread(x19 + 0xeb4, w + 17, 8))
        return;
    hr.player_wind(w);
}

/* (water_volume_view_list_build 0x8034cea0 (obj x0, view w1): obj and view kept at 0x8034cea8 (past the gate; the early
   exit leaves the list as it was), the port's check values read at 0x8034d4cc (the epilogue)) */
static _Thread_local uint64_t s_wv_obj;
static _Thread_local uint32_t s_wv_view;
PATCH_AT(0x8034cea8, word(0xd503237f), before, none, mirror_water_list_enter, x0, w1) { s_wv_obj = x0, s_wv_view = w1; }
/* (water_volume_view_list_build's inputs for the port (SceneInputs::WaterListInputs), engine block EB_WATER_LIST_IN,
   view 0 at the compared present: read at the entry 0x8034cea0 (x0 obj, w1 view, x2 F), before the pass gate:
   b[obj+0x290], w[obj+8], the list L = [obj+0x10] + 0xc8·(w1 < w[obj+8] ? w1 : 0) capacity w[L+4], F's side planes
   F+0x08..+0x47, view columns F+0x108..+0x147, near / far F+0x1c8 / +0x1cc; per item [[obj+0xc0] + 8i], i < w[obj+0xb8]
   (at most 0x60), struct water_in_item; then at the exit 0x8034d4cc the check values: per listed item [[L+8] + 8k] its
   block B = [[L+0x18] + 8·idx] (idx = w[item+8], + 0x40 when [item+0x18] is set), 0x70 bytes at [B+0x18] (the current
   copy, set by the call) + the layout's first member offset w[[[B+0x10]]+4]; the table's 0x600 bytes at [L+0x48] +
   w[[[L+0x40]]+4]. Sent at the exit, or at the entry when the gate (b[obj+0x290] bit 0) skips the call.
   Layout: struct water_in_head, item_count x struct water_in_item, u32 listed, listed x {u64 item, 0x70 bytes}, u32
   table size (0x600 or 0), the table) */
struct water_in_head {
    uint8_t obj_flags, pad[3];
    uint32_t view, view_count;
    int32_t capacity, item_count;
    uint32_t items_given;
    float planes[16], columns[16], near_distance, far_distance;
};
struct water_in_item {
    uint64_t item, unit18, model, instance;
    uint32_t slot, shape;
    int32_t fog_type;
    float caustics;
    uint16_t flags;
    uint8_t model_has_set, pad;
    uint32_t model_view_mask, model_view_result, pad2;
    float world[12], sphere[4], model_sphere[4], inst_sphere[4], inst_matrix[12], inst_scale[3];
    uint32_t inst_view_mask;
    uint16_t inst_flags, pad3[15];
};
_Static_assert(sizeof(struct water_in_item) == 0x100, "water_in_item");
/* What the physics has for a water volume (WaterVolumeItem::SetFromBody 0x80f29b20): its last call per item, kept from
   behind the shape's box function (0x80f29bac: x19 the item, x20 the shape's kind, x21 the body, the box at sp+8) and
   sent with the list's inputs (EB_WATER_BODIES) */
struct water_body {
    uint64_t item;
    int32_t kind;
    uint32_t has_actor;
    float box_min[3], box_max[3], body_matrix[12];
    float actor_translation[3], actor_rows[9], actor_box_min[3], actor_box_max[3];
};
enum { WATER_BODIES = 0x80 };
static struct water_body s_wb[WATER_BODIES];
static uint32_t s_wb_count;
static os_mutex s_wb_lock;
PATCH_AT(0x80f29bac, word(0x7941b268), before, none, mirror_water_body, x19, x20, x21, sp) {
    if (!level() || !hr.engine_block) return;
    struct water_body b;
    memset(&b, 0, sizeof b);
    b.item = x19, b.kind = (int32_t)x20;
    if (!sread(sp + 8, b.box_min, 24) || !sread(x21 + 0x80, b.body_matrix, 48)) return;
    const uint64_t actor = rq(x19 + 0x18);
    if (actor)
        b.has_actor = sread(actor + 0x31c, b.actor_translation, 12) && sread(actor + 0x328, b.actor_rows, 36) && sread(actor + 0x3b8, b.actor_box_min, 24);
    os_mutex_lock(&s_wb_lock);
    uint32_t i = 0;
    while (i < s_wb_count && s_wb[i].item != x19) i++;
    if (i < WATER_BODIES) {
        s_wb[i] = b;
        if (i == s_wb_count) s_wb_count++;
    }
    os_mutex_unlock(&s_wb_lock);
}
static void water_bodies_send(void) {
    static struct water_body copy[WATER_BODIES];
    os_mutex_lock(&s_wb_lock);
    const uint32_t n = s_wb_count;
    memcpy(copy, s_wb, n * sizeof copy[0]);
    os_mutex_unlock(&s_wb_lock);
    if (n) hr.engine_block(EB_WATER_BODIES, hos_present_count, (const uint8_t *)copy, n * (uint32_t)sizeof copy[0]);
}
static uint8_t s_wi_buf[sizeof(struct water_in_head) + 0x60 * sizeof(struct water_in_item) + 4 + 0x60 * 0x78 + 4 + 0x600];
static uint32_t s_wi_size;
static uint64_t s_wi_obj, s_wi_list;
static long long s_wi_present = -1;
PATCH_AT(0x8034cea0, word(0x394a4008), before, none, mirror_water_list_inputs, x0, w1, x2) {
    if (w1 != 0 || !x0 || !level() || !hr.engine_block || hos_present_count != dump_present()) return;
    if (__atomic_exchange_n(&s_wi_present, hos_present_count, __ATOMIC_ACQ_REL) == hos_present_count) return;
    struct water_in_head h;
    memset(&h, 0, sizeof h);
    sread(x0 + 0x290, &h.obj_flags, 1), sread(x0 + 8, &h.view_count, 4), sread(x0 + 0xb8, &h.item_count, 4);
    water_bodies_send();
    h.view = w1;
    const uint64_t L = rq(x0 + 0x10) + 0xc8ull * (w1 < h.view_count ? w1 : 0);
    sread(L + 4, &h.capacity, 4);
    if (x2) sread(x2 + 8, h.planes, 0x40), sread(x2 + 0x108, h.columns, 0x40), sread(x2 + 0x1c8, &h.near_distance, 4), sread(x2 + 0x1cc, &h.far_distance, 4);
    const uint32_t n = h.item_count > 0 ? (h.item_count < 0x60 ? (uint32_t)h.item_count : 0x60) : 0;
    h.items_given = n;
    const uint64_t arr = rq(x0 + 0xc0);
    uint32_t o = sizeof h;
    for (uint32_t i = 0; i < n; i++, o += sizeof(struct water_in_item)) {
        struct water_in_item *e = (struct water_in_item *)(s_wi_buf + o);
        memset(e, 0, sizeof *e);
        const uint64_t it = arr ? rq(arr + 8ull * i) : 0;
        e->item = it;
        if (!it) continue;
        e->unit18 = rq(it + 0x18), e->model = rq(it + 0xb8), e->instance = rq(it + 0xc0);
        sread(it + 8, &e->slot, 4), sread(it + 0x70, &e->shape, 4), sread(it + 0x74, &e->fog_type, 4), sread(it + 0x78, &e->caustics, 4);
        sread(it + 0xd8, &e->flags, 2), sread(it + 0x20, e->world, 0x30), sread(it + 0x50, e->sphere, 0x10);
        if (!(e->flags & 8)) continue;   /* (kFromModel: M = [item+0xb8], I = [item+0xc0]) */
        const uint64_t M = e->model, I = e->instance;
        if (M) {
            sread(M + 8, &e->model_view_mask, 4), sread(M + 0xc, &e->model_view_result, 4);
            e->model_has_set = rq(M + 0x48) != 0;
            const uint64_t sp = rq(M + 0x60);
            if (sp) sread(sp, e->model_sphere, 0x10);
        }
        if (I) {
            const uint64_t sp = rq(I + 0x28);
            if (sp) sread(sp, e->inst_sphere, 0x10);
            sread(I + 0x30, e->inst_matrix, 0x30), sread(I + 0x60, e->inst_scale, 12), sread(I + 0x70, &e->inst_view_mask, 4), sread(I + 0x86, &e->inst_flags, 2);
        }
    }
    memcpy(s_wi_buf, &h, sizeof h);
    if (!(h.obj_flags & 1)) {   /* (the gate skips the call: no check values) */
        memset(s_wi_buf + o, 0, 8);
        hr.engine_block(EB_WATER_LIST_IN, hos_present_count, s_wi_buf, o + 8);
        return;
    }
    s_wi_size = o, s_wi_list = L;
    __atomic_store_n(&s_wi_obj, x0, __ATOMIC_RELEASE);
}
/* (a block copy is in device-mapped memory, which process_vm_readv (sread) cannot read: copied directly, as
   foliage_blocks_handover does; the address is the one the call just set and wrote through) */
static int block_read(uint64_t a, void *b, size_t n) {
    if (!a || !hos_guest_range(a, n)) return 0;
    memcpy(b, GP(a), n);
    return 1;
}

/* ---- the guest objects the ports read, raw, at the compared present only (engine block EB_GUEST_OBJECTS): one entry
   per (address, size), {u64 address, u32 size, u16 tag, u16 ok} then the bytes padded to 8 (ok 0: unreadable, the
   bytes zero). hr/guest_objects.h mirrors the tags and reads the ports' fields at their engine offsets. Filled by the
   hooks below at dump_present() (any thread), sent once every writer is done, by the first hook past that present */
enum {
    SNAP_CCS_CALL = 1,      /* a cull_cpu_shapes call: {model, views, ctx, w flags, w view count, w arena slot, w seq} */
    SNAP_MODEL = 2,         /* the model 0x000..0x2ff (render::Model, cull::ViewsModel, ShapeListModel) */
    SNAP_CULL_PARAMS = 3,   /* [model+0x38] 0x40 (cull::ModelCullParams, render::ShapeListParams) */
    SNAP_LOD_BLOCKS = 4,    /* [model+0x40] 0x100 per view index (cull::ModelLodBlock) */
    SNAP_INSTANCE_SET = 5,  /* [model+0x48] 0xa0 (render::InstanceSet, cull::ViewsInstanceSet) */
    SNAP_INSTANCE_PTRS = 6, /* [X+0x10] 8 x h[X+0x22] */
    SNAP_INSTANCE = 7,      /* an instance I 0xa0 (cull::Instance, render::SetInstance) */
    SNAP_VIEW_FLAGS = 8,    /* [model+0x50] 0x20 (cull::NearViewBits, render::ModelViewFlags) */
    SNAP_SPHERE = 9,        /* [model+0x60] 0x10 */
    SNAP_LOD_OWNER = 10,    /* [model+0x88] 0x90 (lod::SceneLodSettings) */
    SNAP_ITEM_PTRS = 11,    /* [model+0x158] 8 x h[model+0xf4] */
    SNAP_ITEM = 12,         /* a shape item SI 0x90 (render::ShapeListItem, render::ShapeItem) */
    SNAP_ENTRIES = 13,      /* [model+0x100] 0x70 x h[model+0xf4] (render::ShapeWorldEntry / ShapeCullEntry) */
    SNAP_VIEW_CACHES = 14,  /* [[model+0x38]] 0x78 x b[[model+0x38]+0x20] (render::ShapeViewCache) */
    SNAP_VIEW = 15,         /* a view V 0x830 (cull::CullView, render::ShapeListView) */
    SNAP_CAMERA = 16,       /* a camera record [V+0x18+8k] 0x378 (its cull volume +0x290..) */
    SNAP_CONTEXT = 17,      /* the calc context K: +0x100..+0x13f, +0xae0..+0xdff, +0x3b00..+0x3b7f (three entries) */
    SNAP_READBACK = 18,     /* [K+0x138] + 0x5548 v + 0x54d0, 0x30 (cull::ReadbackRecord) */
    SNAP_MATERIALS = 19,    /* [[model+0x38]+8] 0x14 x the materials the items name (render::ShapeListMaterial) */
    SNAP_VARIANTS = 20,     /* [[model+0x38]+0x10] 0xc x variant count x the materials (render::MaterialViewVariant) */
    SNAP_ITEM_SLOTS = 21,   /* [SI+0x68] 0x6a8 (render::ItemSlots, the LOD lists +0x638, the LOD count +0x69c, the geometry
                               mode and mesh kind +0x69e / +0x69f, the mesh task count +0x6a4) */
    SNAP_ITEM_RUNS = 22,    /* [SI+0x78] 0x18 per view index (render::ItemSubmeshRuns), and each list's runs [L+0] (6 bytes each, up to
                               the end entry) when its LOD +0x10 is not 0xff */
    SNAP_LOD_LIST = 23,     /* [[SI+0x68]+0x638] 0x270 x b[[SI+0x68]+0x69c] (every LOD's precompiled list) */
    SNAP_UNIFORM = 24,      /* an instance's objects [I+0x90] 0x90 (render::UniformObject / InstanceConditionalBlock) */
    SNAP_QUEUE = 25,        /* a pass queue Q 0x100 (render::DrawQueue, shadow::PassQueue) */
    SNAP_QUEUE_RECORDS = 26,/* its records [Q+0x20] 8 x w[Q+0x2c], each record 0x18 (SNAP_QUEUE_RECORD) */
    SNAP_QUEUE_RECORD = 27, /* a queue record 0x18 (render::QueueRecord); its item as SNAP_ITEM */
    SNAP_KEY_RECORDS = 40,  /* a queue's key records [Q+0x38] 0xe0 x w[Q+0x40] (shadow::QueueKeyRecord), their jobs
                               [+0xd0] 8 x w[+0xc8] (SNAP_JOB_PTRS), each SNAP_RECORDED_JOB */
    SNAP_JOB_PTRS = 41,
    SNAP_EMITTER_LIST = 28, /* an emitter's live list [em+0x2c8] 16 x w[em+0x2d0] (docs/graphics/vfx.md step 3) */
    SNAP_EMITTER_BUFFER = 29,/* a bound buffer range's contents, at its GPU address (the range's address, the bind's size; at
                               most 2 MB): every storage bind (gfx_bind_storage) and vfx uniform bind (vfx_emitter_ubo_write)
                               of the compared present, as at the bind (snap_bound). The emitter buffers em+0x1b8 / +0x288 /
                               +0x2e0 and the ring buffers ([eset+0x378]+0xe8, eset+0x1d8, [em+0x88]+0xc8) are found by their
                               base [B+0x10] + stride [B+8] x copy (vfx/emitter_buffers.h) */
    SNAP_EMITTER = 42,      /* an emitter 0xc00 (vfx::VfxEmitter; +0x4f0 block, +0x7c record count, +0xa80 matrix) */
    SNAP_EMITTER_OWNER = 43,/* [em+0x88] 0x100 (its +0xc8 ring buffer) and its state [+0x30] 0x90 */
    SNAP_ESET_OWNER = 44,
    SNAP_FOL_BIND = 46,     /* a foliage named bind at the compared present (mirror_fol_bind_*): struct fol_bind; the bound
                               range's bytes as a SNAP_EMITTER_BUFFER entry at its GPU address */
    SNAP_GATHER_QUERY = 47, /* a gather query seen (mirror_gather_*): struct gather_rec; its ring of 0x90 blocks
                               [q+0x30] 0x90 x w[q+0x28] as SNAP_GATHER_BLOCKS */
    SNAP_GATHER_BLOCKS = 48,
    SNAP_MODEL_CLASS = 49,  /* per ccs model: its vtable slots and the defaults (hr/guest_objects.h kModelClass) */
    SNAP_TERA_KEEP = 51,    /* per drawn Ground record with a null rebind node: struct tera_keep (mirror_tera_keep) */
    SNAP_IMAGE_BASE = 52,   /* per present, at the first cull_cpu_shapes call (record): {u64 hos_img_addr(hos_image_base), u64 hos_image_base};
                               image ranges are snapped at their relocated (host) address */
    SNAP_PARAM_CHAIN = 50,  /* per material: the f_80d12740 view-param chain and the anim controller (kParamChain) */
    SNAP_PASS_JOB_CALL = 45,/* a pass_job_caller call at the compared present (mirror_pass_job_caller): {u64 V, u32 the pass
                               index, u32 h[V+0x54dc], the six queues [V+0x600] + 0x100 q as at the call (6 x 0x100)}; the
                               key records, job pointers and recorded jobs as then (SNAP_KEY_RECORDS ..: grown lists again) */   /* [eset+0x378] 0x100 (its +0xe8 ring buffer) */
    SNAP_SUN_SHADOW = 30,   /* the calc context's sun shadows [K+0xd60] + 0x15d0 v, v < w[K+0xd58] (cull::SunShadow) */
    SNAP_SHADOW_MODULE = 31,/* A = L + 0xae0, 0xf00 (shadow::ShadowModule; L the pipeline / calc context) */
    SNAP_SHADOW_SETTINGS = 32,/* [A+8] 0x1a40 (shadow::ShadowSettings) */
    SNAP_PASS_SLOTS = 33,   /* [A+0x600] 0x28 x w[A+0x5f8] (shadow::PassSlot) */
    SNAP_SHADOW_ENTRIES = 34,/* [A+0xef0] 0x68 x w[A+0xee8] (shadow::ShadowEntry) */
    SNAP_CASCADE_RECORDS = 35,/* a sun shadow's cascade records [F+0x390] 0x628 x w[F+0x388] */
    SNAP_QUEUE_SETS = 36,   /* [L+0x3280] 0x830 x w[L+0x3278] (shadow::QueueSet) */
    SNAP_VIEW_ELEMENT = 37, /* a view element V 0x5500 (shadow::ViewElement: its passes +0x3828, +0x54dc) */
    SNAP_RECORDED_JOB = 38, /* a recorded job 0x70 (shadow::RecordedJob) */
    SNAP_PIPELINE = 39,     /* the pipeline L's fields render_pass_desc_init reads: +0x140 0x40, +0x3270 0x20, +0x3b00 0x80, +0x3c00 0x40 */
    SNAP_ITEM_CLASS = 53,   /* per distinct shape item vtable (record): {u64 [SI] raw, its slots +0x30, +0x38, +0x40, +0x50, +0x60, +0x58
                               as guest code addresses}; the vtable's first 8 bytes as an object (once per vtable) */
    SNAP_SHAPE_DEFAULTS = 54,/* per present (record): [g_84ca3100], [g_84cb5d60], [g_84cb5d80], [g_84cb5d88], [g_84cb5d90],
                               [g_84cb5928], [g_84cb5dc0] as guest code addresses (render::ShapeListGlobals) */
    SNAP_SHAPE_INDICES = 55,/* [model+0x30] 2 x h[model+0x24] */
    SNAP_FSHP = 56,         /* an fshp F ([E+0] of a shape entry, [[SI+0x68]+8]) 0x60, its LOD meshes [F+0x18] 0x38 x b[F+0x5b],
                               each mesh's submeshes [mesh+0] 8 x h[mesh+0x34]; a shape entry's world sphere [E+0x38] 0x14 and
                               world boxes [E+0x40] 0x20 per submesh of every LOD */
    SNAP_BLOCKS_CLASS = 57, /* per model (record, region G): {u64 model, its vtable slots +0xc8, +0x1e8, +0x2a8, +0x2b0, +0x320
                               as guest code addresses} */
    SNAP_BLOCKS_DEFAULTS = 58,/* per present (record, region G): [g_84ca3150], [g_84ca3160], [g_84ca30f8], [g_84ca30c8] as guest
                               code addresses; and (objects) the member table [[[g_84cb5a08]]+0xa0] 0xc0 */
    SNAP_SHAPE_SLOTS = 59,  /* region G, per shape entry E ([m+0x100] + 0x70 e): its slot records [E+0x20] 0x48 x n (n: b[E+0xf]
                               x b[E+0xc] when b[E+0xd], else the ring's copy count (h[m+0x14] >> 2) & 3, at least 1), each
                               slot's NVNbuffer [slot+8] 0x18 and its pool [NB+8] 0x28, the slot's block at the pool's CPU
                               mapping (cpu, else mem) + [NB+0x10], 0x100 (dev 3), the staging [E+0x50] (sbfx 0, 34 of
                               [E+0x58]) & ~3 bytes (<= 0x100); the model's shape records [m+0x160] 0x10 x h[m+0xf4] */
    SNAP_SKELETON = 60,     /* region G: the skeleton S = [m+0xf8] 0x48, its resource [S] 0x40, the index table [res+0x18] 2 x
                               (h[res+0x3a] + h[res+0x3c]), the inverse binds [res+0x20] 0x30 x h[res+0x3a], the world [S+0x20]
                               0x40 x h[res+0x38], the bones [S+0x10] 0x58 x and records [S+0x18] 0x60 x that count, the
                               buffer records [S+0x38] 0x48 x the ring's copy count */
    SNAP_DRAWER_TABLE = 61, /* per present (record): the instanced drawer table 0x84c304a0, 512 x {u64 function, i64 adjust}
                               (an Itanium pointer to member; the function as a guest code address when adjust bit 0 is
                               clear, else the vtable offset as read; render/occlusion_gated_draw_types.h DrawerEntry) */
    SNAP_VFX_CALL = 62,     /* a draw_method_dispatch call (record): struct vfx_call (mirror_vfx_dispatch) */
    SNAP_VFX_METHOD = 63,   /* its vfx_draw_method call (record): struct vfx_method, then the sorted list's n entries (16 bytes) */
    SNAP_VFX_OUT = 64,      /* an engine output the draw path's hooks hand over (record): struct vfx_out */
    SNAP_VFX_OBJ = 65,      /* the draw path's objects (mirror_vfx_walk: the sizes there) */
    SNAP_VFX_CODE = 66,     /* (record) {u64 field address, u64 its value as a guest address}: the walked objects' vtables and
                               function pointers */
    SNAP_VFX_SORT = 67,     /* a vfx_particle_sort_runs result (record): struct vfx_sort, then count x 8 bytes of the run buffer */
    SNAP_QUEUE_BUILD = 68,  /* draw_queues_build 0x800738e0's manager (record): {u64 M, u64 tls slot word}, at the first
                               thread's entry with the other threads held at theirs (mirror_queue_build) */
    SNAP_QUEUE_OBJ = 69,    /* its inputs (mirror_queue_build: the sizes there) */
    SNAP_VIEW_PASSES = 70,  /* a view's pass setup call f_80553cd0 (record): {L, E, a0}, the key frame, the format table */
    SNAP_VIEW_PASSES_OBJ = 71,  /* its inputs (mirror_view_passes) */
    SNAP_VFX_EMITTER_QUERY = 72,/* f_83613830 (E, 0x13)'s result in pass_tone_target_gate (record): {E, result} */
    SNAP_ITEM_ENTRIES = 73, /* a shape item's program entries [SI+0x60] b[SI+0x5f] x (1 + the largest slot entry sb[SI+0x3b+s],
                               s < 23) (render::ProgramEntry at +0 / +8 of each; draw_material_bind_entry) */
    SNAP_VIEW_BLOCK_LIST = 74,/* a model's per-view block list [[m+0x40] + 0x100 v + 0x68] 0x58 (render::ViewBlockList) */
    SNAP_KEY_MASK_FN = 75,  /* (record) per pass key K of a view pass setup (E's 0x23 keys E+0x3828+0xd0i+8, the probe set's
                               keys [X+0x250]+0xc0j): {u64 K, u64 [[K+0x50]+0x10] as a guest code address} (render_job_record
                               0x80085c98..0x80085ca0, the job mask's function) */
    SNAP_LOOP_DEFAULTS = 77,/* per present (record): the record loop clone 0x80's devirtualised defaults [g_84ca3468] (a model's
                               block count function, inlined as w[m+0xc8]) and [g_84cb5d50] (an item drawer, inlined) as guest
                               code addresses (render_job_record 0x80086b4c, 0x80086ab0) */
    SNAP_MATERIAL_COPY = 78,/* region G, ubo_material_copy_write 0x8009b7b0's inputs per material M (h[m+0xf6]; [[m+0x110] + 8k],
                               else [m+0x108] + 0x80k): M 0x80, its shading [M] 0xa8, [sh+0x10] 8, X = [[sh+0x10]] 0x50, the
                               block offsets [sh+0x60] 4 x h[X+0x4a], the shading's mask [sh+0x80] 4 x words, the dirty
                               masks [M+0x10] 4 x w[M+0x24] and [M+0x18] 4 x w[M+0x24] x w[M+0x20], the buffer records
                               [M+0x40] 0x48 x w[M+0x20] with each one's NVNbuffer, pool and block (q[M+0x60] bytes, <= 0x1000,
                               dev 3), the value store [M+0x48] (the largest record value offset + 0x40); [m+0x110] 8 x n */
    SNAP_VFX_TEXDESC = 80,  /* (record) a descriptor id the effects bind (mirror_vfx_texture_handle): struct vfx_texdesc */
    SNAP_OCCLUSION = 82,    /* (record) pass_occlusion_depth's game-logic inputs and the query set (mirror_occlusion_inputs): struct occlusion_rec */
    SNAP_CAMERA_ALPHA = 83, /* (record) f_80291fc0's (the camera alpha renderer's) game-logic inputs (mirror_camera_alpha): struct camalpha_rec */
    SNAP_CUBE_FACE_SET = 86,/* region E1's inputs, once a present at the first cull call: [ctx+0x2f08], its +0x540, [ctx+0x30f0] = M
                               (0x12b8), M's face cameras [M+0xf20 + 8k] 0x268 each (k below w[M+0xf18]) */
    SNAP_ENV_CUBE = 84,     /* (record) the env cube capture's memory (mirror_env_cube_gate, kind 0) and the gate's query
                               result (mirror_env_cube_query, kind 1): a header, then segments (see the hooks) */
    SNAP_CLUSTER = 81,      /* (record) view_frustum_cluster_dispatch's game-logic inputs at pass_compute_242's call
                               (mirror_cluster_inputs): struct cluster_rec, then its variable parts */
    SNAP_MATERIAL_RECORDS = 79,/* (record) per parameter table X: {u64 [X+0x20], u64 h[X+0x4a]}, then the records 0x18 each
                               with +0 (the converter) as a guest code address */
    SNAP_PASS_OBSERVER = 76,/* (record) per view element E of a view pass setup, its observer at E+0x568 as guest code
                               addresses (record_loop_plain's state class event, 0x80089978..): {u64 E, notify [[E+0x568]],
                               enabled [[E+0x568]+0x10], the member function (virtual, w[E+0x580] bit 0: [[E+0x570 +
                               (q[E+0x580] >> 1)] + q[E+0x578]], else q[E+0x578]), then [g_84cb5d98] [g_84caa400] [g_84caa3f8]
                               [g_84caa3d8]} */
};
enum { kSnapCap = 128u << 20, kSnapSlots = 1u << 18 };
static uint8_t s_snap_buf[kSnapCap];
static volatile uint32_t s_snap_used, s_snap_writers, s_snap_dropped;
static volatile int s_snap_sent;
static int snap_on(void) { return hr.engine_block && hos_present_count == dump_present() && !s_snap_sent; }
/* (sends the objects once no writer is inside snap: at the compared present's fence (at_fence), before the host takes
   the frame's state (hr_host_mirror_draw copies the engine blocks then: a block sent later is not in that frame's
   draw), waiting out the writers; else, when nothing reached the fence, once the compared present is past. What the
   present writes after its fence (its render jobs, when they run behind it) is not taken) */
static void snap_flush(int at_fence) {
    const long long d = dump_present();
    if (d < 0 || s_snap_sent || !hr.engine_block) return;
    if (at_fence ? hos_present_count != d : hos_present_count <= d) return;
    if (at_fence)
        for (int spin = 0; spin < 100000000 && __atomic_load_n(&s_snap_writers, __ATOMIC_ACQUIRE); spin++) {}
    if (__atomic_load_n(&s_snap_writers, __ATOMIC_ACQUIRE)) return;
    int z = 0;
    if (!__atomic_compare_exchange_n(&s_snap_sent, &z, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
    uint32_t n = __atomic_load_n(&s_snap_used, __ATOMIC_ACQUIRE);
    if (n > kSnapCap) n = kSnapCap;
    hos_log("model mirror: guest objects of present %lld: %u bytes (%u entries dropped: the buffer full), sent %s", d, n, s_snap_dropped,
            at_fence ? "at its fence" : "after it");
    if (n) hr.engine_block(EB_GUEST_OBJECTS, d, s_snap_buf, n);
}
/* (one object: 1 when taken now, 0 when taken before (the same address and size), off or full; dev 1: a block copy in
   device-mapped memory, read directly as block_read does; dev 2: a GPU address, read through the memory pool's CPU
   mapping (runtime/nvn_native.c nvn_gpu_read: the bytes nvnBufferMap's pointer reaches)) */
/* (dev 3: a, a pool's CPU mapping (nvnMemoryPoolMap's pointer, which the process may not read: a host-cached pool's
   Vulkan mapping), read through the GPU address of the map holding it (nvn_gpu_maps_list, nvn_gpu_read); kept at a) */
static int snap_cpu_map_read(uint64_t a, void *dst, uint32_t n) {
    if (sread(a, dst, n)) return 1;   /* (readable directly: guest memory) */
    static uint64_t maps[16384][3];
    static os_mutex lock = OS_MUTEX_INIT;
    os_mutex_lock(&lock);
    const size_t k = nvn_gpu_maps_list(maps, 16384);
    int ok = 0;
    for (size_t i = 0; i < k && !ok; i++)
        if (maps[i][1] && maps[i][1] <= a && a + n <= maps[i][1] + maps[i][2]) ok = nvn_gpu_read(maps[i][0] + (a - maps[i][1]), dst, n), ok = ok ? 1 : -1;
    os_mutex_unlock(&lock);
    return ok > 0;
}
/* (one object's bytes by dev (above); 1: read, 0: unreadable) */
static uint16_t snap_read(uint64_t a, void *dst, uint32_t n, int dev) {
    return (uint16_t)(dev == 3 ? snap_cpu_map_read(a, dst, n) : dev == 2 ? nvn_gpu_read(a, dst, n) : dev ? block_read(a, dst, n) : sread(a, dst, n));
}

/* ---- the registration objects every present (EB_GUEST_DELTA, struct guest_delta_head in hrhost/engine_blocks.h): the
   walks above (ccs_snapshot, snap_shadow_module) run at every present, taking the objects of the registration tags
   (fs_tag: the model and item graph, the shadow module and its settings, the shape, slot and material objects); an
   object whose bytes hash as the last sent present's is not sent again, one the walk did not reach is sent as gone. hr
   keeps the copy (hr/guest_objects.h apply_delta), so the ports that need these objects have them at every present.
   The window: a present's walk is taken while hos_present_count is the present its fence opened (the last fence's
   present + 1); its fence sends the delta. A present whose fence did not come in its window is dropped (the copy stays
   the last sent present's). Two tables {key, address, hash, size, tag, ok}: this present's (also the walk's dedup) and
   the last sent present's */
/* (and for the cull every present (N5, hr/cull_shapes_port.cpp): the model class records 49, the view parameter chains
   50, the image base 52, the item class records 53, region E2's defaults 54, the instanced drawer table 61, region
   E1's face set 86, the query pool's part the cull reads 88 (SNAP_QUERY_FRAME; not the pool's whole ring, tag 25, MBs),
   and region G's skeletons 60 and material records 79 (its per-unit blocks every present)) */
/* (and for the queues and render jobs every present (N8, hr/queue_jobs_port.cpp, hr/job_record_port.cpp): the queue
   build 68 / 69, the view pass setups 70 / 71, the vfx emitter query 72, the keys' mask functions 75, the passes'
   observers 76, the record loop's defaults 77 and draw_shape's inputs 87) */
static int fs_tag(uint16_t t) {
    return (t >= 1 && t <= 24) || t == 31 || t == 32 || (t >= 49 && t <= 50) || (t >= 52 && t <= 59) || t == 61 || t == 73 || t == 74 ||
           t == 60 || t == 78 || t == 79 || t == 86 || t == 88 || (t >= 68 && t <= 72) || (t >= 75 && t <= 77) || t == 87;
}
enum { kFsSlots = 1u << 17, kFsCap = 64u << 20, kFsHead = (uint32_t)sizeof(struct guest_delta_head) };
struct fs_slot { uint64_t key, a, hash; uint32_t size; uint16_t tag, ok; };
static struct fs_slot s_fs_tab[2][kFsSlots];
static uint8_t s_fs_buf[kFsCap];
static int s_fs_cur, s_fs_first = 1;
static volatile long long s_fs_present = -1;
static volatile uint32_t s_fs_used = kFsHead, s_fs_writers, s_fs_seq, s_fs_changed, s_fs_records, s_fs_dropped;
static volatile uint64_t s_fs_changed_bytes;
static int fs_open(void) { return hr.engine_block && __atomic_load_n(&s_fs_present, __ATOMIC_ACQUIRE) == hos_present_count; }
static int fs_enter(void) {
    if (!hr.engine_block) return 0;
    __atomic_fetch_add(&s_fs_writers, 1, __ATOMIC_ACQ_REL);
    if (__atomic_load_n(&s_fs_present, __ATOMIC_ACQUIRE) == hos_present_count) return 1;
    __atomic_fetch_sub(&s_fs_writers, 1, __ATOMIC_ACQ_REL);
    return 0;
}
static void fs_leave(void) { __atomic_fetch_sub(&s_fs_writers, 1, __ATOMIC_ACQ_REL); }
static uint64_t fs_key(uint64_t a, uint32_t size, uint16_t tag) { return (a ^ ((uint64_t)size << 44) ^ ((uint64_t)tag << 58)) | 1; }
static uint32_t fs_home(uint64_t key) { return (uint32_t)((key * 0x9e3779b97f4a7c15ull) >> 47) & (kFsSlots - 1); }
static const struct fs_slot *fs_find(const struct fs_slot *t, uint64_t key, uint64_t a, uint32_t size, uint16_t tag) {
    for (uint32_t probe = 0, h = fs_home(key); probe < 64; probe++, h = (h + 1) & (kFsSlots - 1)) {
        if (!t[h].key) return NULL;
        if (t[h].key == key && t[h].a == a && t[h].size == size && t[h].tag == tag) return &t[h];
    }
    return NULL;
}
static uint64_t fs_hash(const uint8_t *p, uint32_t n) {
    uint64_t h = 0x9e3779b97f4a7c15ull ^ n, w;
    uint32_t i = 0;
    for (; i + 8 <= n; i += 8) memcpy(&w, p + i, 8), h = (h ^ w) * 0xff51afd7ed558ccdull, h ^= h >> 32;
    if (i < n) w = 0, memcpy(&w, p + i, n - i), h = (h ^ w) * 0xff51afd7ed558ccdull, h ^= h >> 32;
    return h;
}
/* (an entry into the delta: 0 when the buffer is full) */
static int fs_put(uint64_t a, uint32_t size, uint16_t tag, uint16_t ok, const void *b) {
    const uint32_t need = 16 + (b ? (size + 7) & ~7u : 0);
    const uint32_t o = __atomic_fetch_add(&s_fs_used, need, __ATOMIC_ACQ_REL);
    if (o + need > kFsCap || o + need < o) return __atomic_fetch_add(&s_fs_dropped, 1, __ATOMIC_RELAXED), 0;
    uint8_t *e = s_fs_buf + o;
    memcpy(e, &a, 8), memcpy(e + 8, &size, 4), memcpy(e + 12, &tag, 2), memcpy(e + 14, &ok, 2);
    if (b) memset(e + 16 + size, 0, need - 16 - size), memcpy(e + 16, b, size);
    return 1;
}
/* (one object of the present's walk: 1 when taken now, 0 when taken before this present, not a registration tag, the
   window closed or the table full) */
static int fs_obj(uint64_t a, uint32_t size, uint16_t tag, int dev) {
    if (!fs_tag(tag) || !fs_enter()) return 0;
    static _Thread_local uint8_t *tb;
    static _Thread_local uint32_t tcap;
    struct fs_slot *cur = s_fs_tab[s_fs_cur], *s = NULL;
    const uint64_t key = fs_key(a, size, tag);
    int took = 0;
    for (uint32_t probe = 0, h = fs_home(key); probe < 64 && !s; probe++, h = (h + 1) & (kFsSlots - 1)) {
        uint64_t k = __atomic_load_n(&cur[h].key, __ATOMIC_ACQUIRE);
        if (!k && __atomic_compare_exchange_n(&cur[h].key, &k, key, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) s = &cur[h];
        else if (k == key) {
            while (!__atomic_load_n(&cur[h].size, __ATOMIC_ACQUIRE)) {}   /* (its taker is filling it) */
            if (cur[h].a == a && cur[h].tag == tag) goto out;
        }
    }
    if (!s) {
        __atomic_fetch_add(&s_fs_dropped, 1, __ATOMIC_RELAXED);
        goto out;
    }
    if (tcap < size) {
        free(tb);
        tcap = (size + 0xffffu) & ~0xffffu, tb = malloc(tcap);
    }
    const uint16_t ok = tb ? snap_read(a, tb, size, dev) : 0;
    if (!ok && tb) memset(tb, 0, size);
    const uint64_t hash = (tb ? fs_hash(tb, size) : 0) ^ ok;
    const struct fs_slot *was = fs_find(s_fs_tab[s_fs_cur ^ 1], key, a, size, tag);
    s->a = a, s->tag = tag, s->ok = ok, s->hash = hash;
    if ((!was || was->hash != hash) && tb) {
        if (fs_put(a, size, tag, ok, tb))
            __atomic_fetch_add(&s_fs_changed, 1, __ATOMIC_RELAXED), __atomic_fetch_add(&s_fs_changed_bytes, size, __ATOMIC_RELAXED);
        else s->hash = ~hash;   /* (not sent: sent at the next present) */
    }
    __atomic_store_n(&s->size, size, __ATOMIC_RELEASE);
    took = 1;
out:
    fs_leave();
    return took;
}
static void fs_record(uint16_t tag, const void *b, uint32_t size) {
    if (!fs_tag(tag) || !fs_enter()) return;
    const uint32_t seq = __atomic_fetch_add(&s_fs_seq, 1, __ATOMIC_RELAXED);
    if (fs_put(0xffffull << 48 | (uint64_t)tag << 32 | seq, size, tag, 1, b)) __atomic_fetch_add(&s_fs_records, 1, __ATOMIC_RELAXED);
    fs_leave();
}
/* (at every fence (main thread): closes the window, sends the present's delta when the window was this present's, opens
   the next present's) */
static void fs_flush(void) {
    if (!hr.engine_block) return;
    const long long pc = hos_present_count, was = __atomic_exchange_n(&s_fs_present, -1, __ATOMIC_ACQ_REL);
    for (int spin = 0; spin < 100000000 && __atomic_load_n(&s_fs_writers, __ATOMIC_ACQUIRE); spin++) {}
    if (__atomic_load_n(&s_fs_writers, __ATOMIC_ACQUIRE)) return;   /* (a writer still in: the next fence takes it up) */
    struct fs_slot *cur = s_fs_tab[s_fs_cur], *prev = s_fs_tab[s_fs_cur ^ 1];
    if (was == pc && pc >= 0) {
        struct guest_delta_head hd = {.present = pc, .first = (uint32_t)s_fs_first};
        uint32_t gone_by[128] = {0};
        for (uint32_t i = 0; i < kFsSlots; i++) {
            const struct fs_slot *s = &cur[i];
            if (s->key && s->size) hd.objects++, hd.bytes += s->size;
            const struct fs_slot *p = &prev[i];
            if (!s_fs_first && p->key && p->size && !fs_find(cur, p->key, p->a, p->size, p->tag) && fs_put(p->a, p->size, p->tag, kGuestGone, NULL))
                hd.gone++, gone_by[p->tag & 127]++;
        }
        hd.changed = s_fs_changed, hd.changed_bytes = s_fs_changed_bytes, hd.records = s_fs_records, hd.dropped = s_fs_dropped;
        const uint32_t n = s_fs_used < kFsCap ? s_fs_used : kFsCap;
        memcpy(s_fs_buf, &hd, sizeof hd);
        hr.engine_block(EB_GUEST_DELTA, pc, s_fs_buf, n);
        if (s_fs_first || hd.dropped || pc % 600 == 0 || pc == dump_present())
            hos_log("model mirror: registration objects of present %lld: %u objects, %llu bytes; sent %u changed (%llu bytes), %u gone, "
                    "%u records%s, %u dropped (the table or the buffer full)", pc, hd.objects, (unsigned long long)hd.bytes, hd.changed,
                    (unsigned long long)hd.changed_bytes, hd.gone, hd.records, hd.first ? " (the first)" : "", hd.dropped);
        if (pc == dump_present()) {
            char gl[512] = "";
            for (int t = 0, o = 0; t < 128 && o < (int)sizeof gl - 16; t++)
                if (gone_by[t]) o += snprintf(gl + o, sizeof gl - o, " %d:%u", t, gone_by[t]);
            hos_log("model mirror: registration objects of present %lld gone by tag:%s", pc, gl);
        }
        s_fs_first = 0;
        s_fs_cur ^= 1, cur = prev;   /* (this present's table is the last sent's now) */
    }
    memset(cur, 0, sizeof s_fs_tab[0]);
    s_fs_used = kFsHead, s_fs_seq = 0, s_fs_changed = 0, s_fs_changed_bytes = 0, s_fs_records = 0, s_fs_dropped = 0;
    __atomic_store_n(&s_fs_present, pc + 1, __ATOMIC_RELEASE);
}

/* (one object: the registration objects' copy (fs_obj) at every present; at the compared present, the snapshot too) */
static int snap_obj(uint64_t a, uint32_t size, uint16_t tag, int dev) {
    if (!a || !size || size > (8u << 20) || a >= 0xffffull << 48) return 0;   /* (that range: the records' addresses) */
    const int fs = fs_obj(a, size, tag, dev);
    if (!snap_on()) return fs;
    __atomic_fetch_add(&s_snap_writers, 1, __ATOMIC_ACQ_REL);
    int took = 0;
    {   /* (taken before: the same address, size and tag; the key only places it) */
        static struct fs_slot tab[kSnapSlots];
        const uint64_t key = fs_key(a, size, tag);
        uint32_t h = (uint32_t)((key * 0x9e3779b97f4a7c15ull) >> 47) & (kSnapSlots - 1);
        for (uint32_t probe = 0; probe < 64; probe++, h = (h + 1) & (kSnapSlots - 1)) {
            uint64_t cur = __atomic_load_n(&tab[h].key, __ATOMIC_ACQUIRE);
            if (!cur && __atomic_compare_exchange_n(&tab[h].key, &cur, key, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                tab[h].a = a, tab[h].tag = tag;
                __atomic_store_n(&tab[h].size, size, __ATOMIC_RELEASE);
                break;
            }
            if (cur != key) continue;
            while (!__atomic_load_n(&tab[h].size, __ATOMIC_ACQUIRE)) {}   /* (its taker is filling it) */
            if (tab[h].a == a && tab[h].size == size && tab[h].tag == tag) goto out;
        }
    }
    {
        const uint32_t need = 16 + ((size + 7) & ~7u);
        const uint32_t o = __atomic_fetch_add(&s_snap_used, need, __ATOMIC_ACQ_REL);
        if (o + need > kSnapCap || o + need < o) {
            __atomic_fetch_add(&s_snap_dropped, 1, __ATOMIC_RELAXED);
            goto out;
        }
        uint8_t *e = s_snap_buf + o;
        uint16_t ok = snap_read(a, e + 16, size, dev);
        if (!ok) memset(e + 16, 0, need - 16);
        else if (need - 16 > size) memset(e + 16 + size, 0, need - 16 - size);
        memcpy(e, &a, 8), memcpy(e + 8, &size, 4), memcpy(e + 12, &tag, 2), memcpy(e + 14, &ok, 2);
        took = 1;
    }
out:
    __atomic_fetch_sub(&s_snap_writers, 1, __ATOMIC_ACQ_REL);
    return took | fs;
}
/* (a record of the hooks' own: its bytes at the synthetic address 0xffff << 48 | tag << 32 | sequence) */
static volatile uint32_t s_snap_seq;
static void snap_record(uint16_t tag, const void *b, uint32_t size) {
    fs_record(tag, b, size);
    if (!snap_on()) return;
    __atomic_fetch_add(&s_snap_writers, 1, __ATOMIC_ACQ_REL);
    const uint32_t seq = __atomic_fetch_add(&s_snap_seq, 1, __ATOMIC_RELAXED);
    const uint64_t a = 0xffffull << 48 | (uint64_t)tag << 32 | seq;
    const uint32_t need = 16 + ((size + 7) & ~7u);
    const uint32_t o = __atomic_fetch_add(&s_snap_used, need, __ATOMIC_ACQ_REL);
    if (o + need > kSnapCap || o + need < o) __atomic_fetch_add(&s_snap_dropped, 1, __ATOMIC_RELAXED);
    else {
        uint8_t *e = s_snap_buf + o;
        const uint16_t ok = 1;
        memset(e + 16, 0, need - 16), memcpy(e + 16, b, size);
        memcpy(e, &a, 8), memcpy(e + 8, &size, 4), memcpy(e + 12, &tag, 2), memcpy(e + 14, &ok, 2);
    }
    __atomic_fetch_sub(&s_snap_writers, 1, __ATOMIC_ACQ_REL);
}
/* (an NVNbuffer NB's block of n bytes at its pool's CPU mapping (cpu, else mem) + off, with NB 0x18 and the pool 0x28) */
static void snap_nvn_block(uint64_t NB, uint32_t n, uint16_t tag) {
    if (!NB || !snap_obj(NB, 0x18, tag, 0)) return;
    const uint64_t pool = rq(NB + 8), off = rq(NB + 0x10);
    if (!pool) return;
    snap_obj(pool, 0x28, tag, 0);
    const uint64_t cpu = rq(pool + 0x20), mem = rq(pool + 8), base = cpu ? cpu : mem;
    if (base) snap_obj(base + off, n, tag, 3);
}
/* (region G: a shape entry's slot records, their blocks and its staging (SNAP_SHAPE_SLOTS)) */
static void snap_shape_slots(uint64_t E, uint32_t ncopy) {
    uint8_t b[4] = {0, 0, 0, 0};   /* (+0xc copy_count, +0xd per_view, +0xe enabled, +0xf view_stride) */
    if (!sread(E + 0xc, b, 4)) return;
    const uint32_t ns = b[1] ? (uint32_t)(b[0] ? b[0] : 1) * (b[3] ? b[3] : 1) : ncopy;
    const uint64_t sl = rq(E + 0x20);
    if (sl && ns <= 256 && (snap_obj(sl, 0x48u * ns, SNAP_SHAPE_SLOTS, 0), 1))
        for (uint32_t i = 0; i < ns; i++) snap_nvn_block(rq(sl + 0x48ull * i + 8), 0x100, SNAP_SHAPE_SLOTS);
    const uint64_t st = rq(E + 0x50);
    const int64_t sz = ((int64_t)(rq(E + 0x58) << 30) >> 30) & ~3ll;   /* (sbfx 0, 34) */
    if (st && sz > 0) snap_obj(st, sz > 0x100 ? 0x100 : (uint32_t)sz, SNAP_SHAPE_SLOTS, 0);
}
/* (region G: the skeleton's palette inputs (SNAP_SKELETON)) */
static void snap_skeleton(uint64_t S, uint32_t ncopy) {
    if (!S) return;   /* (snap_obj is 0 for an object already taken: a resource shared by several skeletons) */
    snap_obj(S, 0x48, SNAP_SKELETON, 0);
    const uint64_t res = rq(S);
    uint16_t c[3] = {0, 0, 0};   /* (+0x38 bones, +0x3a smooth, +0x3c rigid) */
    if (!res) return;
    snap_obj(res, 0x40, SNAP_SKELETON, 0);
    if (!sread(res + 0x38, c, 6) || c[0] > 4096) return;
    snap_obj(rq(res + 0x18), 2u * (c[1] + c[2]), SNAP_SKELETON, 0);
    snap_obj(rq(res + 0x20), 0x30u * c[1], SNAP_SKELETON, 0);
    snap_obj(rq(S + 0x20), 0x40u * c[0], SNAP_SKELETON, 0);
    snap_obj(rq(S + 0x10), 0x58u * c[0], SNAP_SKELETON, 0);
    snap_obj(rq(S + 0x18), 0x60u * c[0], SNAP_SKELETON, 0);
    snap_obj(rq(S + 0x38), 0x48u * ncopy, SNAP_SKELETON, 0);
}
/* (region G: the materials' c5 copy inputs, SNAP_MATERIAL_COPY / SNAP_MATERIAL_RECORDS) */
static void snap_material_copy(uint64_t m) {
    uint16_t nm = 0;
    sread(m + 0xf6, &nm, 2);
    if (nm > 256) nm = 256;
    const uint64_t mp = rq(m + 0x110), ma = rq(m + 0x108);
    if (mp && nm) snap_obj(mp, 8u * nm, SNAP_MATERIAL_COPY, 0);
    for (uint32_t k = 0; k < nm; k++) {
        const uint64_t M = mp ? rq(mp + 8ull * k) : ma ? ma + 0x80ull * k : 0;
        if (!M) continue;
        snap_obj(M, 0x80, SNAP_MATERIAL_COPY, 0);
        const uint64_t sh = rq(M), tp = sh ? rq(sh + 0x10) : 0, X = tp ? rq(tp) : 0;
        if (!X) continue;
        snap_obj(sh, 0xa8, SNAP_MATERIAL_COPY, 0), snap_obj(tp, 8, SNAP_MATERIAL_COPY, 0), snap_obj(X, 0x50, SNAP_MATERIAL_COPY, 0);
        uint16_t np = 0;
        sread(X + 0x4a, &np, 2);
        if (np > 512) continue;
        const uint64_t recs = rq(X + 0x20);
        uint32_t vmax = 0;
        if (recs && np) {
            uint8_t rb[16 + 512 * 0x18];
            const uint64_t hd[2] = {recs, np};
            memcpy(rb, hd, 16);
            if (!sread(recs, rb + 16, 0x18u * np)) continue;
            for (uint32_t i = 0; i < np; i++) {
                uint8_t *r = rb + 16 + 0x18u * i;
                uint64_t f = 0;
                uint16_t vo = 0;
                memcpy(&f, r, 8), memcpy(&vo, r + 0x10, 2);
                if (f) f = guest_of(hos_code_ptr_as_guest(f)), memcpy(r, &f, 8);
                if (vo > vmax) vmax = vo;
            }
            snap_record(SNAP_MATERIAL_RECORDS, rb, 16 + 0x18u * np);
        }
        if (np) snap_obj(rq(sh + 0x60), 4u * np, SNAP_MATERIAL_COPY, 0), snap_obj(rq(sh + 0x80), 4u * ((np + 31u) / 32u), SNAP_MATERIAL_COPY, 0);
        int32_t cc = 0, w = 0;
        sread(M + 0x20, &cc, 4), sread(M + 0x24, &w, 4);
        if (w > 0 && w < 64 && cc > 0 && cc <= 8)
            snap_obj(rq(M + 0x10), 4u * w, SNAP_MATERIAL_COPY, 0), snap_obj(rq(M + 0x18), 4u * w * cc, SNAP_MATERIAL_COPY, 0);
        const uint64_t bs = rq(M + 0x60), bufs = rq(M + 0x40);
        if (bufs && bs && cc > 0 && cc <= 8 && snap_obj(bufs, 0x48u * cc, SNAP_MATERIAL_COPY, 0))
            for (int32_t c = 0; c < cc; c++) snap_nvn_block(rq(bufs + 0x48ull * c + 8), bs > 0x1000 ? 0x1000 : (uint32_t)bs, SNAP_MATERIAL_COPY);
        const uint64_t vals = rq(M + 0x48);
        if (vals && np) snap_obj(vals, vmax + 0x40, SNAP_MATERIAL_COPY, 0);
    }
}
/* (an fshp and its LOD meshes, SNAP_FSHP) */
static void snap_fshp(uint64_t F) {
    uint8_t nl = 0;
    if (F && snap_obj(F, 0x60, SNAP_FSHP, 0) && sread(F + 0x5b, &nl, 1) && nl && snap_obj(rq(F + 0x18), 0x38u * nl, SNAP_FSHP, 0))
        for (uint32_t l = 0; l < nl; l++) {   /* (each LOD mesh's submeshes [mesh+0] 8 x h[mesh+0x34]: the run lists) */
            const uint64_t M = rq(F + 0x18) + 0x38ull * l;
            uint16_t ns = 0;
            if (sread(M + 0x34, &ns, 2) && ns) snap_obj(rq(M), 8u * ns, SNAP_FSHP, 0);
        }
}
/* (draw_shape 0x8008f8e0's inputs, SNAP_DRAW_SHAPE records: a header {u32 kind, u32 segments, u64 SI or 0, u64 0}, then
   segments {u64 address, u32 size, u32 0, the bytes padded to 8}, each at the address the code reads; code pointers the
   code compares with fixed functions as their image addresses (f_draw_delegate_invoke_gated, f_draw_delegate_gate_slot30,
   f_draw_delegate_gate_slot58), else as held.
   Kind 0, per item SI whose drawer [[SI]+0x58] is f_draw_shape: the delegate D = [SI+0x88] 0x28 (its member function
   D+0x18 again, translated, when not virtual), its invoke cell [D+8],
   the member's this (0x28), its vtable slots +0x20 / +0x30 / +0x58 and, virtual, the resolved function; T = [this+0x18]
   +0 / +0x288..+0x297 / +0x1e28..+0x1e37, the tables [T+0x1e30] (0xf8 each) and [T+0x290] (0xc each), [this+0x20]+0x50.
   Kind 1, once a present: g_84cd9190, g_84ca3020, g_84eb0cf8 (G: +0x68 -> +0x150 / +0x158 and its table, +0xaa8, +0x200),
   g_84e42540 (F: +0x141, +0x2b0, [[F+0xf0]+0x338]+8).) */
enum { SNAP_DRAW_SHAPE = 87 };
/* (the occlusion query pool's part the cull reads, at every present (N5; the whole ring stays tag 25, at the compared
   present only): the pool slot and the pool P 0x140, its flags [P+0x70] w[P+0x68] bytes, the block the present's first
   allocation takes (b[P+0xe8]: [P+0x130] + 0x80 i), and every block a walked view record names (pQueryBlock +0x18,
   pPreviousBlock +0x20 of an instance's view record [I+8] + 0x40 v and of a LOD block's record [m+0x40] + 0x100 v + 0x50)) */
enum { SNAP_QUERY_FRAME = 88 };
static void snap_query_block(uint64_t B) {
    const uint64_t QP = g_84ea2cc8;
    uint32_t nb = 0;
    uint64_t ring = 0;
    if (!B || !QP || !sread(QP + 0x128, &nb, 4) || !sread(QP + 0x130, &ring, 8) || !ring) return;
    if (B < ring || B >= ring + 0x80ull * nb || (B - ring) % 0x80) return;   /* (a block of the ring only) */
    snap_obj(B, 0x80, SNAP_QUERY_FRAME, 0);
}
static void snap_query_record(uint64_t rec) {
    snap_query_block(rq(rec + 0x18)), snap_query_block(rq(rec + 0x20));
}
struct ds_buf {
    uint8_t b[0x8000];
    uint32_t used, nseg;
};
static void ds_begin(struct ds_buf *d, uint32_t kind, uint64_t a) {
    memset(d->b, 0, 24);
    memcpy(d->b, &kind, 4), memcpy(d->b + 8, &a, 8);
    d->used = 24, d->nseg = 0;
}
static void ds_put(struct ds_buf *d, uint64_t at, const void *src, uint32_t n) {
    const uint32_t need = 16 + ((n + 7) & ~7u);
    if (!at || d->used + need > sizeof d->b) return;
    uint8_t *e = d->b + d->used;
    memset(e, 0, need), memcpy(e, &at, 8), memcpy(e + 8, &n, 4), memcpy(e + 16, src, n);
    d->used += need, d->nseg++;
}
static int ds_seg(struct ds_buf *d, uint64_t a, uint32_t n) {
    uint8_t t[0x400];
    if (!a || n > sizeof t || !sread(a, t, n)) return 0;
    ds_put(d, a, t, n);
    return 1;
}
static uint64_t ds_code(uint64_t v) {   /* (the functions draw_shape compares with, as their image addresses) */
    if (v == CODE_PTR(f_draw_delegate_invoke_gated)) return 0x82c015e0;
    if (v == CODE_PTR(f_draw_delegate_gate_slot30)) return 0x83ac90d0;
    if (v == CODE_PTR(f_draw_delegate_gate_slot58)) return 0x82c01120;
    if (v == CODE_PTR(f_draw_deformable_model)) return 0x80435bc0;   /* (the Ground drawer: hr draws its items) */
    if (v == CODE_PTR(f_foliage_gather_gate)) return 0x82c03980;      /* (the foliage gather class: on its port) */
    if (v == CODE_PTR(f_mesh_drawer_gather_a)) return 0x82c039c0;
    if (v == CODE_PTR(f_ssb_alignment_get)) return 0x80365940;
    return v;
}
static void ds_code_seg(struct ds_buf *d, uint64_t a) {
    const uint64_t v = ds_code(rq(a));
    ds_put(d, a, &v, 8);
}
static void ds_end(struct ds_buf *d) {
    memcpy(d->b + 4, &d->nseg, 4);
    snap_record(SNAP_DRAW_SHAPE, d->b, d->used);
}
/* (the foliage gather class's (foliage_gather_gate 0x82c03980, mesh_drawer_gather_a 0x82c039c0, hr/port/foliage/
   gather_draw.h): this 0xb0, [this+0x20]+8, U = [this+0x18] +0x298..+0x2a7 / +0x338..+0x347, [U+0x338]+0xc10, U's table
   rows' +0x480..+0x48f, P = [U+0x340] +0x188..+0x1b7, P's entries (0x90 each, [P+0x1a8], up to w[P+0x1a0]) with their
   vtables' +0x10 / +0x28 (f_ssb_alignment_get as its image address)) */
static void snap_gather_draw(struct ds_buf *d, uint64_t self) {
    ds_seg(d, self, 0xb0);
    if (rq(self + 0x20)) ds_seg(d, rq(self + 0x20) + 8, 8);
    const uint64_t U = rq(self + 0x18);
    if (!U) return;
    ds_seg(d, U + 0x298, 0x10), ds_seg(d, U + 0x338, 0x10);
    if (rq(U + 0x338)) ds_seg(d, rq(U + 0x338) + 0xc10, 8);
    uint32_t nr = 0;
    sread(U + 0x298, &nr, 4);
    if (nr > 64) nr = 64;
    for (uint32_t k = 0; k < (nr ? nr : 1) && rq(U + 0x2a0); k++) ds_seg(d, rq(U + 0x2a0) + 0x498ull * k + 0x480, 0x10);
    const uint64_t P = rq(U + 0x340);
    if (!P || !ds_seg(d, P + 0x188, 0x30)) return;
    uint32_t ne = 0;
    sread(P + 0x1a0, &ne, 4);
    if (ne > 16) ne = 16;
    for (uint32_t k = 0; k < (ne ? ne : 1) && rq(P + 0x1a8); k++) {
        const uint64_t E = rq(P + 0x1a8) + 0x90ull * k;
        if (!ds_seg(d, E, 0x90) || !rq(E)) continue;
        ds_code_seg(d, rq(E) + 0x10), ds_code_seg(d, rq(E) + 0x28);
    }
}
static void snap_draw_shape(uint64_t SI) {
    static _Thread_local struct ds_buf d;
    ds_begin(&d, 0, SI);
    const uint64_t D = rq(SI + 0x88);
    if (D && ds_seg(&d, D, 0x28) && rq(D + 8)) {
        ds_code_seg(&d, rq(D + 8));
        const uint64_t obj = rq(D + 0x10), fn = rq(D + 0x18), adj = rq(D + 0x20);
        const uint64_t self = obj + (uint64_t)((int64_t)adj >> 1);
        if (!(adj & 1)) ds_code_seg(&d, D + 0x18);   /* (the member function itself: as an image address when compared) */
        if (obj && ds_seg(&d, self, 0x28) && rq(self)) {
            const uint64_t vt = rq(self);
            ds_code_seg(&d, vt + 0x20), ds_code_seg(&d, vt + 0x30), ds_code_seg(&d, vt + 0x58);
            {   /* (a log line per delegate class: its vtable and slots as game addresses (a64_guest_of: logs only)) */
                static uint64_t seen[16];
                static int nseen;
                int k = 0;
                while (k < nseen && seen[k] != vt) k++;
                if (k == nseen && nseen < 16) {
                    seen[nseen++] = vt;
                    hos_log("model mirror: draw_shape delegate class: vtable %#llx, +0x20 %#llx, +0x30 %#llx, +0x58 %#llx, member %#llx%s",
                            (unsigned long long)a64_guest_of(vt), (unsigned long long)a64_guest_of(rq(vt + 0x20)),
                            (unsigned long long)a64_guest_of(rq(vt + 0x30)), (unsigned long long)a64_guest_of(rq(vt + 0x58)),
                            (unsigned long long)a64_guest_of(adj & 1 ? rq(vt + fn) : fn), adj & 1 ? " (virtual)" : "");
                }
            }
            if (adj & 1) ds_code_seg(&d, vt + fn);
            const uint64_t T = rq(self + 0x18);
            if (T) {
                ds_seg(&d, T, 4), ds_seg(&d, T + 0x288, 0x10), ds_seg(&d, T + 0x1e28, 0x10);
                uint32_t nt = 0;
                int32_t nu = 0;
                sread(T + 0x1e28, &nt, 4), sread(T + 0x288, &nu, 4);
                if (nt > 64) nt = 64;
                if (nu > 64) nu = 64;
                for (uint32_t k = 0; k < nt; k++) ds_seg(&d, rq(T + 0x1e30) + 0xf8ull * k + 0xc0, 8);
                if (nu > 0) ds_seg(&d, rq(T + 0x290), 0xcu * (uint32_t)nu);
            }
            if (rq(self + 0x20)) ds_seg(&d, rq(self + 0x20) + 0x50, 8);
            if (rq(vt + 0x20) == CODE_PTR(f_foliage_gather_gate) || rq(vt + 0x58) == CODE_PTR(f_mesh_drawer_gather_a))
                snap_gather_draw(&d, self);
        }
    }
    ds_end(&d);
}
static void snap_draw_shape_globals(void) {
    static _Thread_local struct ds_buf d;
    ds_begin(&d, 1, 0);
    ds_put(&d, 0x84cd9190, &g_84cd9190, 8), ds_put(&d, 0x84ca3020, &g_84ca3020, 8);
    ds_put(&d, 0x84eb0cf8, &g_84eb0cf8, 8), ds_put(&d, 0x84e42540, &g_84e42540, 8);
    ds_put(&d, 0x84e9fcb8, &g_84e9fcb8, 8);   /* (the tiled cache object the gather drawer reads: +8, +0x14, +0x16) */
    if (g_84e9fcb8) ds_seg(&d, g_84e9fcb8 + 8, 0x10);
    const uint64_t G = g_84eb0cf8, F = g_84e42540;
    if (G) {
        ds_seg(&d, G + 0x68, 8), ds_seg(&d, G + 0xaa8, 4), ds_seg(&d, G + 0x200, 4);
        const uint64_t G68 = rq(G + 0x68);
        uint32_t n = 0;
        if (G68 && ds_seg(&d, G68 + 0x150, 0x10) && sread(G68 + 0x150, &n, 4) && n && n <= 256) ds_seg(&d, rq(G68 + 0x158), 2u * n);
    }
    if (F) {
        ds_seg(&d, F + 0x140, 8), ds_seg(&d, F + 0x2b0, 8), ds_seg(&d, F + 0xf0, 8);
        ds_seg(&d, F + 0x30, 8), ds_seg(&d, F + 0x120, 8);   /* (the gather class's: +0x31, +0x120) */
        const uint64_t F0 = rq(F + 0xf0);
        if (F0 && ds_seg(&d, F0 + 0x338, 8) && rq(F0 + 0x338)) ds_seg(&d, rq(F0 + 0x338) + 8, 4);
    }
    ds_end(&d);
}
/* (a shape entry's world boxes [E+0x40], 0x20 per submesh of every LOD of its fshp [E+0]) */
static void snap_entry_boxes(uint64_t E) {
    const uint64_t F = rq(E), B = rq(E + 0x40);
    uint8_t nl = 0;
    if (!F || !B || !sread(F + 0x5b, &nl, 1)) return;
    uint32_t nb = 0;
    for (uint32_t l = 0; l < nl; l++) {
        uint16_t ns = 0;
        if (sread(rq(F + 0x18) + 0x38ull * l + 0x34, &ns, 2)) nb += ns;
    }
    if (nb && nb <= 0x10000) snap_obj(B, 0x20u * nb, SNAP_FSHP, 0);
}
/* (the effects' particle buffers: a buffer object B's contents by its base +0x10 and the size word at B+so; read as a
   sread, an unreadable range kept as ok 0) */
static void snap_vfx_buffer(uint64_t B, uint32_t so) {
    uint32_t n = 0;
    if (!B || !sread(B + so, &n, 4) || !n) return;
    if (n > (2u << 20)) n = 2u << 20;
    (void)n;   /* (the bytes are taken where they are bound: mirror_vfx_bind_storage / mirror_vfx_bind_uniform) */
}
/* (the particle buffers' bytes: B+0x10 is a GPU address (nvnBufferGetAddress: the memory pool's gpu + the buffer's
   offset), not a CPU one, so sread fails and a direct read faults (run ig_dmt4). The pool's CPU mapping holds them
   (nvnBufferMap: pool cpu + offset; the game writes there through gfx_buffer_map 0x800a8df0 and flushes). Taken at the
   bind, the range and size the bind passes (the copy the draw reads, as written by then), at the compared present:
   gfx_bind_storage 0x812be080 (cmd, stage, slot, &range, size; every storage bind: vfx_emitter_buffer_bind_storage,
   vfx_ring_buffer_bind_storage, vfx_emitter_c14_write's) and vfx_emitter_ubo_write 0x8002d440 (cmd, slot, stage, &range,
   size; every vfx uniform bind). Entries tagged SNAP_EMITTER_BUFFER at the GPU address; other callers' binds are taken too) */
static void snap_bound(uint64_t range, uint64_t size) {
    if (!range || !size || !snap_on()) return;
    uint64_t a = 0;
    if (!sread(range, &a, 8) || !a) return;
    if (size > (2u << 20)) size = 2u << 20;
    if (nvn_gpu_contiguous(a, size) < size) return;
    snap_obj(a, (uint32_t)size, SNAP_EMITTER_BUFFER, 2);
}
PATCH_AT(0x812be080, word(0xd503237f), before, none, mirror_vfx_bind_storage, x3, x4) { snap_bound(x3, x4); }
PATCH_AT(0x8002d440, word(0xd503237f), before, none, mirror_vfx_bind_uniform, x3, x4) { snap_bound(x3, x4); }
static void snap_emitter(uint64_t em) {
    if (!em || !snap_obj(em, 0xc00, SNAP_EMITTER, 0)) return;
    uint32_t nl = 0;
    sread(em + 0x2d0, &nl, 4);
    if (nl > 65536) nl = 65536;
    if (nl) snap_obj(rq(em + 0x2c8), 16 * nl, SNAP_EMITTER_LIST, 0);
    snap_vfx_buffer(em + 0x1b8, 0x30), snap_vfx_buffer(em + 0x288, 0x30), snap_vfx_buffer(em + 0x2e0, 0x30);
    const uint64_t eo = rq(em + 0x88);
    if (eo && snap_obj(eo, 0x100, SNAP_EMITTER_OWNER, 0)) snap_obj(rq(eo + 0x30), 0x90, SNAP_EMITTER_OWNER, 0), snap_vfx_buffer(eo + 0xc8, 0x68);
}
static void snap_eset(uint64_t e) {
    const uint64_t ow = rq(e + 0x378);
    if (ow && snap_obj(ow, 0x100, SNAP_ESET_OWNER, 0)) snap_vfx_buffer(ow + 0xe8, 0x68);
    snap_vfx_buffer(e + 0x1d8, 0x68);
}
/* (a pass queue and what hangs off it: its records (each record and its shape item), its key records, their recorded
   jobs) */
static void snap_queue_body(uint64_t Q);
static void snap_queue(uint64_t Q) {
    if (!Q || !snap_obj(Q, 0x100, SNAP_QUEUE, 0)) return;
    snap_queue_body(Q);
}
/* (what hangs off Q as it is now: the arrays are keyed by address and size, so a list grown since an earlier take is
   taken again at its new size) */
static void snap_queue_body(uint64_t Q) {
    int32_t nr = 0, nk = 0;
    sread(Q + 0x2c, &nr, 4), sread(Q + 0x40, &nk, 4);
    if (nr > 65536) nr = 65536;
    if (nk > 4096) nk = 4096;
    const uint64_t recs = rq(Q + 0x20), keys = rq(Q + 0x38);
    if (recs && nr > 0 && snap_obj(recs, 8u * (uint32_t)nr, SNAP_QUEUE_RECORDS, 0)) {
        uint64_t rp[128];
        for (int32_t i = 0; i < nr; i++) {
            if (i % 128 == 0 && !sread(recs + 8ull * i, rp, 8ull * (nr - i < 128 ? nr - i : 128))) break;
            if (rp[i % 128] && snap_obj(rp[i % 128], 0x18, SNAP_QUEUE_RECORD, 0)) snap_obj(rq(rp[i % 128] + 0x10), 0x90, SNAP_ITEM, 0);
        }
    }
    if (keys && nk > 0 && snap_obj(keys, 0xe0u * (uint32_t)nk, SNAP_KEY_RECORDS, 0))
        for (int32_t k = 0; k < nk; k++) {
            int32_t nj = 0;
            sread(keys + 0xe0ull * k + 0xc8, &nj, 4);
            const uint64_t jobs = rq(keys + 0xe0ull * k + 0xd0);
            if (nj > 1024) nj = 1024;
            if (!jobs || nj <= 0 || !snap_obj(jobs, 8u * (uint32_t)nj, SNAP_JOB_PTRS, 0)) continue;
            for (int32_t j = 0; j < nj; j++) snap_obj(rq(jobs + 8ull * j), 0x70, SNAP_RECORDED_JOB, 0);
        }
}
/* (the shadow module A = L + 0xae0 and its objects) */
static void snap_shadow_module(uint64_t L) {
    const uint64_t A = L + 0xae0;
    if (!L || !snap_obj(A, 0xf00, SNAP_SHADOW_MODULE, 0)) return;
    snap_obj(rq(A + 8), 0x1a40, SNAP_SHADOW_SETTINGS, 0);
    uint32_t ns = 0, nsl = 0, ne = 0;
    sread(A + 0x278, &ns, 4), sread(A + 0x5f8, &nsl, 4), sread(A + 0xee8, &ne, 4);
    if (nsl > 64) nsl = 64;
    if (ne > 64) ne = 64;
    snap_obj(rq(A + 0x600), 0x28u * nsl, SNAP_PASS_SLOTS, 0);
    snap_obj(rq(A + 0xef0), 0x68u * ne, SNAP_SHADOW_ENTRIES, 0);
    const uint64_t sh = rq(A + 0x280);
    for (uint32_t v = 0; sh && v < ns && v < 8; v++) {
        const uint64_t F = sh + 0x15d0ull * v;
        snap_obj(F, 0x15d0, SNAP_SUN_SHADOW, 0);
        uint32_t nc = 0;
        sread(F + 0x388, &nc, 4);
        if (nc > 16) nc = 16;
        snap_obj(rq(F + 0x390), 0x628u * nc, SNAP_CASCADE_RECORDS, 0);
    }
}
/* (the cull inputs of one cull_cpu_shapes call (x0 model, w1 flags, x2 views, w3 count, x4 the calc context K, w5 the
   arena slot): the call, the views and their cameras, K's regions, and once per model its objects (SNAP_* above). The
   counts: the shape items h[model+0xf4] (the default vfunc +0x1e8), the instances max(h[X+0x22], h[X+0x24]), the view
   caches and variants per material b[P+0x20], the materials 1 + the largest h[SI+0x1a], the view indices 1 + the
   largest h[V]) */
static void ccs_snapshot(uint64_t m, uint32_t flags, uint64_t views, uint32_t count, uint64_t ctx, uint32_t arena) {
    struct { uint64_t model, views, ctx; uint32_t flags, count, arena, pad; } rec = {m, views, ctx, flags, count, arena, 0};
    snap_record(SNAP_CCS_CALL, &rec, sizeof rec);
    {   /* (once a present, at its first call: the occlusion query pool P = [g_84ea2cc8] (the global holds a pointer; the
           slot's 8 bytes too) 0x140, its block ring [P+0x130] 0x80 x w[P+0x128] (HF adult: 49152 blocks, 6 MB) and its
           flags [P+0x70] w[P+0x68] bytes; tag 25 (any tag: by address)) */
        static long long s_pool_present = -1;
        const long long pr = hos_present_count;
        if (__atomic_exchange_n(&s_pool_present, pr, __ATOMIC_RELAXED) != pr) {
            /* (the instance cull's image slots, raw: g_84cb56e0, g_84cb4fa8, and the chain g_84cb5a08 -> [g] -> [[g]]+0xa0 ->
               w[[[g]]+0xa0]+0x64]) */
            snap_obj(hos_img_addr(0x84cb56e0), 8, SNAP_INSTANCE, 0), snap_obj(hos_img_addr(0x84cb4fa8), 8, SNAP_INSTANCE, 0);
            const uint64_t ga = hos_img_addr(0x84cb5a08);
            if (snap_obj(ga, 8, SNAP_INSTANCE, 0) && rq(ga) && snap_obj(rq(ga), 8, SNAP_INSTANCE, 0)) {
                const uint64_t g2 = rq(rq(ga));
                if (g2 && snap_obj(g2 + 0xa0, 8, SNAP_INSTANCE, 0) && rq(g2 + 0xa0)) snap_obj(rq(g2 + 0xa0) + 0x64, 4, SNAP_INSTANCE, 0);
            }
            {   /* (the image's host base: image slots are snapped at hos_img_addr; record tag 52 {host base, guest base}) */
                const uint64_t ib[2] = {hos_img_addr(hos_image_base), hos_image_base};
                snap_record(SNAP_IMAGE_BASE, ib, sizeof ib);
            }
            {   /* (region E2's defaults: code pointers in image slots, as guest code addresses) */
                /* (and [g_84cb5dc0], the default item drawer render_job_record compares [[SI]+0x58] with) */
                static const uint64_t kE2Def[7] = {0x84ca3100, 0x84cb5d60, 0x84cb5d80, 0x84cb5d88, 0x84cb5d90, 0x84cb5928, 0x84cb5dc0};
                uint64_t d7[7];
                for (int i = 0; i < 7; i++) d7[i] = guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(kE2Def[i]))));
                snap_record(SNAP_SHAPE_DEFAULTS, d7, sizeof d7);
            }
            {   /* (the record loop clone 0x80's devirtualised defaults, as guest code addresses) */
                const uint64_t d2[2] = {guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(0x84ca3468)))),
                                        guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(0x84cb5d50))))};
                snap_record(SNAP_LOOP_DEFAULTS, d2, sizeof d2);
            }
            {   /* (region G's defaults, and the member table [[[g_84cb5a08]]+0xa0] 0xc0 (16 entries of 0xc)) */
                static const uint64_t kGDef[4] = {0x84ca3150, 0x84ca3160, 0x84ca30f8, 0x84ca30c8};
                uint64_t d4[4];
                for (int i = 0; i < 4; i++) d4[i] = guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(kGDef[i]))));
                snap_record(SNAP_BLOCKS_DEFAULTS, d4, sizeof d4);
                const uint64_t g1 = rq(hos_img_addr(0x84cb5a08)), g2 = g1 ? rq(g1) : 0, tab = g2 ? rq(g2 + 0xa0) : 0;
                if (tab) snap_obj(tab, 0xc0, SNAP_BLOCKS_DEFAULTS, 0);
            }
            {   /* (the instanced drawer table 0x84c304a0: the code pointers as guest code addresses) */
                static uint64_t dt[512 * 2];
                const uint64_t ta = hos_img_addr(0x84c304a0);
                int ok = 1;
                for (int i = 0; i < 512 && ok; i++) {
                    uint64_t e[2];
                    if (!sread(ta + 16ull * i, e, 16)) ok = 0;
                    else dt[2 * i] = (e[1] & 1) ? e[0] : guest_of(hos_code_ptr_as_guest(e[0])), dt[2 * i + 1] = e[1];
                }
                if (ok) snap_record(SNAP_DRAWER_TABLE, dt, sizeof dt);
            }
            snap_draw_shape_globals();
            {   /* (region E1's inputs: the calc context's [ctx+0x2f08] (+0x540: the capture on) and [ctx+0x30f0] = the cube
                   manager M (0x12b8: the face set +0xf18.. as env_cube_frame_setup left it), the face cameras [M+0xf20 + 8k]
                   (k below w[M+0xf18]) 0x268 each; tag SNAP_CUBE_FACE_SET) */
                if (snap_obj(ctx + 0x2f08, 8, SNAP_CUBE_FACE_SET, 0) && rq(ctx + 0x2f08)) snap_obj(rq(ctx + 0x2f08) + 0x540, 8, SNAP_CUBE_FACE_SET, 0);
                const uint64_t CM = snap_obj(ctx + 0x30f0, 8, SNAP_CUBE_FACE_SET, 0) ? rq(ctx + 0x30f0) : 0;
                if (CM && snap_obj(CM, 0x12b8, SNAP_CUBE_FACE_SET, 0)) {
                    int32_t nf = 0;
                    sread(CM + 0xf18, &nf, 4);
                    for (int32_t k = 0; k < nf && k < 64; k++) snap_obj(rq(CM + 0xf20 + 8ull * k), 0x268, SNAP_CUBE_FACE_SET, 0);
                }
            }
            snap_obj((uint64_t)&g_84ea2cc8, 8, SNAP_QUEUE, 0);
            const uint64_t QP = g_84ea2cc8;
            snap_obj((uint64_t)&g_84ea2cc8, 8, SNAP_QUERY_FRAME, 0);
            if (QP && snap_obj(QP, 0x140, SNAP_QUERY_FRAME, 0)) {
                uint32_t qnf = 0, qbi = 0;
                uint64_t qring = 0;
                if (sread(QP + 0x68, &qnf, 4) && qnf && qnf <= 0x100000) snap_obj(rq(QP + 0x70), qnf, SNAP_QUERY_FRAME, 0);
                if (sread(QP + 0xe8, &qbi, 4) && sread(QP + 0x130, &qring, 8) && qring) snap_query_block(qring + 0x80ull * qbi);
            }
            uint32_t nb = 0, nf = 0, cap = 0;
            if (QP && snap_obj(QP, 0x140, SNAP_QUEUE, 0)) {
                sread(QP + 0x128, &nb, 4), sread(QP + 0x68, &nf, 4), sread(QP + 8, &cap, 4);
                if (nb && nb <= 0x10000) snap_obj(rq(QP + 0x130), 0x80u * nb, SNAP_QUEUE, 0);
                if (nf && nf <= 0x100000) snap_obj(rq(QP + 0x70), nf, SNAP_QUEUE, 0);
                /* (the report source's memory pool M = [P+0x38] 0x118 (+0x100 its CPU mapping, +0x110 the base), the base
                   [M+0x110] 0x20, and the query reports at [M+0x100]: 0x20 x w[P+8] (cull_query_result_read reads
                   [[M+0x100] + [block+0x30] + 0x20 slot]; GPU-written, as at this call)) */
                const uint64_t M = rq(QP + 0x38);
                if (M && snap_obj(M, 0x118, SNAP_QUEUE, 0)) {
                    snap_obj(rq(M + 0x110), 0x20, SNAP_QUEUE, 0);
                    if (cap && cap <= 0x40000) snap_obj(rq(M + 0x100), 0x20u * cap, SNAP_QUEUE, 3);
                }
            }
            /* (the allocator's system words, each image slot of the chain too: the device [[[g_84cacc98]]+0x170], the
               live buffer count w[[[g_84ca2d60]]+0xd34], and [g_84caa3e0] 0x10 with what it points at 0x10
               (cull_instance_lod_choose)) */
            const uint64_t gd = hos_img_addr(0x84cacc98), gl = hos_img_addr(0x84ca2d60), gc = hos_img_addr(0x84caa3e0);
            snap_obj(gd, 8, SNAP_QUEUE, 0), snap_obj(gl, 8, SNAP_QUEUE, 0), snap_obj(gc, 0x10, SNAP_QUEUE, 0);
            const uint64_t d1 = rq(gd), l1 = rq(gl), c1 = rq(gc);
            if (d1) snap_obj(d1, 8, SNAP_QUEUE, 0), snap_obj(rq(d1) + 0x170, 8, SNAP_QUEUE, 0);
            if (l1) snap_obj(l1, 8, SNAP_QUEUE, 0), snap_obj(rq(l1) + 0xd34, 4, SNAP_QUEUE, 0);
            if (c1) snap_obj(c1, 0x10, SNAP_QUEUE, 0);
        }
    }
    if (!m) return;
    uint32_t nvi = 1, ncv = 0;
    uint16_t cvi[16];   /* (the call's view indices h[V+0]) */
    for (uint32_t i = 0; i < count && i < 16; i++) {
        const uint64_t V = views + 0x830ull * i;
        uint16_t vi = 0;
        if (sread(V, &vi, 2) && vi < 64 && vi + 1u > nvi) nvi = vi + 1u;
        if (vi < 64) cvi[ncv++] = vi;
        if (!snap_obj(V, 0x830, SNAP_VIEW, 0)) continue;
        for (uint32_t k = 0; k < 28; k++) snap_obj(rq(V + 0x18 + 8ull * k), 0x378, SNAP_CAMERA, 0);
    }
    if (ctx && snap_obj(ctx + 0x100, 0x40, SNAP_CONTEXT, 0)) {
        snap_obj(ctx + 0xae0, 0x320, SNAP_CONTEXT, 0), snap_obj(ctx + 0x3b00, 0x80, SNAP_CONTEXT, 0);
        uint32_t nr = 0, ns = 0;
        sread(ctx + 0x130, &nr, 4), sread(ctx + 0xd58, &ns, 4);
        const uint64_t rb = rq(ctx + 0x138), sh = rq(ctx + 0xd60);
        for (uint32_t v = 0; rb && v < nr && v < 16; v++) snap_obj(rb + 0x5548ull * v + 0x54d0, 0x30, SNAP_READBACK, 0);
        for (uint32_t v = 0; sh && v < ns && v < 8; v++) snap_obj(sh + 0x15d0ull * v, 0x15d0, SNAP_SUN_SHADOW, 0);
    }
    if (!snap_obj(m, 0x300, SNAP_MODEL, 0)) return;
    const uint64_t P = rq(m + 0x38);
    uint8_t nvar = 0;
    if (P) snap_obj(P, 0x40, SNAP_CULL_PARAMS, 0), sread(P + 0x20, &nvar, 1);
    if (P && nvar && snap_obj(rq(P), 0x78u * nvar, SNAP_VIEW_CACHES, 0))   /* (and per view cache C the objects at [C+8+0x10k],
           k < 6, 0x20 each: cull_cpu_shapes +0x456c / +0x4670 read [x1] there) */
        for (uint32_t v = 0; v < nvar; v++)
            for (uint32_t k = 0; k < 6; k++) {
                const uint64_t C = rq(P) + 0x78ull * v, qa = rq(C + 8 + 0x10 * k);
                snap_obj(qa, 0x20, SNAP_VIEW_CACHES, 0);
                uint16_t qn = 0;   /* (region E2's kept queue: its 8 x h[C+0x10+0x10k] record pointers and each 0x18 record) */
                if (qa && sread(C + 0x10 + 0x10 * k, &qn, 2) && qn && qn <= 4096 && snap_obj(qa, 8u * qn, SNAP_VIEW_CACHES, 0))
                    for (uint32_t j = 0; j < qn; j++) snap_obj(rq(qa + 8ull * j), 0x18, SNAP_VIEW_CACHES, 0);
            }
    snap_obj(rq(m + 0x40), 0x100u * nvi, SNAP_LOD_BLOCKS, 0);
    for (uint32_t v = 0; rq(m + 0x40) && v < nvi; v++) snap_query_record(rq(m + 0x40) + 0x100ull * v + 0x50);
    if (rq(m + 0x40))   /* (render_job_record's per-view block lists X = [[m+0x40] + 0x100 v + 0x68]) */
        for (uint32_t v = 0; v < nvi; v++) snap_obj(rq(rq(m + 0x40) + 0x100ull * v + 0x68), 0x58, SNAP_VIEW_BLOCK_LIST, 0);
    {
        uint16_t ns = 0;
        if (sread(m + 0x24, &ns, 2) && ns) snap_obj(rq(m + 0x30), 2u * ns, SNAP_SHAPE_INDICES, 0);
    }
    const uint64_t X = rq(m + 0x48);
    if (X && snap_obj(X, 0xa0, SNAP_INSTANCE_SET, 0)) {
        /* (the set's parameters [X+8], read by the instanced drawers for their flags h[+0x10]) */
        if (rq(X + 8)) snap_obj(rq(X + 8), 0x12, SNAP_INSTANCE_SET, 0);
        uint16_t c[2] = {0, 0};
        sread(X + 0x22, c, 4);
        uint32_t ni = c[0] > c[1] ? c[0] : c[1];
        if (ni > 4096) ni = 4096;
        const uint64_t arr = rq(X + 0x10);
        if (arr && ni && snap_obj(arr, 8 * ni, SNAP_INSTANCE_PTRS, 0)) {
            uint64_t ip[64];
            for (uint32_t i = 0; i < ni; i++) {
                if (i % 64 == 0 && !sread(arr + 8ull * i, ip, 8ull * (ni - i < 64 ? ni - i : 64))) break;
                const uint64_t I = ip[i % 64];
                if (!I || !snap_obj(I, 0xa0, SNAP_INSTANCE, 0)) continue;
                snap_obj(rq(I + 0x90), 0x90, SNAP_UNIFORM, 0);
                /* (the instance cull's inputs: the view records [I+8] + 0x40 h[V+0] per view of the call; the buffer
                   B = [I+0x10] 0x90 and its vtable slot [[B]+0x28]; the resource R = [I+0x18]: the slot R+0x68, S = [R+0x68]
                   0x40, the owner's slot [S]+0xa0 and the byte [[S]+0xa0]; H = [S+8] 0x40, [H+0x10] 0x168, the
                   dependencies [H+0x38] 0x28 x w[H+0x30] and each [D+8] 0x168; the unit U = [H]: U+0x78, [U+0x78]+0x18,
                   [[U+0x78]+0x18] 0x90) */
                const uint64_t vr = rq(I + 8);
                for (uint32_t v = 0; vr && v < ncv; v++)
                    if (snap_obj(vr + 0x40ull * cvi[v], 0x40, SNAP_INSTANCE, 0)) snap_query_record(vr + 0x40ull * cvi[v]);
                const uint64_t B = rq(I + 0x10);
                if (B && snap_obj(B, 0x90, SNAP_INSTANCE, 0) && rq(B)) snap_obj(rq(B) + 0x28, 8, SNAP_INSTANCE, 0);
                const uint64_t R = rq(I + 0x18);
                if (!R || !snap_obj(R + 0x68, 8, SNAP_INSTANCE, 0)) continue;
                const uint64_t S = rq(R + 0x68);
                if (!S || !snap_obj(S, 0x40, SNAP_INSTANCE, 0)) continue;
                const uint64_t so = rq(S);
                if (so && snap_obj(so + 0xa0, 8, SNAP_INSTANCE, 0) && rq(so + 0xa0)) snap_obj(rq(so + 0xa0), 1, SNAP_INSTANCE, 0);
                const uint64_t H = rq(S + 8);
                if (!H || !snap_obj(H, 0x40, SNAP_INSTANCE, 0)) continue;
                snap_obj(rq(H + 0x10), 0x168, SNAP_INSTANCE, 0);
                uint32_t nd = 0;
                const uint64_t D0 = rq(H + 0x38);
                if (D0 && sread(H + 0x30, &nd, 4) && nd && nd <= 256 && snap_obj(D0, 0x28 * nd, SNAP_INSTANCE, 0))
                    for (uint32_t d = 0; d < nd; d++) snap_obj(rq(D0 + 0x28ull * d + 8), 0x168, SNAP_INSTANCE, 0);
                const uint64_t U = rq(H);
                if (U && snap_obj(U + 0x78, 8, SNAP_INSTANCE, 0)) {
                    const uint64_t u78 = rq(U + 0x78);
                    if (u78 && snap_obj(u78 + 0x18, 8, SNAP_INSTANCE, 0)) snap_obj(rq(u78 + 0x18), 0x90, SNAP_INSTANCE, 0);
                }
            }
        }
    }
    snap_obj(rq(m + 0x50), 0x20, SNAP_VIEW_FLAGS, 0);
    snap_obj(rq(m + 0x60), 0x10, SNAP_SPHERE, 0);
    snap_obj(rq(m + 0x88), 0x90, SNAP_LOD_OWNER, 0);
    {   /* (the cull's per-view loop, for hr's cull port: the LOD params 0x90 at [[m+0x78]+0x18]; the LOD owner S = [m+0x88]:
           S+0xd50..+0xe40, S+0x1510..+0x1528, [[S+0xd50]+0x150] 0x60, and a record (tag 10, synthetic) {u64 S, its vtable
           slots +0x0 / +0x8 as guest code addresses}; per view index v: B = [[m+0x40] + 0x100 v + 0x70] 0x80 bytes and
           its flags [B+0x20] (w[B+0x18] bytes); the frame word's object [g_84ca6db8] (0x10 bytes: w +0xc); per readback
           record R = [ctx+0x138] + 0x5548 v with both 0x600 bits in h[R+0x54dc]: the queue entry [R+0x54e8] + 0x18 b[R+0x54e1]) */
        const uint64_t lp = rq(m + 0x78);
        if (lp) snap_obj(lp + 0x18, 8, SNAP_LOD_OWNER, 0), snap_obj(rq(lp + 0x18), 0x90, SNAP_LOD_OWNER, 0);
        snap_obj(m + 0x3bf8, 8, SNAP_MODEL, 0);   /* (w[m+0x3bf8]: cull_cpu_shapes +0x60e0) */
        const uint64_t S = rq(m + 0x88);
        if (S) {
            snap_obj(S + 0xd50, 0xf0, SNAP_LOD_OWNER, 0), snap_obj(S + 0x1510, 0x18, SNAP_LOD_OWNER, 0);
            const uint64_t d50 = rq(S + 0xd50);
            if (d50) snap_obj(d50 + 0x150, 8, SNAP_LOD_OWNER, 0), snap_obj(rq(d50 + 0x150), 0x60, SNAP_LOD_OWNER, 0);
            const uint64_t vt = rq(S);
            const uint64_t r[3] = {S, vt ? guest_of(hos_code_ptr_as_guest(rq(vt))) : 0, vt ? guest_of(hos_code_ptr_as_guest(rq(vt + 8))) : 0};
            snap_record(SNAP_LOD_OWNER, r, sizeof r);
        }
        const uint64_t lb = rq(m + 0x40);
        for (uint32_t v = 0; lb && v < nvi; v++) {
            const uint64_t B = rq(lb + 0x100ull * v + 0x70);
            uint32_t fl = 0;
            if (!B || !snap_obj(B, 0x80, SNAP_LOD_BLOCKS, 0)) continue;
            if (sread(B + 0x18, &fl, 4) && fl && fl <= 0x10000) snap_obj(rq(B + 0x20), fl, SNAP_LOD_BLOCKS, 0);
        }
        {   /* (the frame word: [g_84ca6db8] is an image slot, [[g_84ca6db8]] the object, w +0xc; each slot too) */
            const uint64_t g = hos_img_addr(0x84ca6db8), s1 = rq(g);
            snap_obj(g, 8, SNAP_LOD_BLOCKS, 0);
            if (s1) snap_obj(s1, 8, SNAP_LOD_BLOCKS, 0), snap_obj(rq(s1), 0x10, SNAP_LOD_BLOCKS, 0);
        }
        uint32_t nr = 0;
        const uint64_t rb = ctx ? rq(ctx + 0x138) : 0;
        if (ctx) sread(ctx + 0x130, &nr, 4);
        for (uint32_t v = 0; rb && v < nr && v < 16; v++) {
            const uint64_t R = rb + 0x5548ull * v;
            uint16_t h = 0;
            uint8_t bi = 0;
            if (!sread(R + 0x54dc, &h, 2) || (h & 0x600) != 0x600 || !sread(R + 0x54e1, &bi, 1)) continue;
            const uint64_t q = rq(R + 0x54e8);
            if (q) snap_obj(q + 0x18ull * bi, 0x18, SNAP_READBACK, 3);   /* (a pool CPU mapping: through the GPU read) */
        }
    }
    uint16_t n = 0, ring = 0;
    sread(m + 0xf4, &n, 2);
    if (n > 256) n = 256;
    sread(m + 0x14, &ring, 2);
    const uint32_t ncopy = (ring >> 2 & 3) ? (ring >> 2 & 3) : 1;   /* (the ring's copy count, at least 1) */
    const uint64_t items = rq(m + 0x158);
    uint32_t nmat = 0;
    if (items && n && snap_obj(items, 8u * n, SNAP_ITEM_PTRS, 0)) {
        uint64_t ip[256];
        if (sread(items, ip, 8ull * n))
            for (uint32_t i = 0; i < n; i++) {
                const uint64_t SI = ip[i];
                if (!SI || !snap_obj(SI, 0x90, SNAP_ITEM, 0)) continue;
                uint16_t mi = 0;
                if (sread(SI + 0x1a, &mi, 2) && mi + 1u > nmat) nmat = mi + 1u;
                const uint64_t sl = rq(SI + 0x68);
                if (sl && snap_obj(sl, 0x6a8, SNAP_ITEM_SLOTS, 0)) {   /* (every LOD's precompiled list, 0x270 each) */
                    uint8_t nl = 0;
                    sread(sl + 0x69c, &nl, 1);
                    snap_obj(rq(sl + 0x638), 0x270u * (nl ? nl : 1u), SNAP_LOD_LIST, 0), snap_fshp(rq(sl + 8));
                }
                {   /* (the program entries draw_material_bind_entry picks from: 1 + the largest slot entry) */
                    int8_t se[23];
                    uint8_t stride = 0;
                    int n_e = 0;
                    if (sread(SI + 0x3b, se, sizeof se) && sread(SI + 0x5f, &stride, 1)) {
                        for (int s = 0; s < 23; s++)
                            if (se[s] + 1 > n_e) n_e = se[s] + 1;
                        if (n_e && stride) snap_obj(rq(SI + 0x60), (uint32_t)stride * (uint32_t)n_e, SNAP_ITEM_ENTRIES, 0);
                    }
                }
                if (snap_obj(rq(SI + 0x78), 0x18u * nvi, SNAP_ITEM_RUNS, 0))
                    for (uint32_t w = 0; w < nvi; w++) {   /* (a list with a LOD: its runs [L+0] up to the end entry (count 0)) */
                        const uint64_t L = rq(SI + 0x78) + 0x18ull * w, RA = rq(L);
                        uint8_t lod = 0xff;
                        sread(L + 0x10, &lod, 1);
                        if (lod == 0xff || !RA) continue;
                        uint16_t e[3];
                        uint32_t n = 0;
                        while (n < 4096 && sread(RA + 6ull * n, e, 6) && e[1] != 0) n++;
                        snap_obj(RA, 6u * (n + 1), SNAP_ITEM_RUNS, 0);
                    }
                const uint64_t ivt = rq(SI);   /* (its class: once per vtable) */
                if (ivt && rq(ivt + 0x58) == CODE_PTR(f_draw_shape)) snap_draw_shape(SI);   /* (its delegate's objects) */
                if (ivt && snap_obj(ivt, 8, SNAP_ITEM_CLASS, 0)) {
                    /* (+0x58: the item's drawer, render_job_record's item_draw_self 0x800876e8) */
                    static const uint32_t kIvt[6] = {0x30, 0x38, 0x40, 0x50, 0x60, 0x58};
                    uint64_t c7[7] = {ivt};
                    for (int i = 0; i < 6; i++) c7[1 + i] = guest_of(hos_code_ptr_as_guest(rq(ivt + kIvt[i])));
                    snap_record(SNAP_ITEM_CLASS, c7, sizeof c7);
                }
            }
    }
    if (n && snap_obj(rq(m + 0x100), 0x70u * n, SNAP_ENTRIES, 0))
        for (uint32_t e = 0; e < n; e++) {   /* (region E2: each entry's fshp and world sphere) */
            const uint64_t E = rq(m + 0x100) + 0x70ull * e;
            snap_fshp(rq(E)), snap_obj(rq(E + 0x38), 0x14, SNAP_FSHP, 0), snap_entry_boxes(E);
            snap_shape_slots(E, ncopy);
        }
    if (n) snap_obj(rq(m + 0x160), 0x10u * n, SNAP_SHAPE_SLOTS, 0);
    snap_skeleton(rq(m + 0xf8), ncopy);
    snap_material_copy(m);
    {   /* (region G's vtable slots) */
        const uint64_t vt = rq(m);
        static const uint32_t kGv[5] = {0xc8, 0x1e8, 0x2a8, 0x2b0, 0x320};
        uint64_t r6[6] = {m};
        for (int i = 0; i < 5; i++) r6[1 + i] = vt ? guest_of(hos_code_ptr_as_guest(rq(vt + kGv[i]))) : 0;
        snap_record(SNAP_BLOCKS_CLASS, r6, sizeof r6);
    }
    if (P && nmat) {
        if (nmat > 1024) nmat = 1024;
        snap_obj(rq(P + 8), 0x14u * nmat, SNAP_MATERIALS, 0);
        if (nvar) snap_obj(rq(P + 0x10), 0xcu * nvar * nmat, SNAP_VARIANTS, 0);
    }
    /* (the pass bits' rebuild inputs (model_shape_pass_bits_build 0x8051f560, called by prepare on b[P+0x21] bit 0): the
       whole set, h[P+0x1c] materials and their view entries; per material the view parameter's chain f_80d12740 reads
       (M = [[m+0x110] + 8k], else [m+0x108] + 0x80k; [M] +0x10 / +0x88; h[[[M]+0x88]+0xc] the record; [[[M]+0x10]]+0x20
       the records, 0x18 each; [M+0x48] + h[rec+0x10] the value, 0x30 bytes), tag 50; and a record (tag 49) {u64 model,
       the vtable slots +0x0, +0x68, +0x190, +0x1e8, +0x1f0, +0x2a0, +0x2e8, then the defaults prepare compares with:
       [g_84ca3148], [g_84ca3158], [g_84ca3100], [g_84ca3010], [g_84cb5d20], [g_84cd98e8], [g_84cd98e0], the event
       sink's [[m+0x90]] +0x0 / +0x10 (guest code addresses), b[g_84ca3058], [g_84ca3050]}) */
    {
        uint16_t nms = 0;
        if (P) sread(P + 0x1c, &nms, 2);
        if (nms > 1024) nms = 1024;
        if (P && nms) {
            snap_obj(rq(P + 8), 0x14u * nms, SNAP_MATERIALS, 0);
            if (nvar) snap_obj(rq(P + 0x10), 0xcu * nvar * nms, SNAP_VARIANTS, 0);
            const uint64_t mp = rq(m + 0x110), ma = rq(m + 0x108);
            if (mp) snap_obj(mp, 8u * nms, SNAP_PARAM_CHAIN, 0);
            for (uint32_t k = 0; k < nms; k++) {
                const uint64_t M = mp ? rq(mp + 8ull * k) : ma ? ma + 0x80ull * k : 0;
                if (!M || !snap_obj(M, 0x80, SNAP_PARAM_CHAIN, 0)) continue;
                const uint64_t sh = rq(M);
                if (!sh || !snap_obj(sh, 0x90, SNAP_PARAM_CHAIN, 0)) continue;
                const uint64_t pc = rq(sh + 0x88), tp = rq(sh + 0x10);
                int16_t vi = -1;
                if (!pc || !snap_obj(pc, 0x10, SNAP_PARAM_CHAIN, 0) || !sread(pc + 0xc, &vi, 2) || vi == -1) continue;
                const uint64_t T = tp && snap_obj(tp, 8, SNAP_PARAM_CHAIN, 0) ? rq(tp) : 0;
                if (!T || !snap_obj(T, 0x28, SNAP_PARAM_CHAIN, 0)) continue;
                const uint64_t rec = rq(T + 0x20) + 0x18ll * vi;
                uint16_t vo = 0;
                if (!snap_obj(rec, 0x18, SNAP_PARAM_CHAIN, 0) || !sread(rec + 0x10, &vo, 2)) continue;
                const uint64_t vals = rq(M + 0x48);
                if (vals) snap_obj(vals + vo, 0x30, SNAP_PARAM_CHAIN, 0);
            }
        }
        static const uint32_t kVt[7] = {0x0, 0x68, 0x190, 0x1e8, 0x1f0, 0x2a0, 0x2e8};
        static const uint64_t kDef[7] = {0x84ca3148, 0x84ca3158, 0x84ca3100, 0x84ca3010, 0x84cb5d20, 0x84cd98e8, 0x84cd98e0};
        snap_obj(rq(m + 0x168), 0x48, SNAP_PARAM_CHAIN, 0);   /* (the animation controller: prepare's default +0x2a0 reads +0x8..+0x44) */
        uint64_t cls[20] = {m};
        const uint64_t vt = rq(m), sv = rq(m + 0x90);
        /* (the slots and the defaults are host code pointers: as guest code addresses through hos_code_ptr_as_guest (the
           relocated image address) and guest_of) */
        for (int i = 0; i < 7; i++)
            cls[1 + i] = vt ? guest_of(hos_code_ptr_as_guest(rq(vt + kVt[i]))) : 0, cls[8 + i] = guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(kDef[i]))));
        cls[15] = sv ? guest_of(hos_code_ptr_as_guest(rq(sv))) : 0, cls[16] = sv ? guest_of(hos_code_ptr_as_guest(rq(sv + 0x10))) : 0;   /* (the event sink's +0x0 / +0x10) */
        uint8_t guard = 0;
        guard = g_84e41c78;
        cls[17] = guard, cls[18] = g_84e41c70;   /* (the cast's guard byte and its static's value (the GOT slot 0x84ca3050 holds &g_84e41c70)) */
        cls[19] = vt ? guest_of(hos_code_ptr_as_guest(rq(vt + 0x258))) : 0;   /* (the cube cull's vfunc +0x258, region E1) */
        snap_record(SNAP_MODEL_CLASS, cls, sizeof cls);
    }
}
/* (the exit part of EB_WATER_LIST_IN, for the call the entry took (obj, on the same thread: view 0's job)) */
static void water_list_inputs_exit(uint64_t obj) {
    uint64_t want = obj;
    if (!obj || !__atomic_compare_exchange_n(&s_wi_obj, &want, 0, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    const uint64_t L = s_wi_list;
    uint32_t o = s_wi_size, listed = 0, count = 0;
    sread(L, &count, 4);
    if (count > 0x60) count = 0x60;
    const uint64_t items = rq(L + 8), blocks = rq(L + 0x18);
    const uint32_t lo = o;
    o += 4;
    for (uint32_t k = 0; k < count; k++, listed++) {
        const uint64_t it = items ? rq(items + 8ull * k) : 0;
        uint8_t *e = s_wi_buf + o;
        memset(e, 0, 0x78);
        memcpy(e, &it, 8);
        o += 0x78;
        if (!it) continue;
        uint32_t idx = 0;
        sread(it + 8, &idx, 4);
        if (rq(it + 0x18)) idx += 0x40;
        const uint64_t B = blocks && idx < 0x60 ? rq(blocks + 8ull * idx) : 0;
        const uint64_t cpu = B ? rq(B + 0x18) : 0, lay = B ? rq(rq(B + 0x10)) : 0;
        uint32_t off = 0;
        if (lay) sread(lay + 4, &off, 4);
        if (cpu && !block_read(cpu + off, e + 8, 0x70)) memset(e, 0, 8);   /* (item 0: not readable) */
    }
    memcpy(s_wi_buf + lo, &listed, 4);
    const uint64_t tcpu = rq(L + 0x48), tlay = rq(rq(L + 0x40));
    uint32_t toff = 0, tn = 0;
    if (tlay) sread(tlay + 4, &toff, 4);
    if (tcpu && block_read(tcpu + toff, s_wi_buf + o + 4, 0x600)) tn = 0x600;
    else hos_log("model mirror: water list inputs: the table is not readable (cpu %#llx, member offset %#x, layout %#llx)", (unsigned long long)tcpu, toff,
                 (unsigned long long)tlay);
    memcpy(s_wi_buf + o, &tn, 4), o += 4 + tn;
    hr.engine_block(EB_WATER_LIST_IN, hos_present_count, s_wi_buf, o);
}
PATCH_AT(0x8034d4cc, word(0xa9544ff4), before, none, mirror_water_list_exit) {
    const uint64_t obj = s_wv_obj;
    s_wv_obj = 0;
    if (!obj || !level() || !hr.engine_block) return;
    if (s_wv_view == 0) water_list_inputs_exit(obj);
}

/* ---- engine-computed blocks (pure functions; docs/graphics/zoo-inputs.md "engine-computed"): hr takes their results
   until they are ported. Each goes to hr_host_engine_block(which, present, bytes, size) with the present it was
   computed in.
   c3 (which 3): the main view's gsys_context copy. job_scheduler's B693 (0x80082c60..0x80082d28, x22 the view element
   E, x21 its view [E+0x18]) and job_scheduler_virtual's twin B258 write m3 / m15 into the current copy [view+0x3f8] (size w[view+0x420]); the other
   members' writers (ubo_view_camera_write 0x806dc520, ubo_model_scene_view_write 0x80364ee0) are ordered U against
   it, so the copy is read one B693 later, when the copy has moved on (the ring of b[view+0x42a] & 0xf copies) and
   that frame's writers are done.
   c6 (which 6): the main view's environment item [scene+0x990], 0x8d0 bytes (item + k is c6 +0x1f0 + k), after
   scene_env_procedural_update 0x80494700 (phase 0: w[a1+0x10] == 0; the main view: b[[a1+8]+8] == 0) returns to
   scene_env_state 0x8049438c. */
/* (per view element b[E+8]: 0 the main view, engine block 3; any other, engine block 0x21a00 | b[E+8] (the cascades'
   shadow cameras among them), each read one B693 of its own view later, as the main view's) */
static long long s_c3_present[0x100];
static uint64_t s_c3_copy[0x100];
static uint32_t s_c3_size[0x100];
static void c3_block(uint64_t E, uint64_t view, uint64_t copy) {
    if (!level() || !hr.engine_block) return;
    uint8_t e8 = 0xff;
    if (!sread(E + 8, &e8, 1)) return;
    const int near_dump = s_c3_present[e8] <= dump_present() && s_c3_present[e8] + 4 >= dump_present();   /* (the other views: near the dump only) */
    if ((!e8 || near_dump) && s_c3_copy[e8] && s_c3_size[e8] && s_c3_size[e8] <= 0x4000 && hos_guest_range(s_c3_copy[e8], s_c3_size[e8])) {   /* (0x3500 in the HF run) */
        static _Thread_local uint8_t b[0x4000];
        /* (the copies live in a GPU-visible buffer process_vm_readv does not read: copied as the game's own stores reach it) */
        memcpy(b, GP(s_c3_copy[e8]), s_c3_size[e8]);
        hr.engine_block(e8 ? EB_VIEW_C3 | e8 : 3, s_c3_present[e8], b, s_c3_size[e8]);
    }
    uint32_t size = 0;
    sread(view + 0x420, &size, 4);
    s_c3_copy[e8] = copy, s_c3_size[e8] = size, s_c3_present[e8] = hos_present_count;
    {   /* (the view elements seen at the dump present: which b[E+8] reach B693 / B258) */
        static uint8_t told[0x100];
        if (hos_present_count == dump_present() && !__atomic_exchange_n(&told[e8], 1, __ATOMIC_ACQ_REL))
            hos_log("model mirror: c3 writer at present %lld: view element %#llx b[E+8] %u, view %#llx, copy %#llx, %u bytes", (long long)hos_present_count,
                    (unsigned long long)E, e8, (unsigned long long)view, (unsigned long long)copy, size);
    }
}
PATCH_AT(0x80082d28, word(0x17fff929), before, none, mirror_c3_block, x22, x21, x10) { c3_block(x22, x21, x10); }
/* (job_scheduler_virtual's twin B258 0x80084b1c..0x80084be0: E = x20, view = x22, the copy x25, before m15's store) */
PATCH_AT(0x80084bd4, word(0xf8286b29), before, none, mirror_c3_block_v, x20, x22, x25) { c3_block(x20, x22, x25); }
/* ---- the view slots' own context copies (check values; the cascade cameras 5..7 among them): ubo_view_camera_write
   0x806dc520 (x0 P, layer_step_kind1's only call) walks P's views [P+0x18] + 0x480 k, k < h[P+0x10] (the render jobs'
   view index k: [P+0x18] + 0x480 k is their cull volume's view, mirror_rjr_cull), each with b[+0x46a] bit 0 set, and
   writes the current copy [view+0x3f8] (w[view+0x420] bytes; ring index b[+0x42a]). As c3_block does for the main view
   (job_scheduler's B693 reaches only b[E+8] 0: the cascade views do not pass it), a view's copy is read one call later
   (that frame's other writers done; the ring of copies has not come back to it) and sent as EB_VIEW_SLOT_C3 | k at the
   present it was written in, near the compared present (dump - 4 .. dump) only */
static long long s_vs_present[0x40];
static uint64_t s_vs_copy[0x40];
static uint32_t s_vs_size[0x40];
PATCH_AT(0x806dc520, word(0xd503237f), before, none, mirror_view_slot_c3, x0, w1) {
    if (!level() || !hr.engine_block || !x0) return;
    int16_t nv = 0;
    const uint64_t views = rq(x0 + 0x18);
    if (!views || !sread(x0 + 0x10, &nv, 2) || nv <= 0) return;
    {   /* (every present: the main view's record and the writer's other inputs, EB_VIEW_CAMERA_IN: hr writes the c3 camera
           members from its own camera with the registration fields taken from it, and checks the record) */
        static uint8_t b[sizeof(struct view_camera_in) + 0x480];
        struct view_camera_in h = {0, 0, w1, 0};
        sread(x0 + 0x5e0, &h.pipeline_mask, 4), sread(hos_img_addr(0x84e9f6c0), &h.range_flag, 4);
        memcpy(b, &h, sizeof h);
        if (sread(views, b + sizeof h, 0x480)) hr.engine_block(EB_VIEW_CAMERA_IN, hos_present_count, b, sizeof b);
    }
    const long long d = dump_present();
    for (int k = 0; k < nv && k < 0x40; k++) {
        const uint64_t v = views + 0x480ull * k;
        if (s_vs_copy[k] && s_vs_present[k] <= d && s_vs_present[k] + 4 >= d && s_vs_size[k] && s_vs_size[k] <= 0x4000 &&
            hos_guest_range(s_vs_copy[k], s_vs_size[k])) {
            static uint8_t b[0x4000];   /* (one caller: layer_step_kind1) */
            memcpy(b, GP(s_vs_copy[k]), s_vs_size[k]);   /* (GPU-visible memory: read directly, as c3_block) */
            hr.engine_block(EB_VIEW_SLOT_C3 | (uint32_t)k, s_vs_present[k], b, s_vs_size[k]);
        }
        uint8_t on = 0;
        uint32_t size = 0;
        sread(v + 0x46a, &on, 1), sread(v + 0x420, &size, 4);
        s_vs_copy[k] = (on & 1) ? rq(v + 0x3f8) : 0, s_vs_size[k] = size, s_vs_present[k] = hos_present_count;
        if (hos_present_count == d && k < 8) {
            static uint8_t told[8];
            if (!__atomic_exchange_n(&told[k], 1, __ATOMIC_ACQ_REL))
                hos_log("model mirror: view slot c3 at present %lld: P %#llx view %d of %d: on %u, copy %#llx, %u bytes", (long long)d,
                        (unsigned long long)x0, k, nv, on & 1, (unsigned long long)s_vs_copy[k], size);
        }
    }
}
/* ---- the sun shadow cascade passes' registration inputs (hr/port/shadow/cascade_pass_key.h render_pass_desc_init_cascade,
   pass_key_depth_shadow_cascade): at render_pass_desc_init's entry 0x80554440 (x0 the pipeline L, x1 the view element V,
   w2 the pass index i; i 1..4 the cascades), at the compared present: the pipeline's fields, the shadow module A =
   L + 0xae0 and its objects, the queue sets, V and its six pass queues with their records, key records and recorded
   jobs (EB_GUEST_OBJECTS; a call record {u64 L, u64 V, u32 i, u32 0} per call). V's pass entries after the call are
   the check values (taken with V at the next call: the snapshot keeps the first copy of V only, so the host takes the
   key from the port) */
PATCH_AT(0x80554440, word(0xd503237f), before, none, mirror_pass_desc_init, x0, x1, w2) {
    if (!level() || !(snap_on() || fs_open()) || !x0 || !x1 || w2 < 1 || w2 > 4) return;
    struct { uint64_t L, V; uint32_t i, pad; } rec = {x0, x1, w2, 0};
    snap_record(SNAP_PIPELINE, &rec, sizeof rec);
    if (snap_obj(x0 + 0x140, 0x40, SNAP_PIPELINE, 0)) {
        snap_obj(x0 + 0x3270, 0x20, SNAP_PIPELINE, 0), snap_obj(x0 + 0x3b00, 0x80, SNAP_PIPELINE, 0), snap_obj(x0 + 0x3c00, 0x40, SNAP_PIPELINE, 0);
        uint32_t nq = 0;
        sread(x0 + 0x3278, &nq, 4);
        if (nq > 16) nq = 16;
        snap_obj(rq(x0 + 0x3280), 0x830u * nq, SNAP_QUEUE_SETS, 0);
    }
    snap_shadow_module(x0);   /* (every present: the registration objects; once a present, by A's dedup) */
    if (!snap_obj(x1, 0x5500, SNAP_VIEW_ELEMENT, 0)) return;
    const uint64_t qs = rq(x1 + 0x600);
    for (uint32_t q = 0; qs && q < 6; q++) snap_queue(qs + 0x100ull * q);
}
/* ---- the pass queues' jobs (shadow::PassQueue, QueueKeyRecord, RecordedJob) as pass_job_caller 0x806688c0 finds them:
   render_pass_desc_init runs before the job build (the key records there are empty / short); pass_job_caller runs after
   it, on the thread drawing the view (sead::MainThread at the compared present, before its fence; checked in run
   cap_hyrulefield_adult p1500: queue 0 5 key records at index 5, 6 from index 21, the first with 6 jobs). At its entry
   (x0 V, w2 the pass index), every call of the compared present: a SNAP_PASS_JOB_CALL record and the six queues'
   lists */
PATCH_AT(0x806688c0, word(0xd503237f), before, none, mirror_pass_job_caller, x0, w2) {
    if (!level() || !snap_on() || !x0) return;
    const uint64_t qs = rq(x0 + 0x600);
    if (!qs) return;
    struct { uint64_t V; uint32_t index; uint16_t mode, pad; uint8_t q[6][0x100]; } *rec = NULL;
    static uint8_t s_buf[16 + 6 * 0x100];
    static os_mutex lock = OS_MUTEX_INIT;
    os_mutex_lock(&lock);
    rec = (void *)s_buf;
    memset(rec, 0, sizeof s_buf);
    rec->V = x0, rec->index = w2;
    sread(x0 + 0x54dc, &rec->mode, 2);
    for (uint32_t q = 0; q < 6; q++) sread(qs + 0x100ull * q, rec->q[q], 0x100);
    snap_record(SNAP_PASS_JOB_CALL, s_buf, sizeof s_buf);
    os_mutex_unlock(&lock);
    for (uint32_t q = 0; q < 6; q++) snap_queue_body(qs + 0x100ull * q);
}
/* ---- cull_grid_occluder's inputs (hr/port/cull/occluder_build.h GridDepthBuffer, GridOccluder), engine block
   EB_GRID_DEPTH_IN | view, at the compared present: in job_calc_runner at 0x80099db0 (add x1, x8, #0x608, before the
   bl 0x80099db4; no block starts there), after report_reader_a 0x80099d80 filled the grid and
   depth_grid_current_frustum_set 0x80099d90 the current camera's frustum DBX+0x2f50. x0 = DBX = x25 + 0x1c0, O = x8 +
   0x608, the view index csel(w24 < w[L+0x130] ? w24 : 0) (0x80099da4..0x80099da8, L = x22; w8 is the vd pointer here). Layout:
   {u64 DBX, u64 O, u32 view, u32 grid samples n, u32 level entries, u32 0}, DBX's fields as GridDepthBuffer names them
   (h +0x10, 2 x u8 0, f32 +0x2ce0, +0x2ce4, +0x2ce8, +0x2d18, 12 x f32 +0x2d20, i32 +0x37bc, +0x37c0), the offset argument
   DBX+0x2cf0 (8 bytes) and the projection argument DBX+0x2d80 (0x40 bytes) frustum_from_projection reads (0x80360a84..
   0x80360b04: a5 +0..+0x3f, a6 +0..+7), the current camera's frustum DBX+0x2f50 (0x270), O's 0x738 bytes before the
   build (its configuration and the arrays' bounds and pointers), the pyramid level table (the level entries, 6 bytes
   each, [O+0x6c8]: kept across frames unless flags bit 7) and the n = GW x GH grid samples (8 bytes each, [DBX+0x2cd8]).
   Block 0x818 (O after the build, at cull_cpu_shapes) stays the check value */
enum { kGdSamples = 1u << 16, kGdLevels = 4096 };
static _Thread_local struct { uint64_t O; uint32_t view; } s_gd_call;
static _Thread_local struct { uint64_t DBX, O; uint32_t view; long long present; } s_gd_build;   /* (this thread's last build: the m23 grid's tie) */   /* (this thread's build: set at 0x80099db0, read at its return) */
static void occluder_block(uint64_t O, uint8_t *b, uint32_t cap, uint32_t *len);
static uint8_t s_gd_buf[64 + 0x38 + 8 + 0x40 + 0x270 + 0x738 + kGdLevels * 6 + kGdSamples * 8];
static os_mutex s_gd_lock;
PATCH_AT(0x80099db0, word(0x91182101), before, none, mirror_grid_depth_inputs, x0, x8, w24, x22) {
    if (!level() || !hr.engine_block || !x0 || !x8 || hos_present_count != dump_present()) return;
    const uint64_t DBX = x0, O = x8 + 0x608;
    uint32_t L130 = 0;
    sread(x22 + 0x130, &L130, 4);
    const uint32_t view = w24 < L130 ? w24 : 0;
    os_mutex_lock(&s_gd_lock);
    uint8_t *b = s_gd_buf, *p = b + 32;
    uint16_t st = 0;
    int32_t gw = 0, gh = 0;
    sread(DBX + 0x10, &st, 2), sread(DBX + 0x37bc, &gw, 4), sread(DBX + 0x37c0, &gh, 4);
    memcpy(p, &st, 2), p[2] = p[3] = 0, p += 4;
    if (!sread(DBX + 0x2ce0, p, 12)) memset(p, 0, 12);
    p += 12;
    if (!sread(DBX + 0x2d18, p, 4)) memset(p, 0, 4);
    p += 4;
    if (!sread(DBX + 0x2d20, p, 48)) memset(p, 0, 48);
    p += 48;
    memcpy(p, &gw, 4), memcpy(p + 4, &gh, 4), p += 8;
    if (!sread(DBX + 0x2cf0, p, 8)) memset(p, 0, 8);
    p += 8;
    if (!sread(DBX + 0x2d80, p, 0x40)) memset(p, 0, 0x40);
    p += 0x40;
    if (!sread(DBX + 0x2f50, p, 0x270)) memset(p, 0, 0x270);
    p += 0x270;
    uint8_t *ob = p;
    if (!sread(O, p, 0x738)) memset(p, 0, 0x738);
    p += 0x738;
    uint32_t nlev = 0;
    memcpy(&nlev, ob + 0x6c0, 4);
    uint64_t lev = 0;
    memcpy(&lev, ob + 0x6c8, 8);
    if (nlev > kGdLevels) nlev = kGdLevels;
    if (nlev && (!lev || !sread(lev, p, 6ull * nlev))) memset(p, 0, 6ull * nlev);
    p += 6ull * nlev;
    uint64_t n = gw > 0 && gh > 0 ? (uint64_t)gw * (uint64_t)gh : 0;
    if (n > kGdSamples) n = kGdSamples;
    const uint64_t grid = rq(DBX + 0x2cd8);
    int dev = 0;
    if (n && (!grid || !sread(grid, p, 8 * n))) {
        dev = grid && block_read(grid, p, 8 * n);
        if (!dev) memset(p, 0, 8 * n);
    }
    p += 8 * n;
    const uint32_t h[4] = {view, (uint32_t)n, nlev, 0};
    memcpy(b, &DBX, 8), memcpy(b + 8, &O, 8), memcpy(b + 16, h, 16);
    s_gd_call.O = O, s_gd_call.view = view;
    s_gd_build.DBX = DBX, s_gd_build.O = O, s_gd_build.view = view, s_gd_build.present = hos_present_count;
    hr.engine_block(EB_GRID_DEPTH_IN | (view & 0xff), hos_present_count, b, (uint32_t)(p - b));
    static int told;
    if (told++ < 8)
        hos_log("model mirror: grid depth inputs view %u at present %lld: state %#x, grid %dx%d (%s), %u levels, O %#llx", view,
                (long long)hos_present_count, st, gw, gh, dev ? "read directly" : "read", nlev, (unsigned long long)O);
    os_mutex_unlock(&s_gd_lock);
}
/* - EB_GRID_DEPTH_OUT | view: O after the build, at the call's return 0x80099db8 (ldur x10, [x29, #-0x58]; not a branch
     target), the same call and present as EB_GRID_DEPTH_IN | view (whose header names the same O): {u64 O, u32 view,
     u32 0}, then block 0x818's layout of O (O's 0x6e0 bytes, the depth cells, the pyramid cells, the levels) */
PATCH_AT(0x80099db8, word(0xf85a83aa), before, none, mirror_grid_depth_out) {
    const uint64_t O = s_gd_call.O;
    s_gd_call.O = 0;
    if (!O || !level() || !hr.engine_block || hos_present_count != dump_present()) return;
    static uint8_t b[16 + 0x6e0 + (1u << 21)];
    static os_mutex lock;
    os_mutex_lock(&lock);
    uint32_t len = 0;
    occluder_block(O, b + 16, sizeof b - 16, &len);
    if (len) {
        const uint32_t h[2] = {s_gd_call.view, 0};
        memcpy(b, &O, 8), memcpy(b + 8, h, 8);
        hr.engine_block(EB_GRID_DEPTH_OUT | (s_gd_call.view & 0xff), hos_present_count, b, 16 + len);
    }
    hos_log("model mirror: grid depth out view %u at present %lld: O %#llx, %u bytes", s_gd_call.view, (long long)hos_present_count,
            (unsigned long long)O, len);
    os_mutex_unlock(&lock);
}
/* ---- the grid the c3 member m23 (+0xc10..) gets (a check value), engine block EB_GRID_M23 | view: job_calc_runner
   fills the staging vd + 0xd40 (hr/port/cull/depth_grid.h DepthGridStaging, 0x2420 bytes) from O after the occluder
   build (0x80099e58..0x8009a0f0) and hands it to depth_grid_camera_write 0x80365b70 (x0 DBX = [sp+0x18] + 0x1c0, x1
   the staging); ubo_view_camera_write's m23 copy reads the staging (VR+0x2e0). Taken at 0x8009a0f8 (add x0, x8, #0x1c0;
   not a block start: B51 is 0x8009a0f0), x8 = [sp+0x18], x1 the staging, at the compared present, tied to this thread's
   last build at 0x80099db0 (the 0x22000 / 0x22f00 blocks' call): {u64 DBX, u64 staging, u64 the build's O, u32 the
   build's view, u32 1 when the build's DBX is this DBX and its present this one, else 0} then the 0x2420 bytes */
PATCH_AT(0x8009a0f8, word(0x91070100), before, none, mirror_grid_m23, x8, x1) {
    if (!level() || !hr.engine_block || !x1 || hos_present_count != dump_present()) return;
    static _Thread_local uint8_t b[32 + 0x2420];
    const uint64_t DBX = x8 + 0x1c0;
    const uint32_t tied = s_gd_build.DBX == DBX && s_gd_build.present == hos_present_count;
    const uint32_t h[2] = {s_gd_build.view, tied};
    memcpy(b, &DBX, 8), memcpy(b + 8, &x1, 8), memcpy(b + 16, &s_gd_build.O, 8), memcpy(b + 24, h, 8);
    if (!sread(x1, b + 32, 0x2420) && !block_read(x1, b + 32, 0x2420)) return;
    hr.engine_block(EB_GRID_M23 | (s_gd_build.view & 0xff), hos_present_count, b, sizeof b);
    static int told;
    if (told++ < 8)
        hos_log("model mirror: grid m23 at present %lld: DBX %#llx staging %#llx, the build's view %u O %#llx (%s)", (long long)hos_present_count,
                (unsigned long long)DBX, (unsigned long long)x1, s_gd_build.view, (unsigned long long)s_gd_build.O, tied ? "tied" : "NOT TIED to this present's build");
}
/* (0x818's layout of O: O's first 0x6e0 bytes, the depth cells (w[O+0x5c0] · w[O+0x5c4], 8 bytes each, [O+0x668]), the
   pyramid cells (w[O+0x6b0], 12 bytes, [O+0x6b8]), the levels (w[O+0x6c0], 6 bytes, [O+0x6c8]); *len 0: unreadable or
   over cap) */
static void occluder_block(uint64_t O, uint8_t *b, uint32_t cap, uint32_t *len) {
    *len = 0;
    if (!O || cap < 0x6e0 || !sread(O, b, 0x6e0)) return;
    int32_t stride, H; uint32_t npyr, nlev;   /* (the current projection setup O+0x5a0: nx +0x20, ny +0x24; +0x32 is ny - 1) */
    memcpy(&stride, b + 0x5c0, 4), memcpy(&H, b + 0x5c4, 4), memcpy(&npyr, b + 0x6b0, 4), memcpy(&nlev, b + 0x6c0, 4);
    if (H < 0) H = 0;
    const uint64_t ncell = stride > 0 ? (uint64_t)stride * H : 0;
    const uint64_t need = 0x6e0 + ncell * 8 + (uint64_t)npyr * 12 + (uint64_t)nlev * 6;
    if (need > cap) return;
    uint8_t *w = b + 0x6e0;
    if (ncell && !sread(rq(O + 0x668), w, ncell * 8)) return;
    w += ncell * 8;
    if (npyr && !sread(rq(O + 0x6b8), w, npyr * 12)) return;
    w += npyr * 12;
    if (nlev && !sread(rq(O + 0x6c8), w, nlev * 6)) return;
    *len = (uint32_t)need;
}
static uint64_t s_main_occluder;   /* (the main view's O = [V+0x818], once per present) */
/* ---- cull_cpu_shapes 0x8009bb80 (x0 the model, w1 the flags, x2 the views (0x830 bytes each), w3 their count): the
   engine-read cull inputs (docs/graphics/zoo-inputs.md "Engine-computed inputs"). Per call: the model's cull flags
   F = h[model+0x10] & w1 (bit 4 the occluder path). Once per present: the main view's (h[V+0] == 0) occluder
   O = [V+0x818], handed over as engine block 0x818: O's first 0x6e0 bytes, then the depth cells (w[O+0x5c0] ·
   w[O+0x5c4], 8 bytes each, from [O+0x668]), the pyramid cells (w[O+0x6b0], 12 bytes, [O+0x6b8]) and the levels
   (w[O+0x6c0], 6 bytes, [O+0x6c8]) */
static volatile long long s_occ_present = -1;
static void ccs_snapshot(uint64_t model, uint32_t flags, uint64_t views, uint32_t count, uint64_t ctx, uint32_t arena);
PATCH_AT(0x8009bb80, word(0xd503237f), before, none, mirror_ccs_entry, x0, w1, x2, w3, x4, w5) {
    if (!level()) return;
    snap_flush(0);
    {   /* (a per-present count of the calls whose model's material set [m+0x38] has kRebuild (b[set+0x21] bit 0), logged
           at the next present's first call) */
        static long long s_rb_present = -1;
        static uint32_t s_rb_calls, s_rb_set;
        const long long pr = hos_present_count;
        const long long was = __atomic_load_n(&s_rb_present, __ATOMIC_ACQUIRE);
        if (pr != was && __atomic_compare_exchange_n(&s_rb_present, (long long *)&was, pr, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            const uint32_t c = __atomic_exchange_n(&s_rb_calls, 0, __ATOMIC_ACQ_REL), r = __atomic_exchange_n(&s_rb_set, 0, __ATOMIC_ACQ_REL);
            if (was >= 0 && c && (r || was % 100 == 0))   /* (every present with a rebuild, else every 100th) */
                hos_log("model mirror: cull_cpu_shapes at present %lld: %u calls, %u with the set's kRebuild (b[[m+0x38]+0x21] bit 0)", was, c, r);
        }
        uint8_t f = 0;
        const uint64_t set = x0 ? rq(x0 + 0x38) : 0;
        __atomic_fetch_add(&s_rb_calls, 1, __ATOMIC_RELAXED);
        if (set && sread(set + 0x21, &f, 1) && (f & 1)) __atomic_fetch_add(&s_rb_set, 1, __ATOMIC_RELAXED);
    }
    if (snap_on() || fs_open()) ccs_snapshot(x0, w1, x2, w3, x4, w5);
    if (!hr.model_cull_flags) return;
    uint16_t f = 0;
    if (sread(x0 + 0x10, &f, 2)) hr.model_cull_flags(x0, f & w1);
    /* (the model's sphere [model+0x60] (x, y, z, r, model space) as its last cull wrote it, 0x8009c318..0x8009c328 or
       the other paths: the instances' world spheres are made from it; engine-computed) */
    if (hr.model_sphere) {
        float s[4];
        const uint64_t q = rq(x0 + 0x60);
        if (q && sread(q, s, 16)) hr.model_sphere(x0, s);
    }
    /* (the model's shape items' path flags w[SI+0x54] by shape entry index h[SI+0x18], all h[model+0xf4] items of
       [model+0x158] (the default model_shape_item_get 0x80517340's array; a model whose [[model]+0x1f0] is another vfunc
       is read the same way, STOPGAP(shape-item-get)), and h[model+0x2fc]: engine-computed (model_unit_init). Bit 31 of
       an item's index word: the item is instanced ([SI] the instanced drawer's vtable 0x84c324d0, whose +0x58 is
       draw_occlusion_gated_b 0x800955a0 in place of the default [g_84cb5dc0]); bit 31 of the unit word: the model's
       instance set [model+0x48] is set) */
    if (hr.model_shape_flags) {
        uint16_t n = 0, u2fc = 0;
        const uint64_t arr = rq(x0 + 0x158);
        const uint32_t has_set = rq(x0 + 0x48) ? 0x80000000u : 0;
        if (sread(x0 + 0xf4, &n, 2) && sread(x0 + 0x2fc, &u2fc, 2) && arr && n <= 256) {
            uint64_t items[256];
            uint32_t pairs[512], k = 0;
            if (n && !sread(arr, items, 8ull * n)) n = 0;
            for (uint32_t i = 0; i < n; i++) {
                uint16_t idx = 0;
                uint32_t w54 = 0;
                if (!items[i] || !sread(items[i] + 0x18, &idx, 2) || !sread(items[i] + 0x54, &w54, 4)) continue;
                pairs[2 * k] = idx | (guest_of(rq(items[i])) == 0x84c324d0ull ? 0x80000000u : 0), pairs[2 * k + 1] = w54, k++;
            }
            hr.model_shape_flags(x0, u2fc | has_set, k, pairs);
        }
    }
    const long long pc = hos_present_count;
    long long old = s_occ_present;
    if (old == pc || !hr.engine_block) return;
    if (!__atomic_compare_exchange_n(&s_occ_present, &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    for (uint32_t i = 0; i < w3 && i < 16; i++) {
        const uint64_t V = x2 + 0x830ull * i;
        uint16_t h0 = 0xffff;
        if (!sread(V, &h0, 2) || h0 != 0) continue;
        const uint64_t O = rq(V + 0x818);
        __atomic_store_n(&s_main_occluder, O, __ATOMIC_RELEASE);
        return;
    }
}
/* (the cascade test of cull_cpu_shapes, 0x800a0550 (every path of the test passes it; 0x800a054c is a branch target): x25 the cull context K, x28
   the skip words' cursor (the cascade i's at [x28 + 8i]), [sp+0x128] the view index; once per present and view) */
static volatile long long s_skip_present[4] = {-1, -1, -1, -1};
PATCH_AT(0x800a0550, word(0xf946b328), before, none, mirror_cascade_skip, x25, x28, sp) {
    if (!level() || !hr.engine_block) return;
    uint64_t view = 0;
    if (!sread(sp + 0x128, &view, 8)) return;
    view &= 0xffffffffu;
    if (view >= 4) return;
    const long long pc = hos_present_count;
    long long old = s_skip_present[view];
    if (old == pc || !__atomic_compare_exchange_n(&s_skip_present[view], &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    /* (the view's shadow record F = [K+0xd60] + 0x15d0·view (0x800a04d4..0x800a04e0) as cascade_sphere_bits /
       cascade_box_test read it (hr/port/cull/cascade_box.h SunShadow, ShadowContext). Engine block 0x20500 | view:
       +0x00 the sphere test's pointer to member F+0x1d0 / +0x1d8 and +0x10 the box test's F+0x1c0 / +0x1c8 (the
       function as a guest code address, hos_code_ptr_as_guest, when the adjustment's bit 0 is clear, else the vtable
       offset), +0x20 / +0x28 the
       functions they resolve to (guest; [[F + adj >> 1] + fn] when virtual), +0x30 F+0x250 (cascade_count), +0x34
       F+0x2b0, +0x38 F+0x388 (planes_count), +0x3c K+0xd58 (shadow_count), +0x40 f[K+0xd88 + 8k] for k < 16 and
       k < F+0x250, then from +0x80 the cascade records R = [F+0x390] + 0x628·k, k < F+0x388 and k < 8, 0x184 bytes
       each: R+0x490 (plane_count) and R+0x494..+0x613 (24 planes nx, ny, nz, d)) */
    enum { kRec = 4 + 24 * 16, kRecs = 8 };
    const uint64_t F = rq(x25 + 0xd60) + 0x15d0ull * view;
    static uint8_t c[0x80 + kRecs * kRec];
    memset(c, 0, sizeof c);
    uint64_t pm[4] = {0, 0, 0, 0};   /* (F+0x1d0, +0x1d8, +0x1c0, +0x1c8) */
    if (!sread(F + 0x1d0, pm, 16) || !sread(F + 0x1c0, pm + 2, 16)) return;
    uint64_t res[2];
    /* (the functions are host code pointers: a64_guest_of gives their guest addresses) */
    for (int t = 0; t < 2; t++) {
        const uint64_t fn = pm[2 * t], adj = pm[2 * t + 1];
        if (adj & 1) res[t] = a64_guest_of(rq(rq(F + ((int64_t)adj >> 1)) + fn));
        else res[t] = a64_guest_of(fn), pm[2 * t] = res[t];
    }
    memcpy(c, pm, 32), memcpy(c + 0x20, res, 16);
    int32_t cc = 0, bt = 0;
    uint32_t nrec = 0, nshadow = 0;
    if (!sread(F + 0x250, &cc, 4) || !sread(F + 0x2b0, &bt, 4) || !sread(F + 0x388, &nrec, 4) || !sread(x25 + 0xd58, &nshadow, 4)) return;
    memcpy(c + 0x30, &cc, 4), memcpy(c + 0x34, &bt, 4), memcpy(c + 0x38, &nrec, 4), memcpy(c + 0x3c, &nshadow, 4);
    for (int k = 0; k < 16 && k < cc; k++) sread(x25 + 0xd88 + 8ull * k, c + 0x40 + 4 * k, 4);
    const uint64_t R0 = rq(F + 0x390);
    for (uint32_t k = 0; k < nrec && k < kRecs && R0; k++)
        if (!sread(R0 + 0x628ull * k + 0x490, c + 0x80 + k * kRec, kRec)) break;
    hr.engine_block(0x20500 | (uint32_t)view, pc, c, sizeof c);
}

/* (sun_shadow_view_update's call of sun_shadow_cascade_ranges, 0x80731464 (bl): x0 = x21 the view's sun shadow F, x1 the
   camera view (3x4), x2 its projection (4x4), x19 the view element (b[+8] the view index), x20 the shadow module A.
   Engine block 0x20600 | view, once per present: the ranges' and the setup's inputs as the view update leaves them
   (hr/shadow_port.h ShadowRangesIn: F's fields, the fit state F+0x152c, the splits and margins, each record's 0x628
   bytes and its body's polygon storage), the depth mode word [[g_84ca5858]], and what decides the calls between the
   ranges and the refits (f_83566020: [[A+8]+0x1a58] bits 0..3, the entries [A+0xf00] + 0x14 k, k < w[A+0xef8], byte
   +0x10 bit 0), and h[A+0x234] at +0x24 (bit 1 clear: the view update wrote the splits from the config), b[F+0x3e8] at +0x26 (1: the
   VSM pass runs after the cascades)) */
enum { kRgRecs = 8, kRgItems = 32, kRgBody = 3 * (8 + kRgItems * 8), kRgRec = 0x628 + kRgBody, kRgHead = 0x190 };
static volatile long long s_ranges_present[4] = {-1, -1, -1, -1};
PATCH_AT(0x80731464, word(0x940006b7), before, none, mirror_shadow_ranges, x0, x1, x2, x19, x20) {
    if (!level() || !hr.engine_block) return;
    uint8_t vb = 0;
    if (!sread(x19 + 8, &vb, 1) || vb >= 4) return;
    const long long pc = hos_present_count;
    long long old = s_ranges_present[vb];
    if (old == pc || !__atomic_compare_exchange_n(&s_ranges_present[vb], &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    static uint8_t c[kRgHead + kRgRecs * kRgRec];
    memset(c, 0, sizeof c);
    const uint64_t F = x0;
    int32_t n = 0;
    uint32_t nrec = 0;
    if (!sread(F + 0x250, c + 0x00, 4) || !sread(F + 0x2b0, c + 0x04, 4) || !sread(F + 0x358, c + 0x08, 4) ||
        !sread(F + 0x388, c + 0x0c, 4) || !sread(F + 0x1528, c + 0x10, 1))
        return;
    memcpy(&n, c, 4), memcpy(&nrec, c + 0x0c, 4);
    memcpy(c + 0x14, &g_84e9f6c0, 4);
    const uint64_t cfg = rq(x20 + 8);
    if (!sread(cfg + 0x1a58, c + 0x18, 4) || !sread(x20 + 0xef8, c + 0x1c, 4) || !sread(x20 + 0x234, c + 0x24, 2) || !sread(F + 0x3e8, c + 0x26, 1)) return;
    {
        uint32_t ne = 0, on = 0;
        memcpy(&ne, c + 0x1c, 4);
        const uint64_t E = rq(x20 + 0xf00);
        for (uint32_t k = 0; k < ne && k < 0x1000 && E; k++) {
            uint8_t b = 0;
            if (sread(E + 0x14ull * k + 0x10, &b, 1) && (b & 1)) on++;
        }
        memcpy(c + 0x20, &on, 4);
    }
    if (!sread(x1, c + 0x28, 0x30) || !sread(x2, c + 0x58, 0x40) || !sread(F + 0x152c, c + 0x98, 0x74)) return;
    const int32_t nc = n > 1 ? n : 1;
    const uint64_t sp_ = rq(F + 0x330), mg = rq(F + 0x378);
    if (sp_) sread(sp_, c + 0x110, 4ull * (nc + 1 <= 16 ? nc + 1 : 16));
    if (mg) sread(mg, c + 0x150, 4ull * (nc <= 16 ? nc : 16));
    const uint64_t R0 = rq(F + 0x390);
    for (uint32_t k = 0; k < nrec && k < kRgRecs && R0; k++) {
        uint8_t *r = c + kRgHead + k * kRgRec;
        const uint64_t R = R0 + 0x628ull * k;
        if (!sread(R, r, 0x628)) return;
        /* (the body R+0x80: lists +0x18 / +0x30 {u32 capacity, u32, items, i32 count}; per item slot (< capacity, < 32)
           the polygon's {u32 capacity, i32 count}) */
        uint8_t *b = r + 0x628;
        for (int l = 0; l < 3; l++, b += 8 + kRgItems * 8) {   /* (lists 0, 1, then the cut segments' list R+0x80) */
            const uint64_t L = l < 2 ? R + 0x80 + 0x18 + 0x18ull * l : R + 0x80;
            uint32_t cap = 0;
            int32_t cnt = 0;
            if (!sread(L, &cap, 4) || !sread(L + 0x10, &cnt, 4)) return;
            memcpy(b, &cap, 4), memcpy(b + 4, &cnt, 4);
            const uint64_t items = rq(L + 8);
            for (uint32_t i = 0; i < cap && i < kRgItems && items; i++) {
                const uint64_t P = rq(items + 8ull * i);
                if (P) sread(P, b + 8 + 8 * i, 4), sread(P + 0x10, b + 8 + 8 * i + 4, 4);
            }
        }
    }
    hr.engine_block(0x20600 | (uint32_t)vb, pc, c, sizeof c);
}

/* (sun_shadow_split_update 0x80492370's entry: x0 the shadow quality object Q ([scene+0xb30]), w1 the view index, x2 the
   camera block C (camera + 0x60), x3 the shadow record's R+0x608, x4 the env cascade record, x5 [frame+0x1b28]. Engine
   block 0x20700 | view, once per present (hr/shadow_port.cpp's layout): Q 0x108, then the view index, K+0xd58, F+0x388
   (F = [K+0xd60] + 0x15d0 · (view < K+0xd58 ? view : 0), K = [Q+8]), K+0x19d8, w[R+0x608], f[R+0xca8], f[x4+0x7220],
   x5 != 0, w[x5+0x220], F's index; at +0x130 Q's per-view records [Q+0x18] (4 x 0x10); at +0x170 C 0x1e4) */
static volatile long long s_split_present[4] = {-1, -1, -1, -1};
PATCH_AT(0x80492370, word(0xd503237f), before, none, mirror_shadow_split, x0, x1, x2, x3, x4, x5) {
    if (!level() || !hr.engine_block) return;
    const uint32_t view = (uint32_t)x1;
    if (view >= 4) return;
    const long long pc = hos_present_count;
    long long old = s_split_present[view];
    if (old == pc || !__atomic_compare_exchange_n(&s_split_present[view], &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    static uint8_t c[0x360];
    memset(c, 0, sizeof c);
    if (!sread(x0, c, 0x108)) return;
    memcpy(c + 0x108, &view, 4);
    const uint64_t K = rq(x0 + 8);
    uint32_t ns = 0, vc = 0;
    if (!K || !sread(K + 0xd58, &ns, 4)) return;
    memcpy(c + 0x10c, &ns, 4);
    const uint32_t fi = view < ns ? view : 0;
    memcpy(c + 0x12c, &fi, 4);
    const uint64_t F = rq(K + 0xd60) + 0x15d0ull * fi;
    if (!sread(F + 0x388, c + 0x110, 4) || !sread(K + 0x19d8, c + 0x114, 4)) return;
    if (x3) sread(x3, c + 0x118, 4), sread(x3 + 0x6a0, c + 0x11c, 4);
    if (!sread(x4 + 0x7220, c + 0x120, 4)) return;
    const uint32_t hb = x5 != 0;
    memcpy(c + 0x124, &hb, 4);
    if (x5) sread(x5 + 0x220, c + 0x128, 4);
    sread(x0 + 0x10, &vc, 4);
    const uint64_t V = rq(x0 + 0x18);
    if (V) sread(V, c + 0x130, 0x10ull * (vc < 4 ? vc : 4));
    if (!sread(x2, c + 0x170, 0x1e4)) return;
    hr.engine_block(0x20700 | view, pc, c, sizeof c);
}

/* (scene_resolution_update's call of view_focus_smooth, 0x831f38a4 (bl): x0 the focus set D ([scene+0xb78]), w1 the view
   index, x2 the owner O (or null), s0 the frame step. Engine block 0x20800 | view, once per present: D 0x28, the view,
   the step, bytes O != 0, [O+0x78] != 0, [O+0x1f0] != 0, h[O+0x8a]; at +0x38 D's views [D+0x10] (4 x 0x28); at +0xd8
   [O+0x78] + 8 (0x30), +0x108 [O+0x1f0] + 0x10 (0x30), +0x138 &g_84ea1c80 + 8 (0x30)) */
static volatile long long s_focus_present[4] = {-1, -1, -1, -1};
PATCH_AT(0x831f38a4, word(0x9745a673), before, none, mirror_shadow_focus, x0, x1, x2, s0) {
    if (!level() || !hr.engine_block) return;
    const uint32_t view = (uint32_t)x1;
    if (view >= 4) return;
    const long long pc = hos_present_count;
    long long old = s_focus_present[view];
    if (old == pc || !__atomic_compare_exchange_n(&s_focus_present[view], &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    static uint8_t c[0x168];
    memset(c, 0, sizeof c);
    if (!x0 || !sread(x0, c, 0x28)) return;
    memcpy(c + 0x28, &view, 4), memcpy(c + 0x2c, &s0, 4);
    uint32_t vc = 0;
    memcpy(&vc, c + 8, 4);
    const uint64_t V = rq(x0 + 0x10);
    if (V) sread(V, c + 0x38, 0x28ull * (vc < 4 ? vc : 4));
    if (x2) {
        c[0x30] = 1;
        const uint64_t t = rq(x2 + 0x78), a = rq(x2 + 0x1f0);
        c[0x31] = t != 0, c[0x32] = a != 0;
        sread(x2 + 0x8a, c + 0x34, 2);
        if (t) sread(t + 8, c + 0xd8, 0x30);
        if (a) sread(a + 0x10, c + 0x108, 0x30);
    }
    memcpy(c + 0x138, g_84ea1c80 + 8, 0x30);
    hr.engine_block(0x20800 | view, pc, c, sizeof c);
}

/* scene_rendering_mode_apply 0x80ea2840's hand-over (EB_RENDERING_MODE, its layout in hrhost/engine_blocks.h; the port
   hr/port/env/rendering_mode runs on it in hr/rendering_mode_port.cpp). The engine calls the apply at a stage's setup
   (display_module_setup, gfx_system_update when [G+0x2e4] != 0xff), not per frame; it returns at its first instructions
   unless b[S+0xe20] has bit 1 (0x80ea2840: ldrb w8, [x0, #0xe20]; tbz w8, #1). One call that runs:
   - at its entry: the regions it reads and writes (rm_region_list), each [addr + off, +size) as the engine has it;
   - the engine's results of the calls the port takes as hooks, in order, at the instruction after each call: the
     parameter finds (blr [[o]+0xe0]) of exposure_env_set 0x803e1734, scene_param_float_set 0x80ea2d14 and
     depth_shadow_words_set 0x803c8704 / 0x803c8768 (w0); L's view count (blr [[L]+0x228]) at 0x803e1788, 0x803c87a4,
     0x803c87ec, 0x80ea2ab0, 0x80ea2b0c (w0); f_80ea2e30's float at cube_far_fade_set 0x80ea2de4 (s[x0]);
   - at the entry of its tail call scene_banc_shadow_setting_apply 0x80839fc0 (b, its only caller): the same regions
     re-read (the main body's outputs), then the block is sent. The tail is not handed over yet (its parameter getters). */
#define RM_BUF_MAX 0x18000
static uint8_t s_rm_buf[RM_BUF_MAX];
static uint32_t s_rm_used, s_rm_ncalls;
static uint64_t s_rm_scene;   /* S while a call is pending, else 0 */
static struct rm_region s_rm_reg[RM_MAX_REGIONS];
static uint32_t s_rm_nreg;
static struct rm_call s_rm_calls[RM_MAX_CALLS];

static void rm_add(uint32_t tag, uint32_t index, uint64_t addr, uint32_t off, uint32_t size) {
    if (!addr || s_rm_nreg >= RM_MAX_REGIONS) return;
    struct rm_region *r = &s_rm_reg[s_rm_nreg++];
    r->tag = tag, r->index = index, r->addr = addr, r->off = off, r->size = size;
}
/* (the regions: the objects the apply's main body reads and writes, found as it finds them) */
static void rm_region_list(uint64_t S) {
    s_rm_nreg = 0;
    const uint64_t L = rq(rq(g_84eb50a8 + 0x58));
    rm_add(RM_SCENE, 0, S, 0, 0x15f8);
    rm_add(RM_L, 0, L, 0, 0x30f8);
    rm_add(RM_GATE_968, 0, rq(S + 0x968), 0, 0xc);
    if (L) {
        rm_add(RM_L_2ED8, 0, rq(L + 0x2ed8), 0, 9);
        rm_add(RM_L_19C0, 0, rq(L + 0x19c0), 0, 0x5cc);
        rm_add(RM_L_1A70, 0, rq(L + 0x1a70), 0, 0x1d4);
        rm_add(RM_SHADOW_PARAMS, 0, rq(L + 0x168), 0, 0x4e1);
        rm_add(RM_CUBE_CULL, 0, rq(L + 0x30f0), 0, 0x18);
        uint32_t n = 0;
        sread(L + 0x130, &n, 4);
        const uint64_t recs = rq(L + 0x138);
        for (uint32_t i = 0; i < n && i < RM_MAX_VIEWS && recs; i++) {
            const uint64_t rec = recs + (uint64_t)i * 0x5548, grp = rq(rec + 0x5f8);
            rm_add(RM_VIEW_RECORD, i, rec, 0x5f8, 8);
            rm_add(RM_VIEW_GROUPS, i, grp, 0x100, 8);
            if (grp) rm_add(RM_VIEW_DEPTH_WORDS, i, rq(grp + 0x100), 0x40, 8);
        }
    }
    rm_add(RM_QUALITY, 0, rq(S + 0xb30), 0, 0xe0);
    const uint64_t c00 = rq(S + 0xc00);
    rm_add(RM_C00, 0, c00, 0, 0x3a8);
    for (uint32_t k = 0; k < 3 && c00; k++) {
        int32_t n = 0;
        sread(c00 + 0x318 + 0x20 * k, &n, 4);
        if (n >= 1) rm_add(RM_C00_ARRAY, k, rq(c00 + 0x320 + 0x20 * k), 0, 4u * (uint32_t)(n < 0x1000 ? n : 0x1000));
    }
    rm_add(RM_C60, 0, rq(S + 0xc60), 0, 0x294);
    const uint64_t bf0 = rq(S + 0xbf0);
    rm_add(RM_BF0, 0, bf0, 0, 0x44);
    if (bf0) rm_add(RM_BF0_INNER, 0, rq(bf0), 0, 0xc);
    rm_add(RM_SKY, 0, rq(S + 0xc98), 0xa48, 0x10);
    rm_add(RM_SKY, 1, rq(S + 0xca0), 0xa48, 0x10);
    const uint64_t cf = rq(S + 0xb10);
    rm_add(RM_CUBE_FAR, 0, cf, 0, 0x30);
    if (cf) rm_add(RM_CUBE_FAR_OWNER, 0, rq(cf + 0x28), 0x150, 8);
    uint32_t items = 0;
    sread(S + 0x988, &items, 4);
    const uint64_t it = rq(S + 0x990);
    for (uint32_t i = 0; i < items && i < RM_MAX_ITEMS && it; i++) rm_add(RM_ITEM, i, it + (uint64_t)i * 0x8d0, 0x190, 0x10);
    rm_add(RM_LOCAL_SHADOW, 0, rq(S + 0xba8), 0, 0xc30);
    rm_add(RM_C28, 0, rq(S + 0xc28), 0, 0x1e9);
    rm_add(RM_B88, 0, rq(S + 0xb88), 0, 0x12);
    const uint64_t co = rq(S + 0xb28);
    rm_add(RM_CASCADE_OWNER, 0, co, 0, 0x20);
    if (co) {
        uint32_t n = 0;
        sread(co + 0x10, &n, 4);
        const uint64_t recs = rq(co + 0x18);
        for (uint32_t i = 0; i < n && i < RM_MAX_CASCADES && recs; i++) rm_add(RM_CASCADE_RECORD, i, recs + (uint64_t)i * 0x7408, 0x7364, 4);
    }
    rm_add(RM_GSYS, 0, g_84e41668, 0xeea0, 4);
}
/* (each region's header and bytes appended; 0 when the buffer is full or a read fails) */
static int rm_append_regions(void) {
    for (uint32_t i = 0; i < s_rm_nreg; i++) {
        const struct rm_region *r = &s_rm_reg[i];
        const uint32_t pad = (r->size + 7u) & ~7u;
        if (s_rm_used + sizeof *r + pad > RM_BUF_MAX) return 0;
        memcpy(s_rm_buf + s_rm_used, r, sizeof *r);
        memset(s_rm_buf + s_rm_used + sizeof *r, 0, pad);
        if (!sread(r->addr + r->off, s_rm_buf + s_rm_used + sizeof *r, r->size)) return 0;
        s_rm_used += (uint32_t)sizeof *r + pad;
    }
    return 1;
}
PATCH_AT(0x80ea2840, word(0x39788008), before, none, mirror_rendering_mode_entry, x0) {
    uint8_t rf = 0;
    sread(x0 + 0xe20, &rf, 1);
    if (!level() || !hr.engine_block || !(rf & 2)) return;
    uint8_t mode = 0xff;
    sread(g_scene_owner + 0x2e5, &mode, 1);
    rm_region_list(x0);
    struct rm_header h = {RM_VERSION, mode, x0, s_rm_nreg, 0};
    memcpy(s_rm_buf, &h, sizeof h);
    s_rm_used = (uint32_t)sizeof h + RM_MAX_CALLS * (uint32_t)sizeof(struct rm_call);
    s_rm_ncalls = 0;
    s_rm_scene = rm_append_regions() ? x0 : 0;
    if (!s_rm_scene) hos_log("model mirror: scene_rendering_mode_apply at present %lld: its regions do not fit or a read failed (%u regions)",
                             (long long)hos_present_count, s_rm_nreg);
}
static void rm_call(uint32_t site, uint32_t value) {
    if (!s_rm_scene) return;
    if (s_rm_ncalls < RM_MAX_CALLS) s_rm_calls[s_rm_ncalls].site = site, s_rm_calls[s_rm_ncalls].value = value;
    s_rm_ncalls++;
}
PATCH_AT(0x803e1738, word(0x3100041f), before, none, mirror_rm_find_exposure, w0) { rm_call(RM_SITE_FIND_EXPOSURE, w0); }
PATCH_AT(0x80ea2d18, word(0x3100041f), before, none, mirror_rm_find_float, w0) { rm_call(RM_SITE_FIND_FLOAT, w0); }
PATCH_AT(0x803c8708, word(0x3100041f), before, none, mirror_rm_find_depth_off, w0) { rm_call(RM_SITE_FIND_DEPTH_OFF, w0); }
PATCH_AT(0x803c876c, word(0x3100041f), before, none, mirror_rm_find_depth_scale, w0) { rm_call(RM_SITE_FIND_DEPTH_SCALE, w0); }
PATCH_AT(0x803e178c, word(0x7100041f), before, none, mirror_rm_views_exposure, w0) { rm_call(RM_SITE_VIEWS_EXPOSURE, w0); }
PATCH_AT(0x803c87a8, word(0x7100041f), before, none, mirror_rm_views_depth, w0) { rm_call(RM_SITE_VIEWS_DEPTH, w0); }
PATCH_AT(0x803c87f0, word(0xeb20c29f), before, none, mirror_rm_views_depth_loop, w0) { rm_call(RM_SITE_VIEWS_DEPTH_LOOP, w0); }
PATCH_AT(0x80ea2ab4, word(0x7100041f), before, none, mirror_rm_views_apply, w0) { rm_call(RM_SITE_VIEWS_APPLY, w0); }
PATCH_AT(0x80ea2b10, word(0xeb20c2df), before, none, mirror_rm_views_apply_loop, w0) { rm_call(RM_SITE_VIEWS_APPLY_LOOP, w0); }
PATCH_AT(0x80ea2de8, word(0xbd400000), before, none, mirror_rm_cube_far_param, x0) {
    uint32_t v = 0;
    if (s_rm_scene) sread(x0, &v, 4);
    rm_call(RM_SITE_CUBE_FAR_PARAM, v);
}
PATCH_AT(0x80839fc0, word(0xd503237f), before, none, mirror_rendering_mode_tail, x0) {
    if (!s_rm_scene || x0 != s_rm_scene) return;
    s_rm_scene = 0;
    struct rm_header h;
    memcpy(&h, s_rm_buf, sizeof h);
    h.calls = s_rm_ncalls;
    memcpy(s_rm_buf, &h, sizeof h);
    memcpy(s_rm_buf + sizeof h, s_rm_calls, sizeof s_rm_calls);
    if (s_rm_ncalls > RM_MAX_CALLS || !rm_append_regions()) {
        hos_log("model mirror: scene_rendering_mode_apply at present %lld: %u calls (max %u) or the outputs do not fit; not sent",
                (long long)hos_present_count, s_rm_ncalls, (unsigned)RM_MAX_CALLS);
        return;
    }
    hr.engine_block(EB_RENDERING_MODE, hos_present_count, s_rm_buf, s_rm_used);
    hos_log("model mirror: scene_rendering_mode_apply at present %lld: mode %u, %u regions, %u calls, %u bytes sent", (long long)hos_present_count,
            h.mode, h.regions, h.calls, s_rm_used);
}

/* (sun_shadow_view_update 0x80731040's entry: x0 the shadow module A, x1 the view element V. Engine block EB_SHADOW_VIEW_UPDATE | view,
   once per present (hr/shadow_port.cpp's layout): A's words the update reads (h[+0x234], w[+0x278], [+0x358] != 0,
   b[+0x370..+0x372], w[+0x360], w[+0x364], f[+0x374], [+0x378] / [+0x380] / [+0x228] != 0, w[+0xef8], +0x430 0x30,
   +0x4d0 0x40, the clip entries [+0xf00] 8 x 0x14); at +0x130 the config's ([A+8]: b +0x4e0 +0x600 +0xa40 +0x19f8, w
   +0x1a58, the 4 clip planes +0x1a98 + 0x28k (0x10 each), f +0x1b38, b +0x1b98 +0x1bd8, f +0x1e58 +0x1e78, f +0x1db8 +
   0x20k, f +0x1e38); at +0x1a0 b[V+8], O = [V+0x5f0] != 0, [O+0x78] != 0, [O+0x1f0] != 0, h[O+0x8a], b[O+0x8e9],
   [O+0x80] != 0, [[O+0x1f0]+0x160] != 0; +0x1b0 [O+0x78] + 8 (0x30), +0x1e0 [O+0x1f0] + 0x10 (0x30), +0x210
   &g_84ea1c80 + 8 (0x30); +0x240 w[F+0x270] (F the view's); +0x248 A+0x288 / +0x28c / +0x298 / +0x29c, +0x258 the cascade
   camera's vtable [[A+0x290]] and its +0x20 function (guest code addresses), +0x268 [g_84ca23c0]) */
static volatile long long s_vu_present[4] = {-1, -1, -1, -1};
PATCH_AT(0x80731040, word(0xd503237f), before, none, mirror_shadow_view_update, x0, x1) {
    if (!level() || !hr.engine_block || !x0 || !x1) return;
    uint8_t vb = 0;
    if (!sread(x1 + 8, &vb, 1) || vb >= 4) return;
    const long long pc = hos_present_count;
    long long old = s_vu_present[vb];
    if (old == pc || !__atomic_compare_exchange_n(&s_vu_present[vb], &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    static uint8_t c[0x270];
    memset(c, 0, sizeof c);
    const uint64_t A = x0;
    sread(A + 0x234, c + 0x00, 2), sread(A + 0x278, c + 0x04, 4);
    c[0x08] = rq(A + 0x358) != 0;
    sread(A + 0x370, c + 0x09, 3), sread(A + 0x360, c + 0x0c, 4), sread(A + 0x364, c + 0x10, 4), sread(A + 0x374, c + 0x14, 4);
    c[0x18] = rq(A + 0x378) != 0, c[0x19] = rq(A + 0x380) != 0, c[0x1a] = rq(A + 0x228) != 0;
    int32_t ne = 0;
    sread(A + 0xef8, &ne, 4), memcpy(c + 0x1c, &ne, 4);
    sread(A + 0x430, c + 0x20, 0x30), sread(A + 0x4d0, c + 0x50, 0x40);
    const uint64_t E = rq(A + 0xf00);
    if (E && ne > 0) sread(E, c + 0x90, 0x14ull * (ne < 8 ? ne : 8));
    const uint64_t cfg = rq(A + 8);
    if (!cfg) return;
    sread(cfg + 0x4e0, c + 0x130, 1), sread(cfg + 0x600, c + 0x131, 1), sread(cfg + 0xa40, c + 0x132, 1), sread(cfg + 0x19f8, c + 0x133, 1);
    sread(cfg + 0x1a58, c + 0x134, 4);
    for (int k = 0; k < 4; k++) sread(cfg + 0x1a98 + 0x28ull * k, c + 0x138 + 0x10 * k, 0x10);
    sread(cfg + 0x1b38, c + 0x178, 4), sread(cfg + 0x1b98, c + 0x17c, 1), sread(cfg + 0x1bd8, c + 0x17d, 1);
    sread(cfg + 0x1e58, c + 0x180, 4), sread(cfg + 0x1e78, c + 0x184, 4);
    for (int k = 0; k < 4; k++) sread(cfg + 0x1db8 + 0x20ull * k, c + 0x188 + 4 * k, 4);
    sread(cfg + 0x1e38, c + 0x198, 4);
    c[0x1a0] = vb;
    const uint64_t O = rq(x1 + 0x5f0);
    if (O) {
        c[0x1a1] = 1;
        const uint64_t t = rq(O + 0x78), a = rq(O + 0x1f0);
        c[0x1a2] = t != 0, c[0x1a3] = a != 0;
        sread(O + 0x8a, c + 0x1a4, 2), sread(O + 0x8e9, c + 0x1a6, 1);
        c[0x1a7] = rq(O + 0x80) != 0;
        if (a) c[0x1a8] = rq(a + 0x160) != 0;
        if (t) sread(t + 8, c + 0x1b0, 0x30);
        if (a) sread(a + 0x10, c + 0x1e0, 0x30);
    }
    memcpy(c + 0x210, g_84ea1c80 + 8, 0x30);
    {
        uint32_t ns = 0;
        sread(A + 0x278, &ns, 4);
        const uint64_t F = rq(A + 0x280) + 0x15d0ull * (vb < ns ? vb : 0);
        sread(F + 0x270, c + 0x240, 4);
    }
    sread(A + 0x288, c + 0x248, 8), sread(A + 0x298, c + 0x250, 8);
    const uint64_t C0 = rq(A + 0x290);
    if (C0) {
        const uint64_t vt = rq(C0);
        const uint64_t g[2] = {guest_of(vt), vt ? guest_of(hos_code_ptr_as_guest(rq(vt + 0x20))) : 0};
        memcpy(c + 0x258, g, 16);
    }
    {
        const uint64_t a = (uint64_t)g_83f0e464;
        memcpy(c + 0x268, &a, 8);
    }
    hr.engine_block(EB_SHADOW_VIEW_UPDATE | (uint32_t)vb, pc, c, sizeof c);
}

/* (sun_shadow_view_update 0x80731314, after the light's vfunc +0x88 (L = x24, x19 the view element): engine block
   EB_SHADOW_LIGHT | view, once per present: w[L+0x1d8], then [L+0x1e0]'s directions (12 bytes each, up to 8)) */
static volatile long long s_light_present[4] = {-1, -1, -1, -1};
PATCH_AT(0x80731314, word(0xb941db09), before, none, mirror_shadow_light, x24, x19) {
    if (!level() || !hr.engine_block || !x24) return;
    uint8_t vb = 0;
    if (!sread(x19 + 8, &vb, 1) || vb >= 4) return;
    const long long pc = hos_present_count;
    long long old = s_light_present[vb];
    if (old == pc || !__atomic_compare_exchange_n(&s_light_present[vb], &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    static uint8_t c[4 + 8 * 12];
    memset(c, 0, sizeof c);
    uint32_t n = 0;
    if (!sread(x24 + 0x1d8, &n, 4)) return;
    memcpy(c, &n, 4);
    const uint64_t d = rq(x24 + 0x1e0);
    if (d && n) sread(d, c + 4, 12ull * (n < 8 ? n : 8));
    hr.engine_block(EB_SHADOW_LIGHT | (uint32_t)vb, pc, c, sizeof c);
}

/* (view_slots_shadow_bind 0x803594d0's entry: x0 A, x1 the view element E (b[+8] the view, +0x10 / +0x18 its views).
   Engine block EB_SHADOW_BIND | view, once per present (hr/shadow_port.cpp reads it):
   +0x000 F's w[+0x250], f[+0x2d0], f[+0x2f0], w[+0x310], w[+0x388], w[+0x408], w[+0x428] (F the view's), +0x01c the
   depth mode [[g_84ca5858]]; +0x020 A+0x288 / +0x28c, +0x028 A+0x298 / +0x29c; +0x030 E (guest); +0x038 [g_84ca23c0];
   +0x040 the bias table [g_84ca7930] (0x40); +0x080 the 22 GOT words sead_persp_proj_inline_b compares P's virtuals
   with (their contents as guest code addresses, frustum.h FrustumSetConstants' order); +0x130 per cascade k < 4 (k <
   F+0x250): u32 the projection slot j (the bind's index), +0x140 + 0x160 k: that slot's 0xf8 bytes, then its vtable's
   13 words (+0x00..+0x60) as guest code addresses; +0x6c0 + 8 k: the camera slot i's vtable +0x20 (guest);
   +0x700: each record's (up to 8) 0x628 bytes as the bind finds them (the cull's caster boxes R+0x358.. in them)) */
enum { kBdRecs = 8, kBdHead = 0x700 };
static const uint32_t kBdGot[22] = {0x84cb4cc8, 0x84cb4cd0, 0x84cb4cd8, 0x84cb4c78, 0x84cb4c88, 0x84cb4cb8, 0x84cb4c90,
                                    0x84cb4c80, 0x84cb4cc0, 0x84cb4c50, 0x84cb4c58, 0x84ca9d00, 0x84cb4c98, 0x84cb4c60,
                                    0x84ca9d08, 0x84cb4ca0, 0x84cb4c68, 0x84ca9d18, 0x84cb4ca8, 0x84cb4c70, 0x84ca9d10,
                                    0x84cb4cb0};
static volatile long long s_bind_present[4] = {-1, -1, -1, -1};
PATCH_AT(0x803594d0, word(0xd503237f), before, none, mirror_shadow_bind, x0, x1) {
    if (!level() || !hr.engine_block || !x0 || !x1) return;
    uint8_t vb = 0;
    if (!sread(x1 + 8, &vb, 1) || vb >= 4) return;
    const long long pc = hos_present_count;
    long long old = s_bind_present[vb];
    if (old == pc || !__atomic_compare_exchange_n(&s_bind_present[vb], &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    static uint8_t c[kBdHead + kBdRecs * 0x628];
    memset(c, 0, sizeof c);
    uint32_t ns = 0, nrec = 0;
    int32_t ncas = 0;
    sread(x0 + 0x278, &ns, 4);
    const uint64_t F = rq(x0 + 0x280) + 0x15d0ull * (vb < ns ? vb : 0);
    sread(F + 0x250, c + 0x00, 4), sread(F + 0x2d0, c + 0x04, 4), sread(F + 0x2f0, c + 0x08, 4), sread(F + 0x310, c + 0x0c, 4);
    sread(F + 0x388, c + 0x10, 4), sread(F + 0x408, c + 0x14, 4), sread(F + 0x428, c + 0x18, 4);
    memcpy(c + 0x1c, &g_84e9f6c0, 4);
    sread(x0 + 0x288, c + 0x20, 8), sread(x0 + 0x298, c + 0x28, 8);
    const uint64_t E = guest_of(x1);
    memcpy(c + 0x30, &E, 8);
    {
        const uint64_t u = (uint64_t)g_83f0e464;
        memcpy(c + 0x38, &u, 8);
        memcpy(c + 0x40, g_83f1ba58, 0x40);
    }
    for (int i = 0; i < 22; i++) {
        const uint64_t g = guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(kBdGot[i]))));
        memcpy(c + 0x80 + 8 * i, &g, 8);
    }
    memcpy(&ncas, c + 0x00, 4);
    int32_t cstride = 0, pstride = 0;
    uint32_t ccount = 0, pcount = 0;
    memcpy(&cstride, c + 0x20, 4), memcpy(&ccount, c + 0x24, 4), memcpy(&pstride, c + 0x28, 4), memcpy(&pcount, c + 0x2c, 4);
    const uint64_t cams = rq(x0 + 0x290), projs = rq(x0 + 0x2a0);
    for (uint32_t k = 0; ncas > 0 && k < (uint32_t)ncas && k < 4; k++) {
        /* (the bind's indices: k < count and stride > view (unsigned) ? view + (int32)(stride · k) : 0) */
        const int64_t i = k < ccount && (uint32_t)cstride > vb ? vb + (int64_t)(int32_t)((uint32_t)cstride * k) : 0;
        const int64_t j = k < pcount && (uint32_t)pstride > vb ? vb + (int64_t)(int32_t)((uint32_t)pstride * k) : 0;
        const uint32_t ju = (uint32_t)j;
        memcpy(c + 0x130 + 4 * k, &ju, 4);
        if (projs) {
            const uint64_t P = projs + 0xf8ull * (uint64_t)j;
            uint8_t *s = c + 0x140 + 0x160 * k;
            sread(P, s, 0xf8);
            const uint64_t vt = rq(P);
            for (int w = 0; vt && w < 13; w++) {
                const uint64_t g = guest_of(hos_code_ptr_as_guest(rq(vt + 8ull * w)));
                memcpy(s + 0xf8 + 8 * w, &g, 8);
            }
        }
        if (cams) {
            const uint64_t vt = rq(cams + 0x68ull * (uint64_t)i);
            const uint64_t g = vt ? guest_of(hos_code_ptr_as_guest(rq(vt + 0x20))) : 0;
            memcpy(c + 0x6c0 + 8 * k, &g, 8);
        }
    }
    memcpy(&nrec, c + 0x10, 4);
    const uint64_t R0 = rq(F + 0x390);
    for (uint32_t k = 0; R0 && k < nrec && k < kBdRecs; k++) sread(R0 + 0x628ull * k, c + kBdHead + 0x628 * k, 0x628);
    hr.engine_block(EB_SHADOW_BIND | (uint32_t)vb, pc, c, sizeof c);
}

/* (ubo_shadow_cascade_write 0x80425950's entry: x0 A, x1 the view element (b[+8] the view, [+0x18] view 0). Engine block
   EB_SHADOW_WORDS | view, once per present: view 0's inverse view [[x1+0x18]+0x30] (0x30), then [g_84caa408]'s 16 bytes, then the 4x4 at g_84d65840 (the matrices past the cascades; 0x40)) */
static volatile long long s_words_present[4] = {-1, -1, -1, -1};
PATCH_AT(0x80425950, word(0xd503237f), before, none, mirror_shadow_words, x0, x1) {
    if (!level() || !hr.engine_block || !x0 || !x1) return;
    uint8_t vb = 0;
    if (!sread(x1 + 8, &vb, 1) || vb >= 4) return;
    const long long pc = hos_present_count;
    long long old = s_words_present[vb];
    if (old == pc || !__atomic_compare_exchange_n(&s_words_present[vb], &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    static uint8_t c[0x80];
    memset(c, 0, sizeof c);
    memcpy(c + 0x40, g_84d65840, 0x40);
    const uint64_t v0 = rq(x1 + 0x18);
    if (!v0 || !sread(v0 + 0x30, c, 0x30)) return;
    memcpy(c + 0x30, g_83f28e30, 0x10);
    hr.engine_block(EB_SHADOW_WORDS | (uint32_t)vb, pc, c, sizeof c);
}

/* (the cascade mask's inputs at 0x800a045c, the cascade path's gates: x24 the shape item, x2 the model's per-view record
   R (sp+0x188), w9 the variant byte e+5 (0x800a0448), w21 = e+5 & [sp+0xc0], [sp+0x128] the view. The path runs when
   R+0x1b bit 4 (0x800a045c) and w21 bit 5 (0x800a0460); then T = [sp+0x60] & e+5 (0x800a046c), [sp+0x60] being
   ((R+0x10 >> 5) & 0xf, or 0 without R+0x1b bit 6) as 0x800a02a4..0x800a0304 build it. Per shape item and view: the
   model [x24+8], h[x24+0x18], the view, b[R+0x1b], w[R+0x10], e+5, T (0 when a gate fails), byte 18 bit 0 the gates
   passed, and the shape entry's sphere
   [[model+0x100] + h[x24+0x18]·0x70 + 0x38] (x, y, z at +0, r at +0x10; 0x800a0520..0x800a0548). Collected per
   present (two buffers by present parity) and handed over when the next present starts, as engine block 0x20400 |
   view of the present they belong to (40 bytes a record)) */
/* (the model's per-view record VR = sp+0x188 at cull_cpu_shapes 0x800a0058, before the per-view decision: x19 the model,
   x13 its view entry [[model+0x38]] + h[[VR]]·0x78 (0x800a0054). 0x800a005c: b[x13+0x74] bit 0 skips the cascade
   part (to 0x800a0200); 0x800a0060..0x800a0068: VR+0x1b bits 3 / 4 likewise; else x[VR+0x10], w[VR+0x18] against the
   entry (0x800a006c..). Per model and present, every model that gets here: the model, the view h[[sp+0x120]], b[VR+0x1b],
   b[x13+0x74], x[VR+0x10], w[VR+0x18], h[model+0x10]. Handed over when the next present starts, engine block 0x20900
   (32 bytes a record)) */
/* (a per-present record stream: records of the present hos_present_count says, two buffers by present parity, handed
   over as engine block `bank` when the next present's first record comes) */
struct pstream { uint8_t *buf[2]; uint32_t rec, max, bank; volatile uint32_t n[2]; volatile long long present; };
static uint8_t *ps_slot(struct pstream *s) {
    const long long pc = hos_present_count;
    long long old = s->present;
    if (old != pc && __atomic_compare_exchange_n(&s->present, &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED) && old >= 0) {
        const int ob = (int)(old & 1);
        const uint32_t n = s->n[ob] < s->max ? s->n[ob] : s->max;
        if (n) hr.engine_block(s->bank, old, s->buf[ob], n * s->rec);
        if (old == dump_present())
            hos_log("model mirror: stream %#x of present %lld: %u records at its rotation (the fence sent the count then)", s->bank, old, n);
        s->n[ob] = 0;
    }
    const uint32_t j = __atomic_fetch_add(&s->n[pc & 1], 1, __ATOMIC_RELAXED);
    if (j >= s->max) return 0;
    uint8_t *r = s->buf[pc & 1] + (size_t)j * s->rec;
    memset(r, 0, s->rec);
    return r;
}
/* (the view loop's index inputs, engine block 0x21500, 24 bytes a call of cull_cpu_shapes: at 0x8009bd3c x19 the model,
   w6 F (the cull flags & the model's), x28 the views: the model, w F, w[[model+0x38]+0x2c] (bit 5: the first view
   selects the cascade index, 0x8009bd6c), b[x28+2] (the first view's flags, bit 0 the cascade index bit, 0x8009bd70),
   b [model+0x48] != 0 (the instance set, 0x8009bd5c). cull_cpu_shapes_views_index's inputs; hr computes the index) */
static uint8_t s_vl_buf[2][8192 * 24];
static struct pstream s_vl = {{s_vl_buf[0], s_vl_buf[1]}, 24, 8192, 0x21500, {0, 0}, -1};
/* (the per-instance cull inputs of an instanced model, engine block 0x21300, 48 bytes an instance, read at 0x8009bd3c
   after update_instance_set (0x8009bc6c) wrote the spheres: the instance set X = [model+0x48], its instances
   [[X+0x10] + 8i], i < h[X+0x22] (as the snapshot reads them). Per instance: the record I, the model, the world sphere
   [I+0x28] (x, y, z, r), w[I+0x6c] (the LOD nibbles), w[I+0x70] (the view mask), w[I+0x80], h[I+0x86] (the flags: bit 0
   drawn, bit 6 the view records valid), h[I+0x84]. Inputs of cull_instances_view and cull_cascade_mask_instance) */
static uint8_t s_in_buf[2][16384 * 48];
static struct pstream s_in = {{s_in_buf[0], s_in_buf[1]}, 48, 16384, 0x21300, {0, 0}, -1};
static uint64_t s_in_ptr[4096];
static void ccs_instances(uint64_t model, uint64_t X) {
    uint8_t XB[0x28];
    if (!sread(X, XB, sizeof XB)) return;
    const uint64_t arr = fq(XB, 0x10);
    uint32_t ns = fh(XB, 0x22);
    if (ns > 4096) ns = 4096;
    if (!arr || !ns) return;
    static os_mutex lock;
    static uint64_t seen[1024];
    static long long seen_at = -1;
    os_mutex_lock(&lock);
    /* (once per model per present: cull_cpu_shapes runs for a model once per pass list) */
    if (seen_at != hos_present_count) memset(seen, 0, sizeof seen), seen_at = hos_present_count;
    uint32_t h = (uint32_t)(model >> 4) & 1023;
    while (seen[h] && seen[h] != model) h = (h + 1) & 1023;
    if (seen[h] == model) { os_mutex_unlock(&lock); return; }
    seen[h] = model;
    if (!sread(arr, s_in_ptr, 8ull * ns)) ns = 0;
    for (uint32_t j = 0; j < ns; j++) {
        uint8_t I[0x88];
        if (!s_in_ptr[j] || !sread(s_in_ptr[j], I, sizeof I)) continue;
        uint8_t *r = ps_slot(&s_in);
        if (!r) break;
        memcpy(r, &s_in_ptr[j], 8), memcpy(r + 8, &model, 8);
        const uint64_t sp = fq(I, 0x28);
        if (sp) sread(sp, r + 16, 16);
        memcpy(r + 32, I + 0x6c, 8), memcpy(r + 40, I + 0x80, 4), memcpy(r + 44, I + 0x86, 2), memcpy(r + 46, I + 0x84, 2);
    }
    os_mutex_unlock(&lock);
}
PATCH_AT(0x8009bd3c, word(0x53030cc9), before, none, mirror_ccs_view_index, x19, w6, x28) {
    if (!level() || !hr.engine_block) return;
    uint8_t *r = ps_slot(&s_vl);
    if (!r) return;
    const uint64_t pb = rq(x19 + 0x38);
    memcpy(r, &x19, 8), memcpy(r + 8, &w6, 4);
    if (pb) sread(pb + 0x2c, r + 12, 4);
    if (x28) sread(x28 + 2, r + 16, 1);
    const uint64_t X = rq(x19 + 0x48);
    r[17] = X != 0;
    if (X) ccs_instances(x19, X);
}
/* (the instanced drawer's index inputs, engine block 0x21400, 40 bytes a call of draw_occlusion_gated_b 0x800955a0
   (render_job_record's item_draw_self): at 0x800955c4 x0 the shape item SI, x1 the draw context, w3 the draw flags. SI,
   the model [SI+8], h shape [SI+0x18], b pass byte [ctx+0x39], b camera [ctx+0x63], w3, w path flags [SI+0x54]
   (0x800955e8, and-ed with w3 at 0x80095618), w ctx flags [ctx+0x5c] (bits 6, 8, 16..18), b [[ctx+0x18]+0xa] (the pass's
   queue flags, bit 0 at 0x8009561c), b [[[SI+0x68]+0x638]+0x58] (LOD 0's list, bit 0 valid, 0x800955d8..0x800955e4).
   The 9 index bits (occlusion_gated_draw_types.h DrawerIndex) are hr's to compute) */
static uint8_t s_dr_buf[2][8192 * 40];
static struct pstream s_dr = {{s_dr_buf[0], s_dr_buf[1]}, 40, 8192, 0x21400, {0, 0}, -1};
PATCH_AT(0x800955c4, word(0xf9400c28), before, none, mirror_drawer_index, x0, x1, w3) {
    if (!level() || !hr.engine_block || !x0 || !x1) return;
    uint8_t *r = ps_slot(&s_dr);
    if (!r) return;
    const uint64_t model = rq(x0 + 8), q = rq(x1 + 0x18), l = rq(x0 + 0x68), l0 = l ? rq(l + 0x638) : 0;
    memcpy(r, &x0, 8), memcpy(r + 8, &model, 8);
    sread(x0 + 0x18, r + 16, 2), sread(x1 + 0x39, r + 18, 1), sread(x1 + 0x63, r + 19, 1);
    memcpy(r + 20, &w3, 4), sread(x0 + 0x54, r + 24, 4), sread(x1 + 0x5c, r + 28, 4);
    if (q) sread(q + 0xa, r + 32, 1);
    if (l0) sread(l0 + 0x58, r + 33, 1);
}
enum { kVrRec = 32, kVrMax = 8192 };
enum { kE5Rec = 24, kE5Max = 32768 };
static uint8_t s_e5_buf[2][kE5Max * kE5Rec];
static volatile uint32_t s_e5_n[2];
static uint8_t s_vr_buf[2][kVrMax * kVrRec];
static volatile uint32_t s_vr_n[2];
static volatile long long s_vr_present = -1;
PATCH_AT(0x800a0058, word(0x3941d1a8), before, none, mirror_ccs_view_record, x19, x2, x13, sp) {
    if (!level() || !hr.engine_block) return;
    const long long pc = hos_present_count;
    long long old = s_vr_present;
    if (old != pc && __atomic_compare_exchange_n(&s_vr_present, &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED) && old >= 0) {
        const int ob = (int)(old & 1);
        const uint32_t n = s_vr_n[ob] < kVrMax ? s_vr_n[ob] : kVrMax;
        if (n) hr.engine_block(0x20900, old, s_vr_buf[ob], n * kVrRec);
        s_vr_n[ob] = 0;
        const uint32_t ne = s_e5_n[ob] < kE5Max ? s_e5_n[ob] : kE5Max;
        if (ne) hr.engine_block(0x20c00, old, s_e5_buf[ob], ne * kE5Rec);
        s_e5_n[ob] = 0;
    }
    const uint32_t j = __atomic_fetch_add(&s_vr_n[pc & 1], 1, __ATOMIC_RELAXED);
    if (j >= kVrMax) return;
    uint8_t* r = s_vr_buf[pc & 1] + j * kVrRec;
    memset(r, 0, kVrRec);
    memcpy(r, &x19, 8);
    /* (the view: h[[sp+0x120]], the view entry's index, which 0x800a0224 stores to [sp+0x128] later in this iteration:
       [sp+0x128] here is the previous entry's; 0x800a0048 indexes the shape entries with it) */
    uint16_t view = 0;
    const uint64_t ve = rq(sp + 0x120);
    if (ve) sread(ve, &view, 2);
    r[8] = (uint8_t)view;
    sread(x2 + 0x1b, r + 9, 1), sread(x13 + 0x74, r + 10, 1);
    sread(x2 + 0x10, r + 16, 8), sread(x2 + 0x18, r + 24, 4), sread(x19 + 0x10, r + 28, 2);
    /* the per-shape variant bytes e+5 of every shape item, as 0x800a0448 reads them: items [[x19+0x158] + 8k],
       k < h[x19+0xf4] (the default vfuncs +0x1e8 / +0x1f0, docs/graphics/injection.md), E = [x19+0x38],
       e = [E+0x10] + 12·(b[E+0x20]·h[item+0x1a] + view) (0x800a03c0..0x800a03d4); 24-byte records in block 0x20c00:
       the model, h shape h[item+0x18], b view, b e+5, b e+4 (the variant flags, 0x800a0408), b 0, h[item+0x1e] (the
       item's flags: bits 4..7 the LOD limit, 0x800a0710), w[e+8] (the camera mask, 0x800a0430), w 0. The shape loop's
       inputs (cull_cpu_shapes.cpp 0x800a033c..), engine-computed by the material setup; hr runs the tests itself */
    const uint64_t E = rq(x19 + 0x38), items = rq(x19 + 0x158), eb = E ? rq(E + 0x10) : 0;
    uint16_t ni = 0;
    uint8_t stride = 0;
    if ((view & 0xff) != 0) return;   /* (view 0 only: the host reads view 0) */
    if (!E || !items || !eb || !sread(x19 + 0xf4, &ni, 2) || !sread(E + 0x20, &stride, 1)) return;
    uint64_t ip[32];
    if (ni > 256) ni = 256;
    for (uint32_t k = 0; k < ni; k++) {
        if (k % 32 == 0 && !sread(items + 8ull * k, ip, 8ull * (ni - k < 32 ? ni - k : 32))) return;
        const uint64_t item = ip[k % 32];
        uint16_t sh[4];
        uint8_t ev[8];
        if (!item || !sread(item + 0x18, sh, 8)) continue;
        if (!sread(eb + 12ull * ((uint32_t)stride * sh[1] + (uint32_t)(view & 0xff)) + 4, ev, 8)) continue;
        const uint32_t q = __atomic_fetch_add(&s_e5_n[pc & 1], 1, __ATOMIC_RELAXED);
        if (q >= kE5Max) return;
        uint8_t* o = s_e5_buf[pc & 1] + q * kE5Rec;
        memset(o, 0, kE5Rec);
        memcpy(o, &x19, 8), memcpy(o + 8, &sh[0], 2), o[10] = (uint8_t)view, o[11] = ev[1], o[12] = ev[0];
        memcpy(o + 14, &sh[3], 2), memcpy(o + 16, ev + 4, 4);
    }
}
enum { kCmRec = 40, kCmMax = 8192 };
static uint8_t s_cm_buf[2][kCmMax * kCmRec];
static volatile uint32_t s_cm_n[2];
static volatile long long s_cm_present = -1;
/* (present p's records, split by view: at the next present's first call, and at the compared present's fence) */
static void cm_send(long long p) {
    const int ob = (int)(p & 1);
    const uint32_t n = s_cm_n[ob] < kCmMax ? s_cm_n[ob] : kCmMax;
    static uint8_t out[kCmMax * kCmRec];
    for (uint32_t v = 0; v < 4; v++) {
        uint32_t m = 0;
        for (uint32_t i = 0; i < n; i++)
            if (s_cm_buf[ob][i * kCmRec + 10] == v) memcpy(out + m * kCmRec, s_cm_buf[ob] + i * kCmRec, kCmRec), m++;
        if (m) hr.engine_block(0x20400 | v, p, out, m * kCmRec);
    }
}
PATCH_AT(0x800a045c, word(0x36201228), before, none, mirror_cascade_mask, x24, x2, w21, w9, sp) {
    if (!level() || !hr.engine_block) return;
    const long long pc = hos_present_count;
    long long old = s_cm_present;
    if (old != pc && __atomic_compare_exchange_n(&s_cm_present, &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED) && old >= 0) {
        /* (the previous present's records, split by view) */
        cm_send(old);
        s_cm_n[old & 1] = 0;
    }
    uint64_t view = 0;
    if (!sread(sp + 0x128, &view, 8)) return;
    const uint32_t i = __atomic_fetch_add(&s_cm_n[pc & 1], 1, __ATOMIC_RELAXED);
    if (i >= kCmMax) return;
    uint8_t* r = s_cm_buf[pc & 1] + i * kCmRec;
    memset(r, 0, kCmRec);
    const uint64_t model = rq(x24 + 8);
    uint16_t idx = 0;
    sread(x24 + 0x18, &idx, 2);
    memcpy(r, &model, 8), memcpy(r + 8, &idx, 2);
    r[10] = (uint8_t)view;
    sread(x2 + 0x1b, r + 11, 1);
    sread(x2 + 0x10, r + 12, 4);
    uint32_t m60 = 0;
    sread(sp + 0x60, &m60, 4);
    const int pass = (r[11] & 0x10) && (w21 & 0x20);
    r[16] = (uint8_t)w9, r[17] = pass ? (uint8_t)(m60 & w9) : 0, r[18] = (uint8_t)pass;
    const uint64_t e = rq(rq(model + 0x100) + 0x70ull * idx + 0x38);
    if (e) sread(e, r + 20, 12), sread(e + 0x10, r + 32, 4);
}

/* ---- render_job_record's record loop (0x80085d48, the store of the draw flags w21 to [sp+0xa4]; P = x27, b[ctx+0x63] =
   [sp+0x16b], x24 the pass key): the job's draw flags and its camera record's cull volume [P+0x18] + 0x480·k + 0x2f0
   (0xe8 bytes, engine-computed: hr/submesh_runs.h PassCull). Handed over once per (k, w21) and present as engine block
   0x40000000 | pass byte << 16 | k << 8 | (w21 & 0xff), the draw context's pass byte b[sp+0x141]: the volume, then x24
   and P (8 bytes each), then the context's view slot, pass byte and view index (a word each) and its pass word; at the
   compared present then the draw context's 0x178 bytes as the context setup left them (s_rjr_ctx) */
static volatile long long s_rjr_present = -1;
static volatile uint32_t s_rjr_seen[64];
static _Thread_local uint64_t s_rjr_P;   /* (P = x27 at the job mask's read of sb[P+0xb] 0x80085bc4; x27 is reused before 0x80085d48) */
/* (the draw context ctx = sp+0x108 as the context setup 0x80085560..0x80085ba8 leaves it (render/job_record_types.h
   DrawContext is its result): its 0x178 bytes (ctx+0..+0x177, to the scratch size +0x170) at 0x80085bc4 (nothing stores
   into ctx between 0x80085bac and here), at the compared present only; appended to the job's block below) */
static _Thread_local uint8_t s_rjr_ctx[0x178];
static _Thread_local int s_rjr_ctx_ok;
/* (the context setup's inputs (hr/port/render/job_context.h job_context_setup), at the compared present, appended after
   the context: K = [sp+0xc8] 0xb0, P 0x5d0, the view P.views + 0x480 i (i = w K+8 when below w P+0x10, else 0) 0x480,
   P+0x450's entry e (index w K+0x14 when below w P+0x448, else 0; zeros when w K+0x14 is -1 or no table) 0x18 and its
   item [[e+8] + 8 (b e+0x10 when below w e, else 0)] 8; the view index i a word, then the job's draw flags w21 (stored
   by mirror_rjr_cull)) */
enum { kRjrIn = 0xb0 + 0x5d0 + 0x480 + 0x18 + 8 + 8 };
static _Thread_local uint8_t s_rjr_in[kRjrIn];
static _Thread_local int s_rjr_in_ok;
PATCH_AT(0x80085bc4, word(0x39c02f6a), before, none, mirror_rjr_p, x27, sp) {
    s_rjr_P = x27;
    s_rjr_ctx_ok = level() && hos_present_count == dump_present() && sread(sp + 0x108, s_rjr_ctx, sizeof s_rjr_ctx);
    s_rjr_in_ok = 0;
    if (!s_rjr_ctx_ok) return;
    memset(s_rjr_in, 0, sizeof s_rjr_in);
    const uint64_t K = rq(sp + 0xc8);
    uint8_t *o = s_rjr_in;
    if (!K || !sread(K, o, 0xb0) || !sread(x27, o + 0xb0, 0x5d0)) return;
    uint32_t kv = 0, nv = 0, nt = 0;
    int32_t ti = -1;
    sread(K + 8, &kv, 4), sread(x27 + 0x10, &nv, 4), sread(K + 0x14, &ti, 4), sread(x27 + 0x448, &nt, 4);
    const uint32_t vi = kv < nv ? kv : 0;
    const uint64_t V = rq(x27 + 0x18);
    if (!V || !sread(V + 0x480ull * vi, o + 0xb0 + 0x5d0, 0x480)) return;
    const uint64_t T = rq(x27 + 0x450);
    if (ti != -1 && T) {
        const uint64_t e = T + 0x18ull * ((uint32_t)ti < nt ? (uint32_t)ti : 0);
        uint8_t *eo = o + 0xb0 + 0x5d0 + 0x480;
        if (sread(e, eo, 0x18)) {
            uint32_t ec = 0;
            uint8_t eb = 0;
            memcpy(&ec, eo, 4), eb = eo[0x10];
            const uint64_t it = rq(e + 8);
            if (it) sread(it + 8ull * (eb < ec ? eb : 0), eo + 0x18, 8);
        }
    }
    memcpy(o + kRjrIn - 8, &vi, 4);
    s_rjr_in_ok = 1;
}
PATCH_AT(0x80085d48, word(0xb900a7f5), before, none, mirror_rjr_cull, w21, sp, x24) {
    const uint64_t x27 = s_rjr_P;
    if (!level() || !hr.engine_block) return;
    const long long pc = hos_present_count;
    long long old = s_rjr_present;
    if (old != pc && __atomic_compare_exchange_n(&s_rjr_present, &old, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
        for (int i = 0; i < 64; i++) s_rjr_seen[i] = 0;
    uint8_t k = 0;
    static int dbg;   /* (diagnostic) */
    if (dbg < 6) dbg++, hos_log("model mirror: rjr: P %#llx w21 %#x sp %#llx key %#llx [P+0x18] %#llx", (unsigned long long)x27, w21, (unsigned long long)sp, (unsigned long long)x24, (unsigned long long)rq(x27 + 0x18));
    if (!sread(sp + 0x16b, &k, 1)) return;
    /* (the draw context at sp+0x108: its pass word +0, view slot +0x38, pass byte +0x39 (PassKey::pass_byte, 0x80085654),
       view index +0x63 = k; hr/port/render/job_record_types.h DrawContext. x24 is cleared at 0x80085c24) */
    uint32_t pkey[3] = {0, 0, 0};   /* (view slot, pass byte, view index) */
    uint8_t vs[2] = {0, 0};
    if (!sread(sp + 0x140, vs, 2)) return;
    pkey[0] = vs[0], pkey[1] = vs[1], pkey[2] = k;
    const uint32_t key = 0x40000000u | (pkey[1] & 0xff) << 16 | (uint32_t)k << 8 | (w21 & 0xff);
    for (int i = 0; i < 64; i++) {
        uint32_t cur = s_rjr_seen[i];
        if (cur == key) return;
        if (cur == 0 && __atomic_compare_exchange_n(&s_rjr_seen[i], &cur, key, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) break;
        if (cur == key) return;
        if (i == 63) return;
    }
    uint8_t b[0xe8 + 16];
    if (!sread(rq(x27 + 0x18) + 0x480ull * k + 0x2f0, b, 0xe8)) return;
    memcpy(b + 0xe8, &x24, 8), memcpy(b + 0xf0, &x27, 8);
    uint8_t c[sizeof b + 0x20 + sizeof s_rjr_ctx + kRjrIn];
    memcpy(c, b, sizeof b), memcpy(c + sizeof b, pkey, sizeof pkey);
    uint64_t pf = 0;
    sread(sp + 0x108, &pf, 8);
    memcpy(c + sizeof b + 12, &pf, 8);
    if (s_rjr_ctx_ok) memcpy(c + sizeof b + 0x20, s_rjr_ctx, sizeof s_rjr_ctx);
    if (s_rjr_ctx_ok && s_rjr_in_ok) {
        memcpy(c + sizeof b + 0x20 + sizeof s_rjr_ctx, s_rjr_in, kRjrIn);
        memcpy(c + sizeof b + 0x20 + sizeof s_rjr_ctx + kRjrIn - 4, &w21, 4);   /* (the draw flags w21, all 32 bits) */
    }
    hr.engine_block(key, pc, c, !s_rjr_ctx_ok ? (uint32_t)(sizeof b + 0x20) : s_rjr_in_ok ? (uint32_t)sizeof c : (uint32_t)(sizeof b + 0x20 + sizeof s_rjr_ctx));
}
/* scene_env_procedural_update 0x80494700's hand-over (EB_ENV_UPDATE_IN, its layout in hrhost/engine_blocks.h; hr runs
   libs gsys::UpdateSceneEnv on it in hr/env_port.cpp and BlankScene::environment, and checks the item against block
   6). At the call of phase 0 for the main view (mirror_env_enter): the objects the update follows, as libs' structs
   (libs/include/gsys/gsys_Env.h) lay them out, each from the pointer the update reads (eu_collect; the view index is 0,
   so of each per-view array only record 0); during the call: the results of the calls libs declares (mirror_eu_*);
   at its return (mirror_env_exit): the feeds, and the block is sent with block 6. */
#define EU_BUF_MAX 0x60000
struct eu_span { uint64_t base, lo, hi, end; uint32_t tag; };   /* (absolute addresses) */
static struct eu_span s_eu_span[EU_MAX_REGIONS];
static uint32_t s_eu_nspan;
static int s_eu_overflow;
static uint8_t s_eu_buf[EU_BUF_MAX];
static uint32_t s_eu_used;   /* (the regions appended at the entry, after room for the header and the calls) */
static struct eu_call s_eu_calls[EU_MAX_CALLS];
static uint32_t s_eu_ncalls, s_eu_calls_dropped;
static _Thread_local int s_eu_on;
static _Thread_local uint64_t s_eu_seed, s_eu_ready_obj;
static uint64_t s_eu_model_scene, s_eu_view;

static uint32_t eu_r32(uint64_t a) { uint32_t v = 0; if (a) sread(a, &v, 4); return v; }
static uint8_t eu_r8(uint64_t a) { uint8_t v = 0; if (a) sread(a, &v, 1); return v; }
/* (the object at base spans [base, base + end); its bytes [base + lo, base + hi) are read; a span overlapping one
   already taken is merged with it) */
static void eu_part(uint32_t tag, uint64_t base, uint32_t lo, uint32_t hi, uint32_t end) {
    if (!base || hi <= lo) return;
    struct eu_span n = {base, base + lo, base + hi, base + end, tag};
    for (uint32_t i = 0; i < s_eu_nspan;) {
        const struct eu_span *o = &s_eu_span[i];
        if (o->base < n.end && n.base < o->end) {
            if (o->base < n.base) n.base = o->base, n.tag = o->tag;
            if (o->lo < n.lo) n.lo = o->lo;
            if (o->hi > n.hi) n.hi = o->hi;
            if (o->end > n.end) n.end = o->end;
            s_eu_span[i] = s_eu_span[--s_eu_nspan];
            i = 0;
            continue;
        }
        i++;
    }
    if (s_eu_nspan >= EU_MAX_REGIONS) { s_eu_overflow = 1; return; }
    s_eu_span[s_eu_nspan++] = n;
}
static void eu_obj(uint32_t tag, uint64_t base, uint32_t size) { eu_part(tag, base, 0, size, size); }
/* (a parameter object of size bytes and its $parent chain: the header's +0x10 (has a parent), +0x18 the link, the
   link's +0 the parent (agl::utl::ParameterObjHeader, ParameterNodeLink)) */
static void eu_param(uint32_t tag, uint64_t obj, uint32_t size) {
    for (int d = 0; obj && d < 16; d++) {
        eu_obj(tag, obj, size);
        const uint64_t link = rq(obj + 0x18);
        if (!rq(obj + 0x10) || !link) return;
        eu_obj(EU_PARAM_LINK, link, 0x10);
        obj = rq(link);
    }
}
/* (a WaterFogParam list: the group at g (count +8, the objects +0x10, the next group +0x18), each object a
   WaterFogParam with its chain) */
static void eu_water_fogs(uint64_t g, int embedded) {
    for (int d = 0; g && d < 16; d++, embedded = 0) {
        if (!embedded) eu_obj(EU_PARAM_GROUP, g, 0x20);
        const uint32_t n = eu_r32(g + 8);
        const uint64_t list = rq(g + 0x10);
        if (n && n <= 256 && list) {
            eu_obj(EU_PARAM_LIST, list, 8 * n);
            for (uint32_t i = 0; i < n; i++) eu_param(EU_WATER_FOG, rq(list + 8ull * i), 0xa0);
        }
        g = rq(g + 0x18);
    }
}
/* (the stage mode's named flag (key 0xaae0bd8b) probed as the update probes it: the value index the slot holding it
   names, or -1; *first..*last the slots the probe reads (the whole array when it wraps)) */
static int64_t eu_flag_probe(uint64_t slots, uint32_t count, int empty_ends, uint32_t *first, uint32_t *last) {
    *first = 0, *last = 0;
    if (!slots || !count) return -1;
    const uint32_t start = 0xaae0bd8bu % count;
    uint32_t s = start;
    *first = start, *last = start;
    for (;;) {
        const uint32_t key = eu_r32(slots + 8ull * s);
        if (s < *first) *first = 0, *last = count - 1;   /* (wrapped) */
        else if (s > *last) *last = s;
        if (key == 0xaae0bd8bu) return eu_r32(slots + 8ull * s + 4);
        if (key == 0 && empty_ends) return -1;
        s = s + 1 >= count ? 0 : s + 1;
        if (s == start) return -1;
    }
}
static void eu_collect(uint64_t S, uint64_t M, uint64_t V) {
    s_eu_nspan = 0, s_eu_overflow = 0;
    /* the scene and its objects (gsys::RmScene) */
    eu_obj(EU_SCENE, S, 0x1600);
    const uint64_t items = rq(S + 0x990);
    eu_obj(EU_ITEM, items, 0x8d0);
    if (items) eu_obj(EU_LIGHT_ANCHOR, rq(items + 8), 0x44);
    eu_obj(EU_LIGHT_STATE, rq(S + 0x9a8), 0x1b0);
    const uint64_t co = rq(S + 0xb28);
    eu_obj(EU_CASCADES, co, 0x20);
    if (co) eu_part(EU_CASCADE_RECORD, rq(co + 0x18), 0x7358, 0x7368, 0x7408);
    const uint64_t q = rq(S + 0xb30);
    eu_obj(EU_QUALITY, q, 0x100);
    if (q) eu_obj(EU_SUN_VIEW, rq(q + 0x18), 0x10);
    eu_part(EU_FLUID, rq(S + 0xb68), 0x2860, 0x2898, 0x2900);
    const uint64_t b78 = rq(S + 0xb78);
    eu_obj(EU_B78, b78, 0x18);
    if (b78) eu_obj(EU_B78_RECORD, rq(b78 + 0x10), 0x28);
    eu_obj(EU_B90, rq(S + 0xb90), 0x30);
    eu_part(EU_BA0, rq(S + 0xba0), 0x1c830, 0x1c8d0, 0x1c8d0);
    eu_obj(EU_LOCAL_SHADOW, rq(S + 0xba8), 0xc30);
    eu_obj(EU_C00, rq(S + 0xc00), 0x3a8);
    eu_obj(EU_C10, rq(S + 0xc10), 0x40);
    /* (the small view blocks: the object only. Its list and blocks go to engine calls hr does not port
       (ubo_view_small_block_write: their addresses only), so hr runs without them (hr/env_port.cpp)) */
    eu_obj(EU_VIEW_BLOCKS, rq(S + 0xc18), 0x48);
    const uint64_t vf = rq(S + 0xc50);
    eu_obj(EU_VOLUME_FOG, vf, 0x1300);
    if (vf) eu_obj(EU_VOLUME_FOG_CONTEXT, rq(vf + 0x1250), 0x200);
    eu_obj(EU_WATER_SURFACE, rq(S + 0xc58), 0x1d0);
    eu_obj(EU_C60, rq(S + 0xc60), 0x2a0);
    for (int k = 0; k < 2; k++) {
        const uint64_t sky = rq(S + (k ? 0xca0 : 0xc98));
        eu_obj(EU_SKY, sky, 0xc00);
        if (sky) eu_obj(EU_SKY_FOG_SETTINGS, rq(sky + 0x528), 0xb78);
    }
    const uint64_t ca8 = rq(S + 0xca8);
    eu_obj(EU_CA8, ca8, 0x1f0);
    if (ca8) eu_obj(EU_CA8_RECORD, rq(ca8 + 0x1c8), 0x388);
    /* the env parameter (ModelSceneEnvParam [[S+0xd28]+0x150]): each object of its chain with its water fog (+0x38)
       and its WaterFogParam list (+0x48) */
    const uint64_t res = rq(S + 0xd28);
    eu_obj(EU_ENV_PARAM_RESOURCE, res, 0x158);
    for (uint64_t p = res ? rq(res + 0x150) : 0, d = 0; p && d < 16; d++) {
        eu_obj(EU_ENV_PARAM, p, 0x1f8);
        eu_param(EU_WATER_FOG, rq(p + 0x38), 0xa0);
        eu_water_fogs(p + 0x48, 1);
        const uint64_t link = rq(p + 0x18);
        if (!rq(p + 0x10) || !link) break;
        eu_obj(EU_PARAM_LINK, link, 0x10);
        p = rq(link);
    }
    /* the model scene (gsys::RmModelScene) */
    eu_obj(EU_MODEL_SCENE, M, 0x3b48);
    const uint64_t rec = rq(M + 0x138);
    eu_part(EU_VIEW_RECORD, rec, 0x5f0, 0x618, 0x5548);
    const uint64_t cr = rec ? rq(rec + 0x5f0) : 0;
    eu_obj(EU_CASTER_RECORD, cr, 0x1f8);
    if (cr) eu_obj(EU_LIGHT_TRANSFORM, rq(cr + 0x78), 0x38);
    eu_obj(EU_CF8, rq(M + 0xcf8), 0x52c);
    const uint64_t d60 = rq(M + 0xd60);
    eu_part(EU_D60_RECORD, d60, 0x378, 0x3a8, 0x15d0);
    if (d60) eu_obj(EU_D60_POSITION, rq(d60 + 0x378), 0xc);
    eu_obj(EU_A58, rq(M + 0x1a58), 0x10e4);
    const uint64_t l1a70 = rq(M + 0x1a70);
    eu_obj(EU_L1A70, l1a70, 0x2c0);
    if (l1a70) eu_obj(EU_A70_RECORD, rq(l1a70 + 0x1c8), 0x140);
    eu_obj(EU_B28, rq(M + 0x1b28), 0x2b1);
    eu_obj(EU_CUBE_CULL, rq(M + 0x30f0), 0xb40);
    /* the view and its camera records 0..b[V+0x54e0] */
    eu_obj(EU_VIEW, V, 0x5600);
    eu_obj(EU_CAMERAS, rq(V + 0x18), 0x480u * (1u + eu_r8(V + 0x54e0)));
    /* the globals */
    eu_obj(EU_PLAYER, g_scene_owner, 0x2e8);
    eu_obj(EU_E898, g_84e9eab0, 0x4d3);
    const uint64_t owner = g_84eb19d0, sres = owner ? rq(owner + 0x38) : 0;
    eu_obj(EU_STAGE_OWNER, owner, 0x40);
    eu_obj(EU_STAGE_RESOURCE, sres, 0x168);
    if (sres) {
        const int32_t n = (int32_t)eu_r32(sres + 0x40);
        if (n > 0 && n <= 0x400) eu_obj(EU_STAGE_NAME, rq(sres + 0x38), (uint32_t)n);
        for (uint64_t p = rq(sres + 0x150), d = 0; p && d < 16; d++) {   /* (GameBancParam: its list +0x200) */
            eu_obj(EU_STAGE_PARAM, p, 0x3d8);
            eu_water_fogs(p + 0x200, 1);
            const uint64_t link = rq(p + 0x18);
            if (!rq(p + 0x10) || !link) break;
            eu_obj(EU_PARAM_LINK, link, 0x10);
            p = rq(link);
        }
    }
    /* the named flag table (gsys::NamedFlagTable): of each array the entries the update's probe for the stage mode's
       key reads (the slots from the key's to the one that ends the probe, all of them when it wraps; the value or
       object the slot names), each array's span whole */
    const uint64_t T = g_oot_gamedata;
    eu_obj(EU_FLAG_TABLE, T, 0x90);
    if (T) {
        const uint32_t nv = eu_r32(T + 0x10), ns = eu_r32(T + 0x2c), no = eu_r32(T + 0x70), nos = eu_r32(T + 0x8c);
        const uint64_t values = rq(T + 0x18), slots = rq(T + 0x20), objects = rq(T + 0x78), oslots = rq(T + 0x80);
        uint32_t f = 0, l = 0;
        const uint32_t kMax = 0x3ffffff;   /* (the spans' offsets are 32-bit: 0x40 x the count) */
        const int64_t vi = eu_flag_probe(slots, ns < kMax ? ns : 0, 0, &f, &l);
        if (ns && ns < kMax) eu_part(EU_FLAG_SLOTS, slots, 8 * f, 8 * l + 8, 8 * ns);
        if (vi >= 0 && nv < kMax) {
            const uint32_t i = (uint32_t)vi < nv ? (uint32_t)vi : 0;
            eu_part(EU_FLAG_VALUES, values, 0x18 * i, 0x18 * i + 0x18, 0x18 * (nv ? nv : 1));
        }
        const int64_t oi = eu_flag_probe(oslots, nos < kMax ? nos : 0, 1, &f, &l);
        if (nos && nos < kMax) eu_part(EU_FLAG_OBJECT_SLOTS, oslots, 8 * f, 8 * l + 8, 8 * nos);
        if (oi >= 0 && no < kMax) {
            const uint32_t i = (uint32_t)oi < no ? (uint32_t)oi : 0;
            eu_part(EU_FLAG_OBJECTS, objects, 0x40 * i, 0x40 * i + 0x40, 0x40 * (no ? no : 1));
            if (objects) eu_obj(EU_FLAG_OBJECT_VALUE, rq(objects + 0x40ull * i + 0x28), 4);
        }
    }
    /* the release queue (gsys::ResourceReleaseQueue) */
    const uint64_t rq_ = g_84e9f7c8;
    eu_obj(EU_RELEASE_QUEUE, rq_, 0x78);
    if (rq_) {
        eu_obj(EU_RELEASE_FILTER, rq(rq_ + 0x18), 8);
        /* (of the ring only the slot a release would write, [head & (capacity - 1)]; its span whole) */
        const int32_t cap = (int32_t)eu_r32(rq_ + 0x60);
        const uint32_t slot = eu_r32(rq_ + 0x70) & (uint32_t)(cap - 1);
        if (cap > 0 && cap < 0x10000000) eu_part(EU_RELEASE_RING, rq(rq_ + 0x68), 8 * slot, 8 * slot + 8, 8u * (uint32_t)cap);
    }
}
/* (the spans' headers and bytes appended after room for the header and the calls; 0 when they do not fit) */
static int eu_append(void) {
    s_eu_used = (uint32_t)sizeof(struct eu_header) + EU_MAX_CALLS * (uint32_t)sizeof(struct eu_call);
    for (uint32_t i = 0; i < s_eu_nspan; i++) {
        const struct eu_span *s = &s_eu_span[i];
        const struct eu_region r = {s->base, (uint32_t)(s->lo - s->base), (uint32_t)(s->hi - s->base), (uint32_t)(s->end - s->base), s->tag};
        const uint32_t n = r.hi - r.lo, pad = (n + 7u) & ~7u;
        if (s_eu_used + sizeof r + pad > EU_BUF_MAX) return 0;
        memcpy(s_eu_buf + s_eu_used, &r, sizeof r);
        memset(s_eu_buf + s_eu_used + sizeof r, 0, pad);
        if (!sread(s->lo, s_eu_buf + s_eu_used + sizeof r, n)) return 0;
        s_eu_used += (uint32_t)sizeof r + pad;
    }
    return 1;
}
static void eu_enter(uint64_t S, uint64_t args) {
    s_eu_on = 0;
    const uint64_t M = rq(args), V = rq(args + 8);
    if (!S || !M || !V) return;
    eu_collect(S, M, V);
    if (s_eu_overflow || !eu_append()) {
        static int logged;
        if (logged++ < 4)
            hos_log("model mirror: env update hand-over at present %lld: %u regions (max %u) or their bytes do not fit, or a read failed",
                    (long long)hos_present_count, s_eu_nspan, (unsigned)EU_MAX_REGIONS);
        return;
    }
    s_eu_ncalls = 0, s_eu_calls_dropped = 0;
    s_eu_model_scene = M, s_eu_view = V;
    s_eu_on = 1;
}
static void eu_call(uint32_t kind, uint64_t key, uint64_t value, uint64_t seed, const char *name) {
    if (!s_eu_on || !key) return;
    for (uint32_t i = 0; i < s_eu_ncalls; i++)
        if (s_eu_calls[i].kind == kind && s_eu_calls[i].key == key && (kind != EU_CALL_MURMUR || s_eu_calls[i].seed == seed)) return;
    if (s_eu_ncalls >= EU_MAX_CALLS) { s_eu_calls_dropped++; return; }
    struct eu_call *c = &s_eu_calls[s_eu_ncalls++];
    memset(c, 0, sizeof *c);
    c->kind = kind, c->key = key, c->value = value, c->seed = seed;
    if (name) for (uint32_t k = 0; k + 1 < EU_NAME_MAX && name[k]; k++) c->name[k] = name[k];
}
static void eu_exit(uint64_t S, uint64_t item) {
    if (!s_eu_on) return;
    s_eu_on = 0;
    if (s_eu_calls_dropped) {
        hos_log("model mirror: env update hand-over at present %lld: %u calls past %u; not sent", (long long)hos_present_count,
                s_eu_ncalls + s_eu_calls_dropped, (unsigned)EU_MAX_CALLS);
        return;
    }
    struct eu_header h;
    memset(&h, 0, sizeof h);
    h.version = EU_VERSION, h.regions = s_eu_nspan, h.calls = s_eu_ncalls;
    h.scene = S, h.model_scene = s_eu_model_scene, h.view = s_eu_view;
    h.player = g_scene_owner, h.stage_owner = g_84eb19d0, h.flag_table = g_oot_gamedata, h.e898 = g_84e9eab0;
    h.release_queue = g_84e9f7c8;
    sread(rq(S + 0xb68) + 0x2860, h.fluid_2860, sizeof h.fluid_2860);
    sread(rq(S + 0xc58) + 0x1c0, h.water_1c0, sizeof h.water_1c0);
    sread(rq(S + 0xc50) + 0x1160, h.volume_fog_1160, sizeof h.volume_fog_1160);
    if (item) sread(item + 0x1a0, h.item_1a0, sizeof h.item_1a0);
    /* (the calls packed after the header: the regions move down over the unused call slots) */
    const uint32_t calls_at = (uint32_t)sizeof h, regions_at = calls_at + EU_MAX_CALLS * (uint32_t)sizeof(struct eu_call);
    const uint32_t packed = calls_at + s_eu_ncalls * (uint32_t)sizeof(struct eu_call);
    memcpy(s_eu_buf, &h, sizeof h);
    memcpy(s_eu_buf + calls_at, s_eu_calls, s_eu_ncalls * sizeof(struct eu_call));
    memmove(s_eu_buf + packed, s_eu_buf + regions_at, s_eu_used - regions_at);
    hr.engine_block(EB_ENV_UPDATE_IN, hos_present_count, s_eu_buf, s_eu_used - (regions_at - packed));
    static int logged;
    if (logged++ < 4)
        hos_log("model mirror: env update hand-over at present %lld: %u regions, %u calls, %u bytes sent", (long long)hos_present_count,
                h.regions, h.calls, s_eu_used - (regions_at - packed));
}
/* (the calls' results, at the instruction after each call (mode after: x0 / w0 the result; a callee-saved register
   the update keeps its argument in)) */
PATCH_AT(0x80494f94, word(0xd63f0100), after, none, mirror_eu_cast_env, x0) { eu_call(EU_CALL_CAST_ENV, x0, x0, 0, 0); }
PATCH_AT_SITE(0x804956b8, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x804957b4, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80495808, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80495858, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x804958b0, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80495904, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80495958, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496634, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496a14, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496a80, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496aec, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496b58, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496c18, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496c88, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496ce0, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496d34, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496d9c, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496e00, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496eac, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496f14, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496f80, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80496fe8, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x804970d8, word(0x94b4c626), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x804971b4, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x804971fc, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80497244, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x8049728c, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x804972d0, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80497308, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80497354, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x804973a0, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x804973e8, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80497430, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x8049747c, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x804974c8, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80497510, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80497544, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80497574, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80498bc4, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80498c28, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80498c8c, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80498cf0, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80498d54, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80498db8, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80498e1c, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80498e84, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80498f58, word(0x94b4be86), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80499068, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x804990ac, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x804990e8, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x8049911c, word(0xd63f0100), after, none, mirror_eu_cast_env, x0);
PATCH_AT_SITE(0x80494328, word(0x94b4d1ba), after, none, mirror_eu_cast_env, x0);   /* f_80494300 */
PATCH_AT_SITE(0x80499758, word(0x94b4bc86), after, none, mirror_eu_cast_env, x0);   /* scene_env_param_node_list */
PATCH_AT_SITE(0x8049aef8, word(0x94b4b6c6), after, none, mirror_eu_cast_env, x0);   /* f_8049aed0 */
PATCH_AT_SITE(0x8049a758, word(0x94b4b8ae), after, none, mirror_eu_cast_env, x0);   /* f_8049a730 */
PATCH_AT_SITE(0x804997b8, word(0x94b4bc96), after, none, mirror_eu_cast_env, x0);   /* f_80499790 */
PATCH_AT_SITE(0x80499818, word(0x94b4bc7e), after, none, mirror_eu_cast_env, x0);   /* f_804997f0 */
PATCH_AT_SITE(0x8049afb8, word(0x94b4b696), after, none, mirror_eu_cast_env, x0);   /* f_8049af90 */
PATCH_AT_SITE(0x8049af58, word(0x94b4b6ae), after, none, mirror_eu_cast_env, x0);   /* f_8049af30 */
PATCH_AT_SITE(0x80499878, word(0x94b4bc66), after, none, mirror_eu_cast_env, x0);   /* f_80499850 */
PATCH_AT_SITE(0x804998d8, word(0x94b4bc4e), after, none, mirror_eu_cast_env, x0);   /* f_804998b0 */
PATCH_AT_SITE(0x80499938, word(0x94b4bc36), after, none, mirror_eu_cast_env, x0);   /* gfx_msep_shadow_offset_viewz_scale */
PATCH_AT_SITE(0x80499998, word(0x94b4bc1e), after, none, mirror_eu_cast_env, x0);   /* f_80499970 */
PATCH_AT_SITE(0x804999f8, word(0x94b4bc06), after, none, mirror_eu_cast_env, x0);   /* f_804999d0 */
PATCH_AT_SITE(0x80499a58, word(0x94b4bbee), after, none, mirror_eu_cast_env, x0);   /* f_80499a30 */
PATCH_AT_SITE(0x80499ab8, word(0x94b4bbd6), after, none, mirror_eu_cast_env, x0);   /* f_80499a90 */
PATCH_AT_SITE(0x80499b18, word(0x94b4bbbe), after, none, mirror_eu_cast_env, x0);   /* gfx_msep_static_shadow_end_dist */
PATCH_AT_SITE(0x80499b78, word(0x94b4bba6), after, none, mirror_eu_cast_env, x0);   /* gfx_msep_bake_shadow_start_dist */
PATCH_AT_SITE(0x804942c8, word(0x94b4d1d2), after, none, mirror_eu_cast_env, x0);   /* f_804942a0 */
PATCH_AT_SITE(0x80499bd8, word(0x94b4bb8e), after, none, mirror_eu_cast_env, x0);   /* f_80499bb0 */
PATCH_AT_SITE(0x80494268, word(0x94b4d1ea), after, none, mirror_eu_cast_env, x0);   /* f_80494240 */
PATCH_AT_SITE(0x80499c38, word(0x94b4bb76), after, none, mirror_eu_cast_env, x0);   /* f_80499c10 */
PATCH_AT(0x8049545c, word(0xd63f0100), after, none, mirror_eu_cast_stage, x0) { eu_call(EU_CALL_CAST_STAGE, x0, x0, 0, 0); }
PATCH_AT_SITE(0x80496698, word(0xd63f0100), after, none, mirror_eu_cast_stage, x0);
PATCH_AT_SITE(0x80496bc0, word(0xd63f0100), after, none, mirror_eu_cast_stage, x0);
PATCH_AT_SITE(0x80496e54, word(0xd63f0100), after, none, mirror_eu_cast_stage, x0);
PATCH_AT_SITE(0x804970f4, word(0x940e88e3), after, none, mirror_eu_cast_stage, x0);
PATCH_AT_SITE(0x804946c8, word(0x940e936e), after, none, mirror_eu_cast_stage, x0);   /* scene_env_param_handle_list */
PATCH_AT(0x80495280, word(0xd63f0100), after, none, mirror_eu_cast_caster, x0) { eu_call(EU_CALL_CAST_CASTER, x0, x0, 0, 0); }
PATCH_AT(0x80497038, word(0xd63f0100), after, none, mirror_eu_hash_seed, x0, as(x22, resource)) {   /* blr [[param]+0x60] */
    if (!s_eu_on) return;
    s_eu_seed = x0;
    eu_call(EU_CALL_HASH_SEED, rq(resource + 0x150), x0, 0, NULL);
}
PATCH_AT_SITE(0x80498ee0, word(0xd63f0100), after, none, mirror_eu_hash_seed, x0, as(x21, resource));
PATCH_AT(0x80497044, word(0x9407caeb), after, none, mirror_eu_murmur, x0, x24) {   /* bl util_hash_murmur64a_cstr (x0 [res+0x38]) */
    if (!s_eu_on) return;
    char name[EU_NAME_MAX] = {0};
    for (uint32_t k = 0; k + 1 < sizeof name; k++)
        if (!sread(x24 + k, &name[k], 1) || !name[k]) break;
    eu_call(EU_CALL_MURMUR, x24, x0, s_eu_seed, name);
}
PATCH_AT_SITE(0x80498eec, word(0x9407c341), after, none, mirror_eu_murmur, x0, x24);
PATCH_AT(0x80497010, word(0xd63f0100), after, none, mirror_eu_release_filter, w0, as(x22, resource)) {   /* blr [[filter]+0x20] */
    eu_call(EU_CALL_RELEASE_FILTER, resource, w0, 0, NULL);
}
PATCH_AT_SITE(0x80498eb8, word(0xd63f0100), after, none, mirror_eu_release_filter, w0, as(x21, resource));
PATCH_AT(0x804975a8, word(0xd63f0100), before, none, mirror_eu_ready_object, x0) { s_eu_ready_obj = x0; }   /* blr [[object]+0x20] */
PATCH_AT(0x804975a8, word(0xd63f0100), after, none, mirror_eu_ready, w0) { eu_call(EU_CALL_READY, s_eu_ready_obj, w0, 0, NULL); }

static _Thread_local uint64_t s_env_scene;
PATCH_AT(0x8049438c, word(0x940000dd), before, none, mirror_env_enter, x0, x1) {
    s_env_scene = 0;
    if (!level() || !hr.engine_block) return;
    uint32_t phase = 1;
    uint8_t vi = 0xff;
    if (sread(x1 + 0x10, &phase, 4) && phase == 0 && sread(rq(x1 + 8) + 8, &vi, 1) && vi == 0) s_env_scene = x0;
    if (s_env_scene) eu_enter(x0, x1);
}
PATCH_AT(0x8049438c, word(0x940000dd), after, none, mirror_env_exit) {
    if (!s_env_scene) return;
    const uint64_t item = rq(s_env_scene + 0x990);
    eu_exit(s_env_scene, item);
    s_env_scene = 0;
    static uint8_t b[0x8d0];
    if (item && sread(item, b, sizeof b)) hr.engine_block(6, hos_present_count, b, sizeof b);
}

/* (dynres_a job 2 0x8034de54..: the clocks' writer, S = x19 (view_clocks_advance), past its gate at 0x8034de74; kept for
   the fence's read) */
static volatile uint64_t s_clock_scene;
PATCH_AT(0x8034de74, word(0xbd7bda62), before, none, mirror_clock_scene, x19) {
    if (level()) s_clock_scene = x19;
}

/* (c4 +0x34, the seed (hr/port/shape_block.h): shape_unit_seed_write 0x800a87a0(s0 seed, x0 unit) stores s0 into every
   shape copy of the unit; shape_block_lod_seed_write stores a pre-actor instance's (float)w[[I+0x18]+8] * 2^-32 (s8)
   with str s8 at 0x800a9864, I = x22 (its ring buffer +0x10, ring index h+0x84)) */
PATCH_AT(0x800a87a0, word(0xd503237f), before, none, mirror_unit_seed, x0, s0) {
    if (level() && hr.unit_seed && x0) hr.unit_seed(x0, s0);
}
PATCH_AT(0x800a9864, word(0xbc356908), before, none, mirror_instance_seed, x22, s8) {
    if (level() && hr.instance_seed && x22) hr.instance_seed(x22, s8);
}
/* (the same function's seed for a unit without an instance set ([x26+0x48] == 0, 0x800a97ec / 0x800a9f84): into every
   shape copy at 0x800aa028 (str s8 at the mapped copy + w24), x26 the unit; as shape_unit_seed_write's) */
PATCH_AT(0x800aa028, word(0xbc386808), before, none, mirror_unit_lod_seed, x26, s8) {
    if (level() && hr.unit_seed && x26) hr.unit_seed(x26, s8);
}

/* (the per-material parameters by index: ModelUnit vfuncs +0x108 / +0x118 (w3), +0x128 (s0, model_unit_material_param_set),
   +0x138 / +0x148 / +0x158 / +0x168 / +0x178 (x3 -> 8, 12, 16, 16, 12 bytes): (unit, material, parameter index, value),
   written into the unit's material copy [[mu+0x108] + 0x80 m]+0x48 at the parameter's offset) */
static void mat_param(uint64_t mu, uint32_t m, uint32_t p, const void *v, uint32_t n) {
    if (level() && hr.material_param && mu) hr.material_param(mu, m, p, (const uint8_t *)v, n);
}
static void mat_param_ptr(uint64_t mu, uint32_t m, uint32_t p, uint64_t x3, uint32_t n) {
    uint8_t b[16];
    if (level() && hr.material_param && mu && sread(x3, b, n)) hr.material_param(mu, m, p, b, n);
}
PATCH_AT(0x835b5b40, word(0x79402808), before, none, mirror_mat_i, x0, w1, w2, w3) { const uint32_t v = w3; mat_param(x0, w1, w2, &v, 4); }
PATCH_AT(0x835b5c30, word(0x79402808), before, none, mirror_mat_u, x0, w1, w2, w3) { const uint32_t v = w3; mat_param(x0, w1, w2, &v, 4); }
/* (model_unit_material_param_set_by_name 0x809856a0 (model_component_calc's p_world_wind_affect_ratio and others): its
   call of the unit's vfunc +0x128 at 0x80985720 (x0 unit, w1 material, w2 the parameter index, s0 the value, x8 the
   target), taken at the call: the target is not always model_unit_material_param_set) */
PATCH_AT(0x80985720, word(0xd63f0100), before, none, mirror_mat_by_name, x0, w1, w2, s0, x8) {
    static int logged;
    if (level() && !logged && x8 != CODE_PTR(f_model_unit_material_param_set)) {
        logged = 1;
        hos_log("model mirror: material param by name: vfunc +0x128 is %#llx (image %#llx), not model_unit_material_param_set; unit %#llx param %u",
                (unsigned long long)x8, (unsigned long long)(x8 - hos_img_addr(hos_image_base) + hos_image_base), (unsigned long long)x0, w2);
    }
    const float v = s0;
    mat_param(x0, w1, w2, &v, 4);
}
PATCH_AT(0x80513400, word(0x79402808), before, none, mirror_mat_f, x0, w1, w2, s0) { const float v = s0; mat_param(x0, w1, w2, &v, 4); }
PATCH_AT(0x835b5d70, word(0x79402808), before, none, mirror_mat_v2, x0, w1, w2, x3) { mat_param_ptr(x0, w1, w2, x3, 8); }
PATCH_AT(0x835b5e60, word(0x79402808), before, none, mirror_mat_v3, x0, w1, w2, x3) { mat_param_ptr(x0, w1, w2, x3, 12); }
PATCH_AT(0x835b5f60, word(0x79402808), before, none, mirror_mat_v4, x0, w1, w2, x3) { mat_param_ptr(x0, w1, w2, x3, 16); }
PATCH_AT(0x835b6050, word(0x79402808), before, none, mirror_mat_v4b, x0, w1, w2, x3) { mat_param_ptr(x0, w1, w2, x3, 16); }
PATCH_AT(0x835b6140, word(0x79402808), before, none, mirror_mat_v3b, x0, w1, w2, x3) { mat_param_ptr(x0, w1, w2, x3, 12); }

/* (the foliage's scene: foliage_scene_setup 0x80c61e40 (F, args): the three names (sead strings, the chars at [args+0x20],
   [args+0x130], [args+0x240]) and F+0x30's kind bits before the setup) */
static void read_cstr(uint64_t p, char *out, size_t n) {
    out[0] = 0;
    for (size_t k = 0; p && k + 1 < n; k++) {
        if (!sread(p + k, &out[k], 1) || !out[k]) break;
        out[k + 1] = 0;
    }
}
PATCH_AT(0x80c61e40, word(0x3940c008), before, none, mirror_foliage_scene, x0, x1) {
    if (!level() || !hr.foliage_scene || !x0 || !x1) return;
    char a[256], b[256], c[256];
    read_cstr(rq(x1 + 0x20), a, sizeof a), read_cstr(rq(x1 + 0x130), b, sizeof b), read_cstr(rq(x1 + 0x240), c, sizeof c);
    uint32_t bits = 0;
    sread(x0 + 0x30, &bits, 4);
    hr.foliage_scene(a, b, c, bits);
    hos_log("model mirror: foliage scene \"%s\" \"%s\" \"%s\" bits %#x at present %lld", a, b, c, bits, (long long)hos_present_count);
}
/* (a frame's foliage inputs, read at the entry of cull_frame_begin 0x805879e0 (C, keys, count) as it and
   vegetation_ctx_update 0x80587c80 read them. Each g_ name is a literal-pool slot holding the variable's address, so
   each takes one more load than its name suggests:
   - the flags: F = [[g_84c9f2c8]] (0x80587a10..0x80587a18), the 0x32 bytes at F+0x140 (memcpy to C+0x2a98);
   - the step rate: [[g_84eb4b20]+0x10] (0x80587a4c..0x80587a5c, to C+0x2a3c);
   - the wind: W = [[[g_84c9e898]]+0x578] (0x80588a18..0x80588a28); when W's vfunc +0x148 is the default ([g_84cad020],
     0x80588a30..0x80588a44), the 8 words at W+0x12bc..+0x12d8 (0x80588a48..0x80588a64); otherwise the game takes them
     from that vfunc (x1 = 0, then 1, 0x8058b358 / 0x8058c1f8), which the hook does not call: the wind is left 0 then
     and the log says so) */
/* (the foliage manager's parameter blocks, engine block 0x20e00 | k, once at the dump present. The manager M =
   [[g_84e42540]+0x120] (mesh_drawer_culled_a 0x82c02be4..0x82c02c38); its blocks are gsys buffer objects back to back
   (0x90 for a storage block, 0x88 for a uniform block; vegetation_shoot_param_pack 0x80cb14e0 calls the vfuncs of
   M+0x130 and M+0x1b8), the CPU address at +0x18 and the size at +0x40 (cull_lists.c Block). Each hand-over is
   {u32 offset, u32 size, the bytes}; the 4 presents up to the dump too, so the host's foliage load finds them. These are pure functions of the Res files (the packers in foliage.md
   "STOPGAP(foliage-blocks)"), engine-computed (pure function) until hr derives them */
static const uint16_t kFolBlocks[] = {0x18, 0xa8, 0x130, 0x1b8, 0x250, 0x2d8, 0x360, 0x3e8, 0x470, 0x4f8};
static uint8_t s_fol_buf[8 + 0x90000];
static void foliage_blocks_handover(void) {
    static long long done = -1;
    if (!hr.engine_block || hos_present_count > dump_present() || hos_present_count + 4 < dump_present() || done == hos_present_count) return;
    done = hos_present_count;
    const uint64_t G = g_84e42540, M = G ? rq(G + 0x120) : 0;
    if (!M) return;
    for (uint32_t k = 0; k < sizeof kFolBlocks / sizeof kFolBlocks[0]; k++) {
        const uint64_t B = M + kFolBlocks[k], cpu = rq(B + 0x18);
        uint32_t size = 0;
        sread(B + 0x40, &size, 4);
        const uint32_t off = kFolBlocks[k];
        if (hos_present_count == dump_present()) hos_log("model mirror: foliage block M+%#x: vtable %#llx cpu %#llx size %#x", off, (unsigned long long)rq(B),
                (unsigned long long)cpu, size);
        /* (the blocks are in device-mapped memory, which process_vm_readv (sread) cannot read: copied directly, as the
           game's own packers write them) */
        if (!cpu || !size || size > sizeof s_fol_buf - 8 || !hos_guest_range(cpu, size)) continue;
        memcpy(s_fol_buf + 8, GP(cpu), size);
        memcpy(s_fol_buf, &off, 4), memcpy(s_fol_buf + 4, &size, 4);
        hr.engine_block(0x20e00 | k, hos_present_count, s_fol_buf, 8 + size);
    }
}
/* (the UboCtx copies as vegetation_ctx_update 0x80587c80 left them this frame, read after cull_frame_begin's loop over
   its ctx objects (at 0x80587ae0; the loop 0x80587a94..0x80587ad8: [x19+0x2a0] + 0x498 j, j < w[x19+0x298]): per object its copies
   B = [obj+0x488] + 0x88 i, i < w[obj+0x480], the copy's mapped memory [B+0x18] (vegetation_ctx_update 0x80587d60),
   w[B+0x40] bytes. Engine block 0x20f00 | j << 4 | i, the bytes; for the presents near the dump. STOPGAP(foliage-ctx):
   engine-computed (the camera, the ResFoliageScene words, the step, the untraced words) until hr builds every word) */
/* (the local depth shadow pass's inputs as pass_local_shadow 0x80255be0 (M x0, holder x1, view element a2 x2, a3 x3,
   a4 x4, a5 x5, flags w6) finds them, past its stack setup at 0x80255c18 (before the gates: the block says whether
   they pass). Engine block 0x21700 for the presents near the dump (work/handover/compare.md "Local depth shadows:
   handed over" has the layout): a header of game-state words (the renderer gate b[[a3+0xd08]+0x248] and
   w[+0x268], a6, the device rotation w[[g_84cb4c38]], w[[[g_84ca2d60]]+0x9cc], b[a2+8]; M's +0xaa8, +0xad4,
   +0xad8[2], +0xb10, +0xb4c[2], +0xbc8, +0xc08, +0xc0c, +0xc60; the resolve programs' variation and option counts
   and the option strides h[[obj+0x30] + 0x28k + 0x20], k < 16, obj = [[M+0xa50]+8]), the main camera
   ([a2+0x18]+0x30..+0x5f, a4+0x08..+0x37, a5+0x98 / +0x9c / +0xa0 / +0xb0 and a5's vtable slots [[a5]+0x20],
   +0x28, +0x30, +0x40), the target infos [a2+0x48], [a2+0xc0], [a2+0xc8] (0x68 bytes each); then the lights of
   [M+0xab0] (w[M+0xaa8]) in list order, each {w light index [E+8], L = [E+0x10], L+0x100..+0x86f}; the pass list
   M+0xb18 (w[M+0xb10]) {the view, b[view+8], b[view+0xa], h[view+0xc], f view+0x4d0[2], the queue, its +0x10,
   +0x14, +0x1c, +0x2c, +0x30, +0x40 words}; the caster models [M+0xb38] (w[M+0xb30]) as guest pointers) */
/* (the effect system's per-frame state the effect draws read (hr/port/vfx/README.md "Hand-over from the engine": the
   state rows), at the frame's first vfx_draw_list_build 0x8027ce80 (x0 the system), for the presents near the dump.
   Engine block 0x21800 (work/handover/compare.md "Effects: handed over" has the layout): the manager M = [g_84ea2ea8]
   words +0x1370 (8), +0x1378, +0x13ec, +0x1404, +0x1408; the group count w[sys+0x28]; per group its range [sys+0x38]
   + 0xc g and the esets [[sys+0x20] + 0x18 g][i], begin <= i < end: each {guest, its bytes +0..+0x37f, f[[e+0x50]]
   (0 when null), b[[[e+0x378]+0x48]+0x60]}, then its emitters [[e+0xf0]][k], k < w[e+0x20]: {guest, bytes
   +0..+0xd7, b[[[em+0x88]+0x30]+0x88]}, then the emitter's renderers [[em+0x50]][r], r < w[em+0x58]: {guest, bytes
   +0..+0x21f, w[[r+0x1f0]], w[[r+0x218]]}) */
static uint8_t s_vfx_buf[0x200000];
/* (the foliage placement's game state, engine block EB_FOLIAGE_STATE, at vegetation_mesh_placement 0x808833e0 (x0 the
   culling context), once a present near the dump (the reads the function makes at 0x80883458..0x808834ac, 0x808849fc):
   - w[ctx+0x138]: the mode word (masked & 0x1844 at 0x80883540, & 0x1814 at 0x808839b4 / 0x80883b7c / 0x80883a9c);
   - the occlusion depth data: l6 = [[[[[g_84c9e880]]+0x58]]+0x1b70]+0x10, b3 = b[l6+0x1d3], the block record
     R = l6 + 0x90·b3 + 0x2d70 that cull_header_bind_named binds as "AglOcclusionDepthData" (0x808837bc, 0x80883efc,
     0x808846a0, 0x80884320): R's 0x90 bytes (cull_lists.c Block: cpu +0x18, size +0x40) and the size bytes at its cpu;
   - the fluid velocity texture bound at slot 0 (f_802a67c0 0x808836f8 ..): F = [[[[g_84c9e740]]+0x1e8]+0xb68]; when
     b[F+0x30] == 1 T = [F+0x80] + 0xe70, else T = [[[g_84ca2d50]]+0x18] (0x808849fc); T's texture id w[T+0x68] and
     sampler id h[T+0xf2] (the ids f_802a67c0 binds; -1: no bind) and T's first 0x100 bytes.
   Layout: {u32 w138, u32 b3, u64 l6, u64 R, u64 F, u32 b[F+0x30], u32 tex id, u64 T, u32 h sampler id, u32 n}, R's 0x90
   bytes, n bytes of R's cpu, T's 0x100 bytes) */
static long long s_fol_state_present = -1;
static uint8_t s_fol_state_buf[0x48 + 0x90 + 0x10000 + 0x100];
PATCH_AT(0x808833e0, word(0xd503237f), before, none, mirror_foliage_state, x0) {
    if (!level() || !hr.engine_block || !x0 || hos_present_count > dump_present() || hos_present_count + 4 < dump_present()) return;
    if (__atomic_exchange_n(&s_fol_state_present, hos_present_count, __ATOMIC_ACQ_REL) == hos_present_count) return;
    uint8_t *b = s_fol_state_buf;
    memset(b, 0, 0x48 + 0x90);
    uint32_t w138 = 0, b3 = 0, gate = 0, tex = 0xffffffffu, samp = 0xffff, n = 0;
    sread(x0 + 0x138, &w138, 4);
    const uint64_t A = g_84eb50a8, C = A ? rq(rq(A + 0x58)) : 0, D = C ? rq(C + 0x1b70) : 0;
    const uint64_t l6 = D ? rq(D + 0x10) : 0;
    if (l6) sread(l6 + 0x1d3, &b3, 1);
    const uint64_t R = l6 ? l6 + 0x90ull * b3 + 0x2d70 : 0;
    const uint64_t S = g_scene_owner, S2 = S ? rq(S + 0x1e8) : 0, F = S2 ? rq(S2 + 0xb68) : 0;
    if (F) sread(F + 0x30, &gate, 1);
    uint64_t T = 0;
    if (F && gate == 1) {
        const uint64_t v = rq(F + 0x80);
        T = v ? v + 0xe70 : 0;
    } else {
        const uint64_t G = g_84ea1ba8;
        T = G ? rq(G + 0x18) : 0;
    }
    if (T) sread(T + 0x68, &tex, 4), sread(T + 0xf2, &samp, 2);
    uint32_t o = 0x48;
    if (R) sread(R, b + o, 0x90);
    {
        uint64_t cpu = 0;
        uint32_t size = 0;
        memcpy(&cpu, b + o + 0x18, 8), memcpy(&size, b + o + 0x40, 4);
        if (cpu && size && size <= 0x10000 && hos_guest_range(cpu, size)) memcpy(b + o + 0x90, GP(cpu), size), n = size;
    }
    o += 0x90 + n;
    memset(b + o, 0, 0x100);
    if (T) sread(T, b + o, 0x100);
    o += 0x100;
    memcpy(b, &w138, 4), memcpy(b + 4, &b3, 4), memcpy(b + 8, &l6, 8), memcpy(b + 0x10, &R, 8), memcpy(b + 0x18, &F, 8);
    memcpy(b + 0x20, &gate, 4), memcpy(b + 0x24, &tex, 4), memcpy(b + 0x28, &T, 8), memcpy(b + 0x30, &samp, 4), memcpy(b + 0x34, &n, 4);
    hr.engine_block(EB_FOLIAGE_STATE, hos_present_count, b, o);
}
/* (the rest of what the foliage dispatches read (hr/port/foliage/README.md hand-over list; SceneInputs::
   FoliageStateInputs, dispatch_given), engine block EB_FOLIAGE_DISPATCH, for the first cull_pass_calls_a 0x80290f20 of a
   present near the dump (x0 = C, the culling context):
   - at its entry: F = [[g_84c9f2c8]]: h[F+0x2b0], b[F+0x141], b[F+0x30]; scn = [C+0x338]: w[scn+8] (the game reads it
     with ldapr), w[scn+0x10], the unit records R = scn+0x598 + set·0x90 + kind·0x48: b[R+8], w[R+0x10], w[R+0x20], the
     grid records G = scn+0x878 + u·0x130 (u < 6): b[G+8], w[G+0x14]; b[[C+0x2a0]+0x3e9]; w[C+0x2aa0]; [C+0x2a90];
     w[C+0x138];
   - cull_grass_cut_dispatch's gather pop (cull_gather_queue_pop(C+0x2ad0) at 0x80582c6c, x21 = C): whether it returned
     an item, read at 0x80582c74 (cbnz x0), the first time for C;
   - cull_dispatch_lists' stage parameter walk (0x805840ac..0x805840cc, x22 = C): the node N it stops at (x20) and
     b[N+0x87] (w8), read at 0x805840d0 (eor w8, w8, #1), the first time for C;
   sent at 0x80291000, after cull_dispatch_lists returns (x20 = C).
   Layout: struct fol_dispatch below) */
struct fol_dispatch {
    uint64_t ctx, system, scene, stage_node;
    uint16_t system_flags;
    uint8_t system_141, system_30;
    uint32_t scene_state, grass_cut_off, special_mode, mode_word;
    uint8_t proj_shadow, gather_seen, gather_item, walk_seen, disable_vfoc_impostor, has_stage, pad[2];
    struct { uint8_t flags, pad[3]; uint32_t enabled, count; } units[2][2];
    struct { uint8_t loaded, pad[3]; uint32_t cells; } grids[6];
};
static long long s_fd_present = -1, s_fd_at = -1;
static uint64_t s_fd_ctx;
static struct fol_dispatch s_fd;
PATCH_AT(0x80290f20, word(0xd503237f), before, none, mirror_foliage_dispatch_entry, x0) {
    if (!level() || !hr.engine_block || !x0 || hos_present_count > dump_present() || hos_present_count + 4 < dump_present()) return;
    if (__atomic_exchange_n(&s_fd_present, hos_present_count, __ATOMIC_ACQ_REL) == hos_present_count) return;
    struct fol_dispatch *d = &s_fd;
    memset(d, 0, sizeof *d);
    d->ctx = x0, d->system = g_84e42540, d->scene = rq(x0 + 0x338);
    if (d->system) sread(d->system + 0x2b0, &d->system_flags, 2), sread(d->system + 0x141, &d->system_141, 1), sread(d->system + 0x30, &d->system_30, 1);
    if (d->scene) {
        sread(d->scene + 8, &d->scene_state, 4), sread(d->scene + 0x10, &d->grass_cut_off, 4);
        for (int set = 0; set < 2; set++)
            for (int kind = 0; kind < 2; kind++) {
                const uint64_t R = d->scene + 0x598 + 0x90ull * set + 0x48ull * kind;
                sread(R + 8, &d->units[set][kind].flags, 1), sread(R + 0x10, &d->units[set][kind].enabled, 4), sread(R + 0x20, &d->units[set][kind].count, 4);
            }
        for (int u = 0; u < 6; u++) {
            const uint64_t G = d->scene + 0x878 + 0x130ull * u;
            sread(G + 8, &d->grids[u].loaded, 1), sread(G + 0x14, &d->grids[u].cells, 4);
        }
    }
    const uint64_t P = rq(x0 + 0x2a0);
    if (P) sread(P + 0x3e9, &d->proj_shadow, 1);
    sread(x0 + 0x2aa0, &d->special_mode, 4), sread(x0 + 0x138, &d->mode_word, 4);
    d->has_stage = rq(x0 + 0x2a90) != 0;
    s_fd_at = hos_present_count;
    __atomic_store_n(&s_fd_ctx, x0, __ATOMIC_RELEASE);
}
static void gather_seen(uint64_t q, uint32_t where, uint32_t raw);
PATCH_AT(0x80582c74, word(0xb5001e80), before, none, mirror_foliage_dispatch_gather, x0, x21) {
    gather_seen(x0, 0, 0);
    if (!x21 || __atomic_load_n(&s_fd_ctx, __ATOMIC_ACQUIRE) != x21 || s_fd.gather_seen) return;
    s_fd.gather_seen = 1, s_fd.gather_item = x0 != 0;
}
PATCH_AT(0x805840d0, word(0x52000108), before, none, mirror_foliage_dispatch_walk, x20, x22, w8) {
    if (!x22 || __atomic_load_n(&s_fd_ctx, __ATOMIC_ACQUIRE) != x22 || s_fd.walk_seen) return;
    s_fd.walk_seen = 1, s_fd.stage_node = x20, s_fd.disable_vfoc_impostor = (uint8_t)w8;
}
PATCH_AT(0x80291000, word(0x3944e288), before, none, mirror_foliage_dispatch_send, x20) {
    if (!x20 || !__atomic_compare_exchange_n(&s_fd_ctx, &x20, 0, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    hr.engine_block(EB_FOLIAGE_DISPATCH, s_fd_at, (const uint8_t *)&s_fd, sizeof s_fd);
}
/* ---- the foliage dispatches' named binds (hr/port/foliage/bind_named.h): cull_ubo_bind_named 0x80583170 (x0 the
   command holder, x1 the program, x2 the name, w3 the hint, x4 the uniform object), cull_header_bind_named 0x805848d0
   (x3 the block) and cull_list_bind_named 0x80585c40 (x3 the 0x28 list: the block [+0x20] + 0x90 (w[+0x10] < w[+0x18] ?
   w[+0x10] : 0)), at their entries, at the compared present. Each bind's range as ubo_object_bind_member computes it
   (hr/port/render/ubo_object_bind.cpp): base [obj+0x80], element h[obj+0x48], current copy b[obj+0x4a] >> 4, size
   w[obj+0x40], the member size aligned by [[obj]+0x28] (ubo_alignment_get 0x8002a580: 0x100; ssb_alignment_get 0x80365940:
   w[obj+0x88]; another function: not called, the range not taken), address = base + member · (element · copy). One
   SNAP_FOL_BIND record per (name, object) and the range's bytes (nvn_gpu_read through the pool's CPU mapping, as the
   particle buffers: what the CPU wrote there; a buffer only the GPU writes holds there what the guest memory holds) */
struct fol_bind {
    char name[48];
    uint8_t kind, ok, copies, pad;   /* (kind 0 ubo, 1 header, 2 list; ok: the range taken) */
    uint16_t elements, pad2;
    uint32_t size, alignment, list_current, list_count;
    uint64_t program, object, list, base, address, align_fn;
};
static void fol_bind(uint8_t kind, uint64_t prog, uint64_t name, uint64_t obj, uint64_t list) {
    if (!level() || !snap_on() || !obj) return;
    struct fol_bind r;
    memset(&r, 0, sizeof r);
    read_cstr(name, r.name, sizeof r.name);
    r.kind = kind, r.program = prog, r.object = obj, r.list = list;
    if (list) sread(list + 0x10, &r.list_current, 4), sread(list + 0x18, &r.list_count, 4);
    static uint64_t seen[1024];   /* ((name pointer, object) pairs of this present: one record each) */
    static long long seen_at = -1;
    const uint64_t key = (name * 0x9e3779b97f4a7c15ull) ^ obj;
    {
        static os_mutex lock = OS_MUTEX_INIT;
        os_mutex_lock(&lock);
        if (seen_at != hos_present_count) memset(seen, 0, sizeof seen), seen_at = hos_present_count;
        int dup = 0;
        for (uint32_t h = (uint32_t)(key >> 40) & 1023, n = 0; n < 1024; n++, h = (h + 1) & 1023) {
            if (seen[h] == key) { dup = 1; break; }
            if (!seen[h]) { seen[h] = key; break; }
        }
        os_mutex_unlock(&lock);
        if (dup) return;
    }
    uint8_t copy = 0;
    sread(obj + 0x80, &r.base, 8), sread(obj + 0x48, &r.elements, 2), sread(obj + 0x4a, &copy, 1), sread(obj + 0x40, &r.size, 4);
    r.copies = copy;
    const uint64_t vt = rq(obj);
    r.align_fn = vt ? hos_code_ptr_as_guest(rq(vt + 0x28)) : 0;   /* (a host code pointer: as its relocated image address) */
    /* (the binds' own test: the slot against the pointer in g_84cb56e0 gives 0x100, ssb_alignment_get gives [+0x88]) */
    if (r.align_fn == hos_img_addr(0x8002a580) || (r.align_fn && r.align_fn == hos_code_ptr_as_guest(rq(hos_img_addr(0x84cb56e0))))) r.alignment = 0x100;
    else if (r.align_fn == hos_img_addr(0x80365940)) sread(obj + 0x88, &r.alignment, 4);
    else if (r.align_fn) {   /* (otherwise the engine calls the slot: taken when it is a two-word leaf "ldr w0, [x0, #imm]; ret"
                                or "mov w0, #imm; ret", the value as that leaf returns it; any other body: not taken) */
        uint32_t w[2] = {0, 0};
        if (sread(r.align_fn, w, 8) && w[1] == 0xd65f03c0u) {
            if ((w[0] & 0xffc003ffu) == 0xb9400000u) sread(obj + ((w[0] >> 10) & 0xfff) * 4, &r.alignment, 4);
            else if ((w[0] & 0xffe0001fu) == 0x52800000u) r.alignment = (w[0] >> 5) & 0xffff;
        }
    }
    if (r.alignment && !(r.alignment & (r.alignment - 1)) && r.base && r.size) {
        const uint32_t member = (r.size + r.alignment - 1) & (0u - r.alignment);
        const int64_t index = (int64_t)(int32_t)((uint32_t)r.elements * (uint32_t)(copy >> 4));
        r.address = (uint64_t)member * (uint64_t)index + r.base;
        const uint32_t n = r.size > (2u << 20) ? (2u << 20) : r.size;
        if (nvn_gpu_contiguous(r.address, n) >= n) r.ok = 1, snap_obj(r.address, n, SNAP_EMITTER_BUFFER, 2);
    }
    {   /* (the log: per record, the bound range and how many of its bytes are not zero) */
        uint32_t nz = 0;
        const uint8_t *hp = r.ok ? nvn_gpu_host(r.address) : NULL;
        for (uint32_t i = 0; hp && i < r.size && i < (2u << 20); i++) nz += hp[i] != 0;
        hos_log("model mirror: foliage bind at present %lld: %s \"%s\" object %#llx address %#llx (base %#llx, alignment fn %#llx: %#x) size %#x copy %u: %s, %u bytes not zero",
                (long long)hos_present_count, kind == 0 ? "ubo" : kind == 1 ? "header" : "list", r.name, (unsigned long long)obj,
                (unsigned long long)r.address, (unsigned long long)r.base, (unsigned long long)guest_of(r.align_fn), r.alignment, r.size, copy >> 4, r.ok ? "taken" : "not taken", nz);
    }
    snap_record(SNAP_FOL_BIND, &r, sizeof r);
    snap_obj(obj, 0x90, SNAP_FOL_BIND, 0);
}
/* (terrain: draw_deformable_model's record loop after the rebinds (0x804382fc; 0x804382f8 is a branch target): per drawn
   record where a bound slot's rebind node is null (the engine keeps the slot's last node: no rebind), the slot's
   frame state as the record's draw sees it. x27 the record, x26 its texture entry; per k (0, 2, 3, 6, 7, 8): the slot
   w[sp + 0xb0 / 0xb8 / 0xc0 / 0xbc / 0xe0 / 0xf8], the node [x27+0x28] / [x26 + 0x18 / 0x28 / 0x38 / 0x48 / 0x58], and
   for a slot 0..31 the frame's sampler w[sp+0x198+4 slot], node [sp+0x218+8 slot], texture [sp+0x318+8 slot] and that
   texture's id w[+0x90] (-1 none). Sent only when some slot is not -1 and its node is null) */
struct tera_keep {
    uint64_t record, entry;
    struct { int32_t slot, sampler; uint64_t node, frame_node, frame_texture; int32_t texture_id, pad; } k[6];
};
PATCH_AT(0x804382fc, word(0xd10123aa), before, none, mirror_tera_keep, x26, x27, sp) {
    if (!level() || !snap_on() || !x27) return;
    static const uint16_t slot_at[6] = {0xb0, 0xb8, 0xc0, 0xbc, 0xe0, 0xf8};
    struct tera_keep t;
    memset(&t, 0, sizeof t);
    t.record = x27, t.entry = x26;
    int any = 0;
    for (int i = 0; i < 6; i++) {
        int32_t sl = -1;
        sread(sp + slot_at[i], &sl, 4);
        t.k[i].slot = sl, t.k[i].sampler = -1, t.k[i].texture_id = -1;
        t.k[i].node = i == 0 ? rq(x27 + 0x28) : x26 ? rq(x26 + 0x18 + 0x10ull * (i - 1)) : 0;
        if (sl < 0 || sl >= 32) continue;
        sread(sp + 0x198 + 4ull * sl, &t.k[i].sampler, 4);
        t.k[i].frame_node = rq(sp + 0x218 + 8ull * sl), t.k[i].frame_texture = rq(sp + 0x318 + 8ull * sl);
        if (t.k[i].frame_texture) sread(t.k[i].frame_texture + 0x90, &t.k[i].texture_id, 4);
        any |= !t.k[i].node;
    }
    if (any) snap_record(SNAP_TERA_KEEP, &t, sizeof t);
}
PATCH_AT(0x80583170, word(0xd503237f), before, none, mirror_fol_bind_ubo, x1, x2, x4) { fol_bind(0, x1, x2, x4, 0); }
PATCH_AT(0x805848d0, word(0xd503237f), before, none, mirror_fol_bind_header, x1, x2, x3) { fol_bind(1, x1, x2, x3, 0); }
PATCH_AT(0x80585c40, word(0xd503237f), before, none, mirror_fol_bind_list, x1, x2, x3) {
    if (!x3 || !level() || !snap_on()) return;
    uint32_t cur = 0, cnt = 0;
    sread(x3 + 0x10, &cur, 4), sread(x3 + 0x18, &cnt, 4);
    const uint64_t blocks = rq(x3 + 0x20);
    if (blocks) fol_bind(2, x1, x2, blocks + 0x90ull * (cur < cnt ? cur : 0), x3);
}
/* ---- the gather queries (hr/port/foliage/README.md "The gather queries"): the query the dispatches pop
   (cull_grass_cut_dispatch at 0x80582c74 (x0, cbnz), vegetation_draw_list_dispatch at 0x82c22334 (x0, str x0,
   [sp, #0x30])) and the read-back at cull_gather_query_readback 0x82c1eff4 (x19 the query, w0 the list's word before
   the min with 0x400, stored into +0x38 next), at the compared present: struct gather_rec, the query's 0x40 bytes (state
   +8, the list +0x10: current +0x20, count +0x28, blocks +0x30, the read-back +0x38) and its blocks. The bound bytes are
   the SsboGatherQuery bind's (SNAP_FOL_BIND) */
struct gather_rec { uint64_t query; uint32_t where, raw; uint8_t bytes[0x40]; };
static void gather_seen(uint64_t q, uint32_t where, uint32_t raw) {
    if (!q || !level() || !snap_on()) return;
    struct gather_rec r = {q, where, raw, {0}};
    sread(q, r.bytes, sizeof r.bytes);
    snap_record(SNAP_GATHER_QUERY, &r, sizeof r);
    uint32_t n = 0;
    memcpy(&n, r.bytes + 0x28, 4);
    uint64_t blocks = 0;
    memcpy(&blocks, r.bytes + 0x30, 8);
    if (blocks && n && n <= 64) snap_obj(blocks, 0x90 * n, SNAP_GATHER_BLOCKS, 0);
}
PATCH_AT(0x82c22334, word(0xf9001be0), before, none, mirror_gather_pop_list, x0) { gather_seen(x0, 1, 0); }
PATCH_AT(0x82c1eff4, word(0x7110001f), before, none, mirror_gather_readback, x19, w0) { gather_seen(x19, 2, w0); }
static long long s_vfx_present = -1;
static void vfx_put(uint32_t *o, const void *v, uint32_t n) {
    if (*o + n > sizeof s_vfx_buf) return;
    memcpy(s_vfx_buf + *o, v, n), *o += n;
}
static void vfx_read(uint32_t *o, uint64_t a, uint32_t n) {
    if (*o + n > sizeof s_vfx_buf) return;
    if (!a || !sread(a, s_vfx_buf + *o, n)) memset(s_vfx_buf + *o, 0, n);
    *o += n;
}
static uint8_t vfx_byte(uint64_t a) {
    uint8_t b = 0;
    if (a) sread(a, &b, 1);
    return b;
}
PATCH_AT(0x8027ce80, word(0xd503237f), before, none, mirror_vfx_state, x0) {
    if (!level() || !hr.engine_block || !x0 || hos_present_count > dump_present() || hos_present_count + 4 < dump_present()) return;
    if (__atomic_exchange_n(&s_vfx_present, hos_present_count, __ATOMIC_ACQ_REL) == hos_present_count) return;
    const uint64_t sys = x0, M = g_84ea2ea8;
    uint32_t o = 0, ng = 0;
    vfx_read(&o, M ? M + 0x1370 : 0, 8), vfx_read(&o, M ? M + 0x1378 : 0, 4), vfx_read(&o, M ? M + 0x13ec : 0, 4);
    vfx_read(&o, M ? M + 0x1404 : 0, 4), vfx_read(&o, M ? M + 0x1408 : 0, 4);
    sread(sys + 0x28, &ng, 4);
    if (ng > 64) ng = 0;
    vfx_put(&o, &ng, 4);
    const uint64_t ges = rq(sys + 0x20), grs = rq(sys + 0x38);
    for (uint32_t g = 0; g < ng; g++) {
        int32_t r[2] = {0, 0};
        if (grs) sread(grs + 0xcull * g, r, 8);
        if (r[0] < 0 || r[1] < r[0] || r[1] - r[0] > 0x400) r[0] = r[1] = 0;
        vfx_put(&o, r, 8);
        const uint64_t arr = ges ? rq(ges + 0x18ull * g) : 0;
        for (int32_t i = r[0]; i < r[1]; i++) {
            const uint64_t e = arr ? rq(arr + 8ull * i) : 0;
            vfx_put(&o, &e, 8);
            if (!e) continue;
            vfx_read(&o, e, 0x380);
            if (snap_on()) snap_eset(e);
            const uint64_t so = rq(e + 0x50), ow = rq(e + 0x378);
            vfx_read(&o, so, 4);
            const uint8_t ready = ow ? vfx_byte(rq(ow + 0x48) ? rq(ow + 0x48) + 0x60 : 0) : 0;
            vfx_put(&o, &ready, 1);
            int32_t ne = 0;
            sread(e + 0x20, &ne, 4);
            if (ne < 0 || ne > 64) ne = 0;
            const uint64_t ems = rq(e + 0xf0);
            for (int32_t k = 0; k < ne; k++) {
                const uint64_t em = ems ? rq(ems + 8ull * k) : 0;
                vfx_put(&o, &em, 8);
                if (!em) continue;
                vfx_read(&o, em, 0xd8);
                if (snap_on()) snap_emitter(em);
                const uint64_t eo = rq(em + 0x88), eos = eo ? rq(eo + 0x30) : 0;
                const uint8_t er = eos ? vfx_byte(eos + 0x88) : 0;
                vfx_put(&o, &er, 1);
                int32_t nr = 0;
                sread(em + 0x58, &nr, 4);
                if (nr < 0 || nr > 16) nr = 0;
                const uint64_t rs = rq(em + 0x50);
                for (int32_t q = 0; q < nr; q++) {
                    const uint64_t rr = rs ? rq(rs + 8ull * q) : 0;
                    vfx_put(&o, &rr, 8);
                    if (!rr) continue;
                    vfx_read(&o, rr, 0x220);
                    vfx_read(&o, rq(rr + 0x1f0), 4), vfx_read(&o, rq(rr + 0x218), 4);
                }
            }
        }
    }
    hr.engine_block(0x21800, hos_present_count, s_vfx_buf, o);
}
/* ---- the effects' draw path at the compared present (hr/port/vfx; hr/vfx_port.cpp runs draw_method_dispatch on these):
   every draw_method_dispatch 0x8027c9e0 call (its 12 callers: the passes) as SNAP_VFX_CALL, its vfx_draw_method 0x8027c880
   call (the view parameters as vfx_view_param_finish left them and the list as std_sort left it) as SNAP_VFX_METHOD, the
   objects the port reads (mirror_vfx_walk; SNAP_VFX_OBJ, vtables and function pointers SNAP_VFX_CODE) and the engine
   outputs of the hooks (SNAP_VFX_OUT, SNAP_VFX_SORT) at their call sites. Records pair by the camera block CB (a stack
   address of the calling pass: the records of one call are the ones after its SNAP_VFX_CALL with the same CB) */
struct vfx_call {
    uint64_t mgr, gfx, groups, cb, gsys;   /* (gsys = [g_84e41668]) */
    uint32_t count, mask, last, pad;
    uint8_t cb_bytes[0xf8];
    int32_t group_words[32];
    uint64_t defaults;                     /* (*g_84eb3030: +0x13c the gsys eset cull's default radius) */
    uint64_t caller;                       /* (the return address in the calling pass: guest_of(x30)) */
};
struct vfx_method { uint64_t cb, sys, cmd8, mask, view; int32_t pass, core; uint32_t n, pad; uint8_t view_bytes[0x210]; };
struct vfx_out { uint64_t cb, a, b, value; uint32_t kind, pad; };
struct vfx_sort { uint64_t cb, renderer, emitter, buffer; int32_t count, pad; };
enum { VFX_OUT_READY = 3,   /* (1, 2: retired, the eset cull and the DrawPass) */ VFX_OUT_TYPE = 4, VFX_OUT_M348 = 5, VFX_OUT_M350 = 6,
       VFX_OUT_M370 = 7, VFX_OUT_M378 = 8, VFX_OUT_SWITCH_PARAM = 9, VFX_OUT_INDEX = 10 };
enum { kVfxCores = 6 };   /* (the manager's per-core arrays: +0x19b0 / +0x19e0 / +0x19f8 hold 6) */
static void vfx_code(uint64_t field, int code) {
    const uint64_t v = rq(field);
    const uint64_t r[2] = {field, v ? guest_of(code ? hos_code_ptr_as_guest(v) : v) : 0};
    snap_record(SNAP_VFX_CODE, r, sizeof r);
}
static int vfx_obj(uint64_t a, uint32_t n) { return a && n && snap_obj(a, n, SNAP_VFX_OBJ, 0); }
/* (a callback list {items, count}: the items and each object's vtable word) */
static void vfx_walk_list(uint64_t L) {
    int32_t n = 0;
    sread(L + 8, &n, 4);
    if (n <= 0 || n > 64) return;
    const uint64_t items = rq(L);
    if (!vfx_obj(items, 8u * n)) return;
    for (int32_t i = 0; i < n; i++) {
        const uint64_t o = rq(items + 8ull * i);
        if (vfx_obj(o, 8)) vfx_code(o, 0);
    }
}
/* (a primitive: 0x30 (vtable, sub count +8, index count +0xc, the index buffer object +0x10, the vertex buffer records
   [+0x20] 0x20 x w[+0x28])) */
static void vfx_walk_primitive(uint64_t p) {
    if (!vfx_obj(p, 0x30)) return;
    vfx_code(p, 0);
    int32_t n = 0;
    sread(p + 0x28, &n, 4);
    if (n > 0 && n <= 64) vfx_obj(rq(p + 0x20), 0x20u * n);
}
/* (a renderer's resource: 0x100; the particle resource (vtable 0x84895858) also its variation records [+0x40] 0x108 x
   (the largest index of +0x08..+0x3f) + 1, each record's shader [+0] 0x10, vertex buffer binds [+0x38] 0x28 x w[+0x40],
   texture slots [+0xa0] 2 x w[+0xc0], textures [+0xb8] 0x40 x w[+0xc0]; the particle buffer slots [+0x58] 8 x the same
   count, the primitive [+0x70], the blend states [+0x80] 8 x b[+0xa5]) */
static void vfx_walk_resource(uint64_t res) {
    if (!vfx_obj(res, 0x100)) return;
    vfx_code(res, 0);
    if (guest_of(rq(res)) != 0x84895858) return;
    int8_t idx[0x38];
    if (!sread(res + 8, idx, sizeof idx)) return;
    int nv = 0;
    for (int i = 0; i < 0x38; i++) if (idx[i] + 1 > nv) nv = idx[i] + 1;
    const uint64_t recs = rq(res + 0x40);
    /* (each record an index byte names, on its own: the bytes past the used selectors can name records that are not
       variation records, or past readable memory; the host takes the records it finds) */
    uint8_t named[128] = {0};
    for (int i = 0; i < 0x38; i++) if (idx[i] >= 0) named[idx[i]] = 1;
    if (recs)
        for (int v = 0; v < nv; v++) {
            const uint64_t R = recs + 0x108ull * v;
            if (!named[v] || !vfx_obj(R, 0x108)) continue;
            vfx_obj(rq(R), 0x10);
            int32_t nb = 0, nt = 0;
            sread(R + 0x40, &nb, 4), sread(R + 0xc0, &nt, 4);
            if (nb > 0 && nb <= 64) vfx_obj(rq(R + 0x38), 0x28u * nb);
            if (nt > 0 && nt <= 64) vfx_obj(rq(R + 0xa0), 2u * nt), vfx_obj(rq(R + 0xb8), 0x40u * nt);
        }
    {   /* (the particle buffer slots [+0x58], 8 bytes per variation: the named ones, on their own as the records) */
        const uint64_t ps = rq(res + 0x58);
        for (int v = 0; v < nv && ps; v++) if (named[v]) vfx_obj(ps + 8ull * v, 8);
    }
    vfx_walk_primitive(rq(res + 0x70));
    uint8_t nbs = 0;
    sread(res + 0xa5, &nbs, 1);
    if (nbs) vfx_obj(rq(res + 0x80), 8u * nbs);
}
/* (a renderer: 0x220, its module array [+0x30] 8 x (the largest index of the 13 lists) + 1 and each module's vtable
   word, the lists' index bytes [+0x50 + 0x18 k] x w[+0x58 + 0x18 k], the resource [+0x190], the words [[+0x1f0]] and
   [[+0x218]] and [[+0x200]] (the follow type, f_81291390), the primitive [+0x1f8]) */
static void vfx_walk_renderer(uint64_t r) {
    if (!vfx_obj(r, 0x220)) return;
    vfx_code(r, 0);
    int nm = 0;
    for (int k = 0; k < 13; k++) {
        int32_t n = 0;
        sread(r + 0x58 + 0x18ull * k, &n, 4);
        if (n <= 0 || n > 64) continue;
        const uint64_t ix = rq(r + 0x50 + 0x18ull * k);
        uint8_t b[64];
        if (!vfx_obj(ix, (uint32_t)n) || !sread(ix, b, (uint32_t)n)) continue;
        for (int i = 0; i < n; i++) if (b[i] + 1 > nm) nm = b[i] + 1;
    }
    const uint64_t mods = rq(r + 0x30);
    if (nm && vfx_obj(mods, 8u * nm))
        for (int i = 0; i < nm; i++) {
            const uint64_t m = rq(mods + 8ull * i);
            if (vfx_obj(m, 8)) vfx_code(m, 0);
        }
    vfx_walk_resource(rq(r + 0x190));
    vfx_obj(rq(r + 0x1f0), 4), vfx_obj(rq(r + 0x218), 4), vfx_obj(rq(r + 0x200), 4);
    vfx_walk_primitive(rq(r + 0x1f8));
}
/* (an emitter: 0xc00 (its buffers +0x1b8 / +0x288 / +0x2e0 / +0x4f0 inline), its owner [+0x88] 0x158 (the ring buffer
   +0xc8 inline) and the owner's state [[+0x88]+0x30] 0x90, the renderers [+0x50] 8 x w[+0x58]; the translation's
   vectors [+0x558] / [+0x560] 0xc each (f_8003c3e0, vfx_gsys_renderer_pass_switch); the scale and rotation vectors
   [+0x530] / [+0x538] / [+0x540] 0xc each (f_8003d210, vfx_emitter_rotation: the particle matrix f_81291390); when
   one of its renderers sorts ([[r+0x218]] != 0), the particles' storage vfx_particle_sort_runs and f_81291390 read: the
   attribute records [+0x1f8] q[+0x208] (the stride) x n, the life slots [+0x970] 8 x n and the CPU slots [+0x988]
   0x34 x n, n the larger of the ring's record count w[+0x7c] (the sort's records, newest first from the head
   w[+0xc8]) and the live count w[+0xd0] (f_81291390's particle index)) */
static void vfx_walk_emitter(uint64_t em) {
    if (!vfx_obj(em, 0xc00)) return;
    vfx_obj(rq(em + 0x558), 0xc), vfx_obj(rq(em + 0x560), 0xc);
    vfx_obj(rq(em + 0x530), 0xc), vfx_obj(rq(em + 0x538), 0xc), vfx_obj(rq(em + 0x540), 0xc);
    const uint64_t eo = rq(em + 0x88);
    if (vfx_obj(eo, 0x158)) vfx_obj(rq(eo + 0x30), 0x90);
    int32_t nr = 0;
    sread(em + 0x58, &nr, 4);
    const uint64_t rs = rq(em + 0x50);
    if (nr <= 0 || nr > 16 || !vfx_obj(rs, 8u * nr)) return;
    int sorted = 0;
    for (int32_t q = 0; q < nr; q++) {
        const uint64_t r = rq(rs + 8ull * q);
        vfx_walk_renderer(r);
        uint32_t kind = 0;
        if (r && rq(r + 0x218) && sread(rq(r + 0x218), &kind, 4) && kind) sorted = 1;
    }
    if (!sorted) return;
    int32_t capacity = 0, live = 0;
    sread(em + 0x7c, &capacity, 4), sread(em + 0xd0, &live, 4);
    const int32_t n = capacity > live ? capacity : live;
    if (n <= 0 || n > 0x100000) return;
    const uint64_t stride = rq(em + 0x208);
    if (stride && stride <= (8u << 20) / (uint32_t)n) vfx_obj(rq(em + 0x1f8), (uint32_t)(stride * (uint32_t)n));
    vfx_obj(rq(em + 0x970), 8u * (uint32_t)n), vfx_obj(rq(em + 0x988), 0x34u * (uint32_t)n);
}
/* (an emitter set: 0x388 (the ring buffer +0x1d8 inline), [+0x50] 4, the owner [+0x378] 0x178 (the ring buffer +0xe8
   inline) and its state [[+0x378]+0x48] 0x68, the emitters [+0xf0] 8 x w[+0x20]; vfx_gsys_eset_cull's [+0x108] 4,
   [+0x110] 0xc, [+0x380] 0xc) */
static void vfx_walk_eset(uint64_t e) {
    if (!vfx_obj(e, 0x388)) return;
    vfx_obj(rq(e + 0x108), 4), vfx_obj(rq(e + 0x110), 0xc), vfx_obj(rq(e + 0x380), 0xc);
    vfx_obj(rq(e + 0x50), 4);
    const uint64_t ow = rq(e + 0x378);
    if (vfx_obj(ow, 0x178)) vfx_obj(rq(ow + 0x48), 0x68);
    int32_t ne = 0;
    sread(e + 0x20, &ne, 4);
    const uint64_t ems = rq(e + 0xf0);
    if (ne <= 0 || ne > 64 || !vfx_obj(ems, 8u * ne)) return;
    for (int32_t k = 0; k < ne; k++) vfx_walk_emitter(rq(ems + 8ull * k));
}
/* (the manager 0x1a00 and its function [+0x1380]; the system [mgr+0x1030] 0x22d8: its function words +0x930 / +0x950 /
   +0x958 and the per-DrawPass functions +0x80 + 0x10 k, the group tables [+0x20] 0x18 x w[+0x28] (each group's eset
   array 8 x its range's end) and [+0x38] 0xc x w[+0x28], the per-core tables (kVfxCores): [+0x50] 0x18 each and the
   entry vector of each, [+0x718] 0x1d0, [+0x748] 0x18 and each first pointer's 8 x (w[+0x708] + 1) words, [+0x760]
   0x10, [+0x900] / [+0x918] 8; the 16 callback lists; every eset of every group range) */
static long long s_vfx_walk_present = -1;
static void vfx_walk(uint64_t mgr) {
    if (__atomic_exchange_n(&s_vfx_walk_present, hos_present_count, __ATOMIC_ACQ_REL) == hos_present_count) return;
    if (!vfx_obj(mgr, 0x1a00)) return;
    vfx_code(mgr + 0x1380, 1);
    const uint64_t sys = rq(mgr + 0x1030);
    if (!vfx_obj(sys, 0x22d8)) return;
    vfx_code(sys + 0x930, 1), vfx_code(sys + 0x950, 1), vfx_code(sys + 0x958, 1);
    for (int k = 0; k < 0x40; k++) if (rq(sys + 0x80 + 0x10ull * k)) vfx_code(sys + 0x80 + 0x10ull * k, 1);
    static const uint16_t lists[] = {0x9a0, 0xc58, 0xc70, 0xc88, 0xca0, 0xcb8, 0xcd0, 0xce8, 0xd00, 0xdd8, 0xdf0, 0xe08, 0xe20};
    for (unsigned i = 0; i < sizeof lists / sizeof lists[0]; i++) vfx_walk_list(sys + lists[i]);
    const uint64_t dl = rq(sys + 0x50);
    if (vfx_obj(dl, 0x18u * kVfxCores))
        for (int c = 0; c < kVfxCores; c++) vfx_obj(rq(dl + 0x18ull * c), 0x18);
    vfx_obj(rq(sys + 0x718), 0x1d0u * kVfxCores), vfx_obj(rq(sys + 0x760), 0x10u * kVfxCores);
    vfx_obj(rq(sys + 0x900), 8u * kVfxCores), vfx_obj(rq(sys + 0x918), 8u * kVfxCores);
    int32_t s708 = 0;
    sread(sys + 0x708, &s708, 4);
    const uint64_t t748 = rq(sys + 0x748);
    if (s708 >= 0 && s708 < 4096 && vfx_obj(t748, 0x18u * kVfxCores))
        for (int c = 0; c < kVfxCores; c++) vfx_obj(rq(t748 + 0x18ull * c), 8u * (uint32_t)(s708 + 1));
    int32_t ng = 0;
    sread(sys + 0x28, &ng, 4);
    if (ng <= 0 || ng > 64) return;
    const uint64_t ges = rq(sys + 0x20), grs = rq(sys + 0x38);
    if (!vfx_obj(ges, 0x18u * ng) || !vfx_obj(grs, 0xcu * ng)) return;
    for (int32_t g = 0; g < ng; g++) {
        int32_t r[2] = {0, 0};
        sread(grs + 0xcull * g, r, 8);
        if (r[1] <= 0 || r[1] > 0x400) continue;
        const uint64_t arr = rq(ges + 0x18ull * g);
        if (!vfx_obj(arr, 8u * r[1])) continue;
        for (int32_t i = r[0] < 0 ? 0 : r[0]; i < r[1]; i++) vfx_walk_eset(rq(arr + 8ull * i));
    }
}
/* (the effects' draws on hr (hr/vfx_draw.cpp): what the NVN calls of a draw_method_dispatch call at the compared present
   bind, taken at the engine's call sites (bind_hooks.h names them) while s_vfx_in is set (from mirror_vfx_dispatch to
   the dispatch's retab 0x8027cd50, per thread): the program (nvn_prog, each stage's control section 0xd8 and its code
   area to the control's end word +0x44, read through its GPU address), the state objects (the NVN layer's packed
   layouts, renderer/api/rx_nvn.h), the vertex states, the vertex and index buffers' bytes (GPU addresses, tagged
   SNAP_EMITTER_BUFFER as the bound uniform / storage ranges are), the blend colour, and each texture / sampler id's
   registration (the back end's pool: rx_direct()->pool_texture / pool_sampler) as SNAP_VFX_TEXDESC records) */
static void vfx_out(uint64_t cb, uint32_t kind, uint64_t a, uint64_t b, uint64_t value);
static _Thread_local int s_vfx_in;
static int vfx_in(void) { return s_vfx_in && snap_on(); }
struct vfx_texdesc { uint32_t kind, id; uint32_t words[10]; uint8_t sampler[0x30]; char name[128]; };   /* kind 1 texture, 2 sampler */
static uint8_t s_vfx_desc_seen[2][0x10000 / 8];
static long long s_vfx_desc_present = -1;
static void vfx_desc(uint32_t kind, uint32_t id) {
    if (id >= 0x10000 || kind < 1 || kind > 2) return;
    if (s_vfx_desc_present != hos_present_count) memset(s_vfx_desc_seen, 0, sizeof s_vfx_desc_seen), s_vfx_desc_present = hos_present_count;
    uint8_t *b = &s_vfx_desc_seen[kind - 1][id >> 3];
    if (*b & (1u << (id & 7))) return;
    *b |= (uint8_t)(1u << (id & 7));
    const gpu_fns *g = rx_direct();
    if (!g) return;
    struct vfx_texdesc d;
    memset(&d, 0, sizeof d);
    d.kind = kind, d.id = id;
    const int ok = kind == 1 ? g->pool_texture((int)id, d.name, sizeof d.name, d.words) : g->pool_sampler((int)id, d.sampler);
    if (ok) snap_record(SNAP_VFX_TEXDESC, &d, sizeof d);
}
static void vfx_gpu(uint64_t a, uint64_t n) {
    if (!a || !n) return;
    if (n > (4u << 20)) n = 4u << 20;
    if (nvn_gpu_contiguous(a, n) >= n) snap_obj(a, (uint32_t)n, SNAP_EMITTER_BUFFER, 2);
}
/* (the program object and per stage its control section and code; snap_obj's 0 for a range already taken (the walk can
   take the object first) does not stop the stages) */
static void vfx_program(uint64_t p) {
    vfx_obj(p, (uint32_t)sizeof(nvn_prog));
    nvn_prog pr;
    if (!sread(p, &pr, sizeof pr) || pr.nstage > 6) return;
    for (uint32_t i = 0; i < pr.nstage; i++) {
        uint32_t end = 0;
        vfx_obj(pr.sd[i].control, 0xd8);
        if (!sread(pr.sd[i].control + 0x44, &end, 4) || !end || end > (1u << 20)) continue;
        vfx_gpu(pr.sd[i].data, end);
    }
}
PATCH_AT(0x8027cd50, word(0xd65f0fff), before, none, mirror_vfx_dispatch_exit) { s_vfx_in = 0; }
/* ---- W1, the light clusters: view_frustum_cluster_dispatch 0x80295f30's inputs at pass_compute_242 0x80664d00's call
   (0x80664fbc, x0 = the cluster object C = view + 0x3160), game-logic state only (hr ports the header writer f_800759b0
   and the dispatch, hr/port/render/view_frustum_cluster_*.h): C's CPU state (0x600: the frustum copy, grid sizes,
   flags, the gather's depth range), the blocks [C+0x420] (ClusterData) and [C+0x428] (EnvObjBoundingData) as objects
   (their sizes), the per-type light counters [C+0x5e0] x w[C+0x5d8], and the light gather's records (f_80366e00 /
   f_80366a20 write them on the CPU): the index list's current copy (CPU [C+0x4d0], the +0x4b8 block's member size), and
   with the env manager E = [C+0x428] - 0x1c8c0 (dynres_a 0x8034eae8..0x8034eaf4 stores E+0x1c8c0 there) its count
   w[E+0x1c828], the bounding records (CPU [E+0x1c820], 0x50 each) and the eod records (CPU [E+0x1c818]: 0x10 header,
   0x60 each). The occlusion depth block ([C+0x5e8] + 0x2bb0 + 0x90 b[[C+0x5e8]+0x13], when [C+0x5e8]) is the previous
   frame's (history): its current copy's bytes through its GPU address (the copy address as ubo_object_bind 0x80296c30
   computes it). Check value (not hr's input): ClusterData's current copy at the dump present, read through its GPU
   address at the next present's call (the GPU done with the dump present's), into cluster_engine.bin in the run folder */
struct cluster_rec {
    uint64_t obj;
    uint8_t object[0x600];
    uint8_t cluster_data[0x90], bounding[0x90];
    uint32_t counters[16];
    uint32_t records, index_bytes, occlusion_bytes, eod_capacity;
};
static uint64_t ubo_copy_address(uint64_t o, uint32_t *size) {   /* (ubo_object_bind's: base + aligned size x (count x copy)) */
    uint8_t b[0x90];
    if (!o || !sread(o, b, sizeof b)) return 0;
    uint64_t vt, base;
    uint32_t sz, align = 0x100, salign;
    uint16_t count;
    memcpy(&vt, b, 8), memcpy(&sz, b + 0x40, 4), memcpy(&count, b + 0x48, 2), memcpy(&base, b + 0x80, 8), memcpy(&salign, b + 0x88, 4);
    if (a64_guest_of(rq(vt + 0x28)) == 0x80365940) align = salign;   /* (ssb_alignment_get: [obj+0x88]; the slot holds a host code pointer) */
    if (!align) return 0;
    *size = sz;
    return base + (uint64_t)((sz + align - 1) & ~(align - 1)) * ((uint64_t)count * (b[0x4a] >> 4));
}
static uint64_t s_cluster_check_gpu;
static uint32_t s_cluster_check_size;
static long long s_cluster_check_present = -1;
static uint8_t s_cluster_buf[sizeof(struct cluster_rec) + 0x1000 + 0x400 * 0x50 + 0x10 + 0x400 * 0x60 + 0x10000];
/* W3, pass_occlusion_depth 0x802ad740's game-logic inputs (hr/port/render/occlusion_depth.h), one record per call
   (SNAP_OCCLUSION): at its entry (0x802ad764, x0 = the DepthBufferEx DBX) its fields and blocks; at f_80684a40's entry
   (0x80684a40, called from the pass's callback: x0 = Q, x2 the view element, w3 the colour flag) the query set
   S = [Q+0x48]; the record sent after the callback returns (0x802adbe4). The blocks' bytes are their current copies
   through their GPU addresses (as ubo_object_bind 0x80296c30 computes them): DBX+0x2a98 (AglDepthBufferExView, written
   on the CPU by depth_grid_camera_write), DBX+0x2b20 (AglDepthBufferExWork) and the slot DBX+0x2bb0 + 0x90 b[DBX+0x14]
   (AglOcclusionDepthData): the GPU's, of earlier frames (history: their writer pass_occlusion_grid_gather 0x8067d890
   runs later in the frame); the query set's S+0x18 (all members of the copy) and the view block [S+0xa8] + 0xa0 v + 0x18.
   Each object's vtable slots +0x28 / +0x50 as guest addresses (a64_guest_of). */
struct occlusion_uobj {
    uint8_t bytes[0x90];
    uint64_t align_fn, bind_fn;   /* the vtable's +0x28 / +0x50 as guest addresses */
    uint32_t copy_bytes, pad;
};
struct occlusion_query_rec {
    uint64_t test, program, draw, report;   /* vfuncs +0x28, +0x30, +0x40 (guest); address(O+0x50) */
    uint16_t c, mask;                       /* +0xc, +0x12 */
    uint8_t f, kind, pad[2];                /* +0xf, +0x10 */
    uint32_t marks;                         /* +0x18 */
};
struct occlusion_rec {
    uint64_t dbx;
    uint8_t head[0x18];                     /* DBX+0x00..+0x17 */
    uint32_t grid_x, grid_y;                /* +0x37bc, +0x37c0 */
    int32_t viewport_mode;                  /* [[g_84cb4c38]] */
    uint32_t have_queries;
    struct occlusion_uobj view, work, slot; /* +0x2a98, +0x2b20, +0x2bb0 + 0x90 b[+0x14] */
    uint32_t q_flags, q_count, q_views;     /* w[S], w[S+8], w[S+0xa0] */
    float point_size;                       /* f[S+0xb0] */
    uint8_t q_view, q_colour, pad[2];       /* b[view element + 8], the colour flag */
    uint32_t pad2;
    struct occlusion_uobj objects, view_block;   /* S+0x18, [S+0xa8] + 0xa0 v + 0x18 */
    /* then q_count x struct occlusion_query_rec, then the copies' bytes in the order view, work, slot, objects, view_block */
};
static uint8_t s_occ_buf[sizeof(struct occlusion_rec) + 0x200 * sizeof(struct occlusion_query_rec) + 0x40000];
static uint8_t s_occ_bytes[5][0x10000];
static int s_occ_pending;
static void occ_uobj(uint64_t o, struct occlusion_uobj *u, uint8_t *bytes, uint32_t members) {   /* (members 0: one member's size) */
    memset(u, 0, sizeof *u);
    if (!o || !sread(o, u->bytes, sizeof u->bytes)) return;
    const uint64_t vt = rq(o);
    u->align_fn = a64_guest_of(rq(vt + 0x28)), u->bind_fn = a64_guest_of(rq(vt + 0x50));
    uint32_t size = 0;
    const uint64_t g = ubo_copy_address(o, &size);
    uint16_t count = 1;
    memcpy(&count, u->bytes + 0x48, 2);
    uint32_t align = 0x100, salign = 0;
    memcpy(&salign, u->bytes + 0x88, 4);
    if (u->align_fn == 0x80365940) align = salign;
    uint64_t n = size;
    if (members && align) n = (uint64_t)((size + align - 1) & ~(align - 1)) * (members < count ? members : count);
    if (g && n && n <= sizeof s_occ_bytes[0] && nvn_gpu_read(g, bytes, n)) u->copy_bytes = (uint32_t)n;
}
PATCH_AT(0x802ad764, word(0xb977bc08), before, none, mirror_occlusion_inputs, x0) {
    s_occ_pending = 0;
    if (!level() || !x0 || !snap_on()) return;
    struct occlusion_rec *r = (struct occlusion_rec *)s_occ_buf;
    memset(r, 0, sizeof *r);
    r->dbx = x0;
    if (!sread(x0, r->head, sizeof r->head)) return;
    sread(x0 + 0x37bc, &r->grid_x, 4), sread(x0 + 0x37c0, &r->grid_y, 4);
    memcpy(&r->viewport_mode, &g_84e9f6b8, 4);
    occ_uobj(x0 + 0x2a98, &r->view, s_occ_bytes[0], 0);
    occ_uobj(x0 + 0x2b20, &r->work, s_occ_bytes[1], 0);
    occ_uobj(x0 + 0x2bb0 + 0x90ull * r->head[0x14], &r->slot, s_occ_bytes[2], 0);
    s_occ_pending = 1;
}
PATCH_AT(0x80684a40, word(0xf9402408), before, none, mirror_occlusion_queries, x0, x2, x3) {
    if (!s_occ_pending) return;
    struct occlusion_rec *r = (struct occlusion_rec *)s_occ_buf;
    const uint64_t S = rq(x0 + 0x48);
    if (!S) return;
    r->have_queries = 1;
    sread(S, &r->q_flags, 4), sread(S + 8, &r->q_count, 4), sread(S + 0xa0, &r->q_views, 4), sread(S + 0xb0, &r->point_size, 4);
    sread(x2 + 8, &r->q_view, 1);
    r->q_colour = (uint8_t)(x3 & 1);
    if (r->q_count > 0x200) r->q_count = 0x200;
    occ_uobj(S + 0x18, &r->objects, s_occ_bytes[3], r->q_count);   /* (the first q_count members: element i per object) */
    const uint32_t v = r->q_view < r->q_views ? r->q_view : 0;
    occ_uobj(rq(S + 0xa8) + 0xa0ull * v + 0x18, &r->view_block, s_occ_bytes[4], 0);
    struct occlusion_query_rec *q = (struct occlusion_query_rec *)(s_occ_buf + sizeof *r);
    const uint64_t arr = rq(S + 0x10);
    for (uint32_t i = 0; i < r->q_count; i++) {
        const uint64_t o = rq(arr + 8ull * i), vt = rq(o);
        memset(&q[i], 0, sizeof q[i]);
        q[i].test = a64_guest_of(rq(vt + 0x28)), q[i].program = a64_guest_of(rq(vt + 0x30)), q[i].draw = a64_guest_of(rq(vt + 0x40));
        sread(o + 0xc, &q[i].c, 2), sread(o + 0x12, &q[i].mask, 2), sread(o + 0xf, &q[i].f, 1), sread(o + 0x10, &q[i].kind, 1), sread(o + 0x18, &q[i].marks, 4);
        q[i].report = rq(o + 0x50 + 0x10);   /* (nvnBufferGetAddress(O+0x50): the NVN buffer object's +0x10, its GPU address) */
    }
}
PATCH_AT(0x802adbe4, word(0xb9411a68), before, none, mirror_occlusion_send) {
    if (!s_occ_pending) return;
    s_occ_pending = 0;
    struct occlusion_rec *r = (struct occlusion_rec *)s_occ_buf;
    uint8_t *p = s_occ_buf + sizeof *r + (r->have_queries ? r->q_count * sizeof(struct occlusion_query_rec) : 0);
    const struct occlusion_uobj *u[5] = {&r->view, &r->work, &r->slot, &r->objects, &r->view_block};
    for (int k = 0; k < 5; k++)
        if (u[k]->copy_bytes) memcpy(p, s_occ_bytes[k], u[k]->copy_bytes), p += u[k]->copy_bytes;
    snap_record(SNAP_OCCLUSION, s_occ_buf, (uint32_t)(p - s_occ_buf));
}
/* W4, the camera alpha renderer (SNAP_CAMERA_ALPHA): at f_80291fc0's call in pass_vegetation_compute (0x80291670: x0 = X =
   [ctx+0xaf8], w2 = the view index) X's fields, the view element V = [X+0x38] + 0xa0 v (v < w[X+0x30], else 0): its
   uniform object V+0x10 and size V+0x98 / +0x9c; the result block X+0x90; the depth items [X+0x60] (w[X+0x58]) then the
   colour items [X+0x70] (w[X+0x68]): each item's +8 / +0xc and its uniform object +0x10; [[g_84cb4c38]] and
   w[[g_84ca2d60]+0x9cc]. The blocks' bytes are their current copies (one member), in the order view, results, items. */
struct camalpha_item {
    uint32_t mode, shape;                   /* item+8, +0xc */
    struct occlusion_uobj block;            /* item+0x10 */
};
struct camalpha_rec {
    uint64_t x;
    uint32_t flags, views, depth_count, colour_count;   /* X+0x28, +0x30, +0x58, +0x68 */
    uint32_t view, width, height;           /* w2, V+0x98, V+0x9c */
    int32_t viewport_mode;                  /* [[g_84cb4c38]] */
    uint32_t barrier_flags, pad;            /* w[[g_84ca2d60]+0x9cc] */
    struct occlusion_uobj view_block, results;   /* V+0x10, X+0x90 */
    /* then (depth_count + colour_count) x struct camalpha_item, then the copies' bytes */
};
static uint8_t s_ca_buf[sizeof(struct camalpha_rec) + 0x200 * sizeof(struct camalpha_item) + 0x80000];
static uint8_t s_ca_bytes[0x10000];
PATCH_AT(0x80291670, word(0x94000254), before, none, mirror_camera_alpha, x0, x2) {
    if (!level() || !x0 || !snap_on()) return;
    struct camalpha_rec *r = (struct camalpha_rec *)s_ca_buf;
    memset(r, 0, sizeof *r);
    r->x = x0, r->view = (uint32_t)x2;
    sread(x0 + 0x28, &r->flags, 4), sread(x0 + 0x30, &r->views, 4), sread(x0 + 0x58, &r->depth_count, 4), sread(x0 + 0x68, &r->colour_count, 4);
    if (r->depth_count > 0x100) r->depth_count = 0x100;
    if (r->colour_count > 0x100) r->colour_count = 0x100;
    memcpy(&r->viewport_mode, &g_84e9f6b8, 4);
    sread((uint64_t)&g_84e9fca8 + 0x9cc, &r->barrier_flags, 4);
    const uint64_t V = rq(x0 + 0x38) + 0xa0ull * (r->view < r->views ? r->view : 0);
    sread(V + 0x98, &r->width, 4), sread(V + 0x9c, &r->height, 4);
    struct camalpha_item *it = (struct camalpha_item *)(s_ca_buf + sizeof *r);
    const uint32_t n = r->depth_count + r->colour_count;
    uint8_t *p = s_ca_buf + sizeof *r + n * sizeof *it;
    const uint8_t *end = s_ca_buf + sizeof s_ca_buf;
    occ_uobj(V + 0x10, &r->view_block, s_ca_bytes, 0);
    if (r->view_block.copy_bytes && p + r->view_block.copy_bytes <= end) memcpy(p, s_ca_bytes, r->view_block.copy_bytes), p += r->view_block.copy_bytes;
    else r->view_block.copy_bytes = 0;
    occ_uobj(x0 + 0x90, &r->results, s_ca_bytes, 0);
    if (r->results.copy_bytes && p + r->results.copy_bytes <= end) memcpy(p, s_ca_bytes, r->results.copy_bytes), p += r->results.copy_bytes;
    else r->results.copy_bytes = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint64_t E = rq((i < r->depth_count ? rq(x0 + 0x60) + 8ull * i : rq(x0 + 0x70) + 8ull * (i - r->depth_count)));
        memset(&it[i], 0, sizeof it[i]);
        if (!E) continue;
        sread(E + 8, &it[i].mode, 4), sread(E + 0xc, &it[i].shape, 4);
        occ_uobj(E + 0x10, &it[i].block, s_ca_bytes, 0);
        if (it[i].block.copy_bytes && p + it[i].block.copy_bytes <= end) memcpy(p, s_ca_bytes, it[i].block.copy_bytes), p += it[i].block.copy_bytes;
        else it[i].block.copy_bytes = 0;
    }
    snap_record(SNAP_CAMERA_ALPHA, s_ca_buf, (uint32_t)(p - s_ca_buf));
}
/* W6, the env cube capture (SNAP_ENV_CUBE): the memory hr/port/render/env_cube_capture.h reads, as segments {u64 address,
   u32 size, u32 0, the bytes padded to 8} after a header {u32 kind, u32 segments, u64 a, u64 b}. Kind 0 at
   pass_env_cube_capture_gate's entry (0x80288be0: a = S (x0), b = V (x2)); kind 1 after its query call (0x80288c7c: a = the
   result x0, its +0x40..+0x4f). Pointers are kept as the game holds them: a segment reached through a pointer sits at the
   pointer's value (heap and relocated image addresses alike); what the code addresses directly (the GOT slots and the
   image's constants) sits at its guest address. The projection class's vtable slots +0x58 / +0x60 hold guest code addresses
   (view/projection.h compares them). */
enum { kEcBuf = 0x80000 };
static uint8_t s_ec_buf[kEcBuf];
static uint32_t s_ec_used, s_ec_nseg;
static void ec_begin(uint32_t kind, uint64_t a, uint64_t b) {
    memset(s_ec_buf, 0, 24);
    memcpy(s_ec_buf, &kind, 4), memcpy(s_ec_buf + 8, &a, 8), memcpy(s_ec_buf + 16, &b, 8);
    s_ec_used = 24, s_ec_nseg = 0;
}
/* (n bytes read at src, kept at address at; 0 when unreadable or the buffer is full) */
static int ec_seg_from(uint64_t at, uint64_t src, uint32_t n) {
    if (!at || !src || !n) return 0;
    const uint32_t need = 16 + ((n + 7) & ~7u);
    if (s_ec_used + need > kEcBuf) return 0;
    uint8_t *e = s_ec_buf + s_ec_used;
    for (uint32_t k = 0, o = 24; k < s_ec_nseg; k++) {   /* (a segment taken before: kept once) */
        uint64_t a;
        uint32_t m;
        memcpy(&a, s_ec_buf + o, 8), memcpy(&m, s_ec_buf + o + 8, 4);
        if (a == at && m == n) return 1;
        o += 16 + ((m + 7) & ~7u);
    }
    memset(e, 0, need);
    if (!sread(src, e + 16, n)) return 0;
    memcpy(e, &at, 8), memcpy(e + 8, &n, 4);
    s_ec_used += need, s_ec_nseg++;
    return 1;
}
static int ec_seg(uint64_t a, uint32_t n) { return ec_seg_from(a, a, n); }
/* (n bytes of CPU-mapped GPU memory at a (snap_cpu_map_read), kept at a; 0 when unreadable or the buffer is full) */
static int ec_seg_cpu(uint64_t a, uint32_t n) {
    if (!a || !n) return 0;
    const uint32_t need = 16 + ((n + 7) & ~7u);
    if (s_ec_used + need > kEcBuf) return 0;
    uint8_t *e = s_ec_buf + s_ec_used;
    memset(e, 0, need);
    if (!snap_cpu_map_read(a, e + 16, n)) return 0;
    memcpy(e, &a, 8), memcpy(e + 8, &n, 4);
    s_ec_used += need, s_ec_nseg++;
    return 1;
}
/* (an image address the code reads directly: kept at its guest address; returns the word there, 0 when n < 8) */
static uint64_t ec_img(uint64_t guest, uint32_t n) {
    ec_seg_from(guest, hos_img_addr(guest), n);
    return n >= 8 ? rq(hos_img_addr(guest)) : 0;
}
/* (a code pointer slot: kept at at with its function's guest code address) */
static void ec_code(uint64_t at, uint64_t src) {
    if (!at || !src || s_ec_used + 24 > kEcBuf) return;
    const uint64_t f = a64_guest_of(rq(src));
    const uint32_t n = 8;
    uint8_t *e = s_ec_buf + s_ec_used;
    memset(e, 0, 24), memcpy(e, &at, 8), memcpy(e + 8, &n, 4), memcpy(e + 16, &f, 8);
    s_ec_used += 24, s_ec_nseg++;
}
static void ec_end(void) {
    memcpy(s_ec_buf + 4, &s_ec_nseg, 4);
    snap_record(SNAP_ENV_CUBE, s_ec_buf, s_ec_used);
}
PATCH_AT(0x80288be0, word(0xd503237f), before, none, mirror_env_cube_gate, x0, x2) {
    if (!level() || !x0 || !x2 || !snap_on()) return;
    const uint64_t S = x0, V = x2;
    ec_begin(0, S, V);
    ec_seg(V + 0x54d8, 8), ec_seg(V + 0x5f0, 8), ec_seg(V + 8, 8);
    ec_seg(S, 0x1f8);
    const uint64_t s8 = rq(S + 8), O = rq(V + 0x5f0), M = rq(S + 0x1f0);
    if (s8) ec_seg(s8 + 0x540, 8);
    if (O) {   /* (the query object Q: [O+0x1f0] + 8, else [O+0x78], else [g_84cb5840]; Q's vtable slot 0) */
        ec_seg(O + 0x78, 8), ec_seg(O + 0x88, 8), ec_seg(O + 0x1f0, 8);
        const uint64_t q1 = rq(O + 0x1f0), q2 = rq(O + 0x78), qd = ec_img(0x84cb5840, 8);
        const uint64_t qs[3] = {q1 ? q1 + 8 : 0, q2, qd};
        for (int k = 0; k < 3; k++)
            if (qs[k] && ec_seg(qs[k], 8)) ec_code(rq(qs[k]), rq(qs[k]));
    }
    {
        const uint64_t key = ec_img(0x84c9e7e8, 8);
        if (key) ec_seg(key, 8);
    }
    /* (the image's constants and GOT slots the port reads, and what the slots point to) */
    ec_img(0x84ea18c0, 6 * 0x24), ec_img(0x83f47b44, 21 * 0x100), ec_img(0x84c20238, 8 * 16);
    const uint64_t ld = ec_img(0x84ea1ba8, 8);
    if (ld && ec_seg(ld + 0x40, 8) && rq(ld + 0x40)) ec_seg(rq(ld + 0x40), 8);
    ec_img(0x84e9f6b8, 4), ec_img(0x84d61fcc, 4), ec_img(0x84e9f6bc, 4);
    ec_code(0x84c18df0 + 0x58, hos_img_addr(0x84c18df0 + 0x58)), ec_code(0x84c18df0 + 0x60, hos_img_addr(0x84c18df0 + 0x60));
    const uint64_t gots4[] = {0x84cb4c38, 0x84cb4c40, 0x84cb4c48, 0x84ca5858};   /* (GOT slot -> a word) */
    for (size_t k = 0; k < sizeof gots4 / sizeof *gots4; k++) {
        const uint64_t p = ec_img(gots4[k], 8);
        if (p) ec_seg(p, 4);
    }
    ec_img(0x84ca9cf0, 8);
    {   /* (the GOT slot's word p: [[p] + 0x9cc] of g_84ca2d60; [p] of g_84ca9c68; [[p] + 0x1f0..] of g_84ca9c30; [p] of
           g_84ca9c38; [[p] + 0x18] of g_84ca2d50) */
        uint64_t p = ec_img(0x84ca2d60, 8);
        if (p && ec_seg(p, 8) && rq(p)) ec_seg(rq(p) + 0x9cc, 4);
        p = ec_img(0x84ca9c68, 8);
        if (p && ec_seg(p, 8) && rq(p)) ec_seg(rq(p), 8);
        p = ec_img(0x84ca9c30, 8);
        if (p && ec_seg(p, 8) && rq(p)) ec_seg(rq(p) + 0x1f0, 0x10);
        p = ec_img(0x84ca9c38, 8);
        if (p && ec_seg(p, 8) && rq(p)) ec_seg(rq(p), 8);
        p = ec_img(0x84ca2d50, 8);
        if (p && ec_seg(p, 8) && rq(p)) ec_seg(rq(p) + 0x18, 8);
        p = ec_img(0x84caa4a8, 8);   /* (the program set [[[[[g_84caa4a8]]+0x10]+0x3b0]+8], its +0x10 / +0x20 programs, their [P+0x70]) */
        const uint64_t a = p && ec_seg(p, 8) ? rq(p) : 0, b = a && ec_seg(a + 0x10, 8) ? rq(a + 0x10) : 0;
        const uint64_t c = b && ec_seg(b + 0x3b0, 8) ? rq(b + 0x3b0) : 0, set = c && ec_seg(c + 8, 8) ? rq(c + 8) : 0;
        if (set && ec_seg(set + 0x10, 0x18))
            for (uint32_t o = 0x10; o <= 0x20; o += 0x10) {
                const uint64_t P = rq(set + o);
                if (P && ec_seg(P + 0x70, 8) && rq(P + 0x70)) ec_seg(rq(P + 0x70), 4);
            }
    }
    if (!M) {
        ec_end();
        return;
    }
    ec_seg(M, 0x12b8);
    const uint64_t l = rq(M + 0x1140);
    if (l && ec_seg(l, 8)) ec_code(rq(l), rq(l));
    int32_t count = 0;
    uint32_t nsetups = 0;
    sread(M + 0xee8, &count, 4), sread(M + 0x248, &nsetups, 4);
    if (nsetups && nsetups <= 0x40) ec_seg(rq(M + 0x250), 0xc0 * nsetups);
    const uint64_t E0 = rq(M + 0xef0);
    uint32_t faces = 0;
    if (count > 0 && count <= 0x40 && E0 && ec_seg(E0, 0x1c0u * (uint32_t)count))
        for (int32_t i = 0; i < count; i++) {
            const uint64_t E = E0 + 0x1c0ull * (uint32_t)i, L = rq(E + 0x160);
            if (!L) continue;
            int8_t b8 = 0, b9 = 0;
            sread(E + 0x1b8, &b8, 1), sread(E + 0x1b9, &b9, 1);
            if (b8 < 6 && b9 > b8) faces += (uint32_t)((b9 < 6 ? b9 : 6) - b8);
            const uint64_t o150 = rq(E + 0x150), P = rq(E + 0x1a8);
            if (o150 && ec_seg(o150, 0x18) && rq(o150)) ec_code(rq(o150) + 0x28, rq(o150) + 0x28);
            const uint64_t T = o150 ? rq(o150 + 0x10) : 0;
            if (T) ec_seg(T, 0x7b0);
            if (P) {
                ec_seg(P + 0x2d8, 8), ec_seg(P + 0x460, 0x18);
                const uint64_t l2 = rq(P + 0x460);
                if (l2 && ec_seg(l2, 8)) ec_code(rq(l2), rq(l2));
            }
            if (rq(E + 0xc0)) ec_code(rq(E + 0xc0) + 0x20, rq(E + 0xc0) + 0x20);
            if (rq(E + 0x170)) ec_seg(rq(E + 0x170), 0xc0);   /* (the depth texture) */
            ec_seg(L, 0x2d80);
            const uint64_t tex = rq(L + 0x10);
            if (tex) ec_seg(tex, 0xc0);
            for (uint32_t k = 0; k < 8; k++) {   /* (the bake light slots' lights, positions and variants) */
                const uint64_t slot = L + 0x2af0 + 0x50ull * k, light = rq(slot + 0x10), var = rq(slot + 0x20);
                if (light && ec_seg(light, 0x10) && rq(light + 8)) ec_seg(rq(light + 8), 0xc);
                if (var && ec_seg(var, 0x10) && rq(var + 8)) ec_seg(rq(var + 8), 0xf8);
            }
        }
    if (faces && faces <= 0x40) ec_seg(rq(M + 0x270), 0x480 * faces);
    /* (N11: each face view's screen member as the gate sees it, the check value of hr's CubeManager::SetupFrame: the block's
       member table [[V+0x3f0]] (0x24) and 0x20 bytes at its current CPU copy [V+0x3f8] + the member 2 offset w[+0x1c]) */
    for (uint32_t k = 0; faces <= 0x40 && k < faces; k++) {
        const uint64_t V = rq(M + 0x270) + 0x480ull * k, layout = rq(V + 0x3f0), members = layout && ec_seg(layout, 0x10) ? rq(layout) : 0;
        uint32_t offset = 0;
        if (members && ec_seg(members, 0x24) && sread(members + 0x1c, &offset, 4) && rq(V + 0x3f8)) ec_seg(rq(V + 0x3f8) + offset, 0x20);
    }
    {   /* (the cube queues M+0x48 / +0x148: their record pointers, records, items (0x90) and the items' list of the cube
           pass's view slot [SI+0x78] + 0x18 b[M+0x260]; the cube pass's observer slots [[M+0x7c0]] +0 / +0x10) */
        const uint64_t ovt = rq(M + 0x7c0);
        if (ovt) ec_code(ovt, ovt), ec_code(ovt + 0x10, ovt + 0x10);
        uint8_t vs = 0;
        sread(M + 0x260, &vs, 1);
        for (uint32_t qo = 0x48; qo <= 0x148; qo += 0x100) {
            /* (pass_key_draw's inputs: the queue's key records [Q+0x38] 0xe0 x w[Q+0x40], their jobs [+0xd0] 8 x w[+0xc8],
               each job 0x70) */
            int32_t nk = 0;
            sread(M + qo + 0x40, &nk, 4);
            const uint64_t KR = rq(M + qo + 0x38);
            if (KR && nk > 0 && nk <= 256 && ec_seg(KR, 0xe0u * (uint32_t)nk))
                for (int32_t k = 0; k < nk; k++) {
                    int32_t nj = 0;
                    sread(KR + 0xe0ull * k + 0xc8, &nj, 4);
                    const uint64_t JL = rq(KR + 0xe0ull * k + 0xd0);
                    if (!JL || nj <= 0 || nj > 255 || !ec_seg(JL, 8u * (uint32_t)nj)) continue;
                    for (int32_t j = 0; j < nj; j++) ec_seg(rq(JL + 8ull * j), 0x70);
                }
            int32_t nr = 0;
            sread(M + qo + 0x2c, &nr, 4);
            if (nr <= 0 || nr > 4096) continue;
            const uint64_t RA = rq(M + qo + 0x20);
            if (!RA || !ec_seg(RA, 8u * (uint32_t)nr)) continue;
            for (int32_t j = 0; j < nr; j++) {
                const uint64_t r = rq(RA + 8ull * j);
                if (!r || !ec_seg(r, 0x18)) continue;
                const uint64_t SI = rq(r + 0x10);
                if (SI && ec_seg(SI, 0x90) && rq(SI + 0x78)) ec_seg(rq(SI + 0x78) + 0x18ull * vs, 0x18);
            }
        }
    }
    {   /* (N11: the cube's clusters [M+0x12b0] 0x600 x w[M+0x12a8] (at most 64) as the faces' view_frustum_cluster_dispatch
           reads them (after env_cube_frame_setup's view_frustum_cluster_frame_begin, the light gather and job_phase_per_list's
           ubo_view_small_block_write): hr's clusters take their setup fields and the gather's results, and check their frame
           frustums and headers against them (hr/env_cube_port.cpp env_cube_frame_run). Per cluster its blocks [C+0x420] /
           [C+0x428] (0x90 each), its light counters [C+0x5e0] (4 x w[C+0x5d8], at most 16) and its index list's current copy
           (CPU [C+0x4d0], the +0x4b8 block's member size, at most 0x1000; kept at that CPU address) */
        uint32_t nc = 0;
        sread(M + 0x12a8, &nc, 4);
        if (nc > 0x40) nc = 0x40;
        const uint64_t C0 = rq(M + 0x12b0);
        if (C0 && nc && ec_seg(C0, 0x600u * nc))
            for (uint32_t k = 0; k < nc; k++) {
                const uint64_t C = C0 + 0x600ull * k, cd = rq(C + 0x420), bd = rq(C + 0x428), counters = rq(C + 0x5e0), index = rq(C + 0x4d0);
                if (cd) ec_seg(cd, 0x90);
                if (bd) ec_seg(bd, 0x90);
                uint32_t types = 0, ib = 0;
                sread(C + 0x5d8, &types, 4), sread(C + 0x4b8 + 0x40, &ib, 4);
                if (types > 16) types = 16;
                if (types && counters) ec_seg(counters, 4u * types);
                if (ib > 0x1000) ib = 0x1000;
                if (ib && index) ec_seg_cpu(index, ib);
            }
    }
    ec_end();
}
PATCH_AT(0x80288c7c, word(0xaa0003e3), before, none, mirror_env_cube_query, x0) {
    if (!level() || !snap_on()) return;
    ec_begin(1, x0, 0);
    if (x0) ec_seg(x0 + 0x40, 0x10);
    ec_end();
}
/* (kind 2: the face's flags w[x29-0x5c] after the listener [M+0x1140] of phase a returned (b = the flags)) */
static void ec_listener(uint32_t phase, uint64_t fp) {
    if (!level() || !snap_on()) return;
    uint32_t flags = 0;
    sread(fp - 0x5c, &flags, 4);
    ec_begin(2, phase, flags);
    ec_end();
}
PATCH_AT(0x80288fb0, word(0xd63f0100), after, none, mirror_env_cube_listener0, x29) { ec_listener(0, x29); }
PATCH_AT(0x80289058, word(0xd63f0100), after, none, mirror_env_cube_listener1, x29) { ec_listener(1, x29); }
PATCH_AT(0x802891c4, word(0xd63f0100), after, none, mirror_env_cube_listener2, x29) { ec_listener(2, x29); }

/* N11, env_cube_frame_setup 0x8035d6a0's entry state (EB_ENV_CUBE_FRAME_IN, its layout in hrhost/engine_blocks.h; hr runs
   libs agl::env::CubeManager::SetupFrame on it in hr/env_cube_port.cpp and checks its outputs against the gate's record
   SNAP_ENV_CUBE kind 0 of the same present). The function advances the pool's requests (f_8035e600) and the entries' SH
   counters (f_8353fd00), so hr cannot rerun it on the state the gate mirrors: this is the state before the call. At
   scene_view_frame_reset's call 0x8035ca3c (x0 = M, past its gates [ctx+0x30f0] non-null and b[[ctx+0x2f08]+0x540] == 1):
   struct ecf_header (the frame constants the function reads), then segments {struct ecf_segment, the bytes padded to 8}.
   Pointers are kept as the game holds them, each segment at the address the function reads it through; a segment inside
   one taken before is not sent again (the host relocates a pointer to the one segment holding it). What the function
   follows: M (0x12b8); the entries [M+0xef0] 0x1c0 x w[M+0xee8]; each entry's unit [E+0x160] (0x2d80) and its raw cube
   [U+0x10] (0xc0: the width +0x40); the pool's targets [M+0x848+0x260] 0x420 x min(w[M+0x848+0x258], entries) (the
   requests' entries take target i); each entry's target ref [E+0x150] (0x18), its target [ref+0x10] (0x7b0: the render
   buffer +0x3b8) and the buffer's surfaces [T+0x3d8 + 8j] (0xc8: the byte +0xc0); the pool's request ring from
   M+0x848+0x240 (w[M+0x848+0x250] nodes, each in its unit: node - w[M+0x848+0x254]) with the units and their raw cubes;
   the views [M+0x270] 0x480 x w[M+0x268] and each view block's member table [[V+0x3f0]] (0x24: the screen member's
   offset +0x1c); the face records [M+0x250] 0xc0 x w[M+0x248] (one at least: a record past the count is record 0). Not followed: the clusters [M+0x12b0] (hr's own; their game-logic state comes with the gate's record), the
   view blocks' CPU copies (written, not read). */
enum { kEcfBuf = 0x80000, kEcfMaxEntries = 64, kEcfMaxViews = 64 };
static uint8_t s_ecf_buf[kEcfBuf];
static uint32_t s_ecf_used, s_ecf_nseg, s_ecf_dropped;
/* (n bytes at a, tag; 1 when sent or inside a segment sent before, 0 when unreadable or the buffer is full) */
static int ecf_seg(uint64_t a, uint32_t n, uint32_t tag) {
    if (!a || !n) return 0;
    for (uint32_t k = 0, o = (uint32_t)sizeof(struct ecf_header); k < s_ecf_nseg; k++) {
        struct ecf_segment s;
        memcpy(&s, s_ecf_buf + o, sizeof s);
        if (a >= s.address && a + n <= s.address + s.size) return 1;
        o += (uint32_t)sizeof s + ((s.size + 7) & ~7u);
    }
    const uint32_t need = (uint32_t)sizeof(struct ecf_segment) + ((n + 7) & ~7u);
    if (s_ecf_used + need > kEcfBuf) {
        s_ecf_dropped++;
        return 0;
    }
    uint8_t *e = s_ecf_buf + s_ecf_used;
    memset(e, 0, need);
    if (!sread(a, e + sizeof(struct ecf_segment), n)) return 0;
    const struct ecf_segment s = {a, n, tag};
    memcpy(e, &s, sizeof s);
    s_ecf_used += need, s_ecf_nseg++;
    return 1;
}
/* (a unit and its raw cube) */
static void ecf_unit(uint64_t U) {
    if (U && ecf_seg(U, 0x2d80, ECF_UNIT) && rq(U + 0x10)) ecf_seg(rq(U + 0x10), 0xc0, ECF_UNIT_TEXTURE);
}
/* (a target ref, its target and the render buffer's surfaces) */
static void ecf_target(uint64_t ref) {
    if (!ref || !ecf_seg(ref, 0x18, ECF_TARGET_REF)) return;
    const uint64_t T = rq(ref + 0x10);
    if (!T || !ecf_seg(T, 0x7b0, ECF_TARGET)) return;
    for (uint32_t j = 0; j < 8; j++)
        if (rq(T + 0x3d8 + 8ull * j)) ecf_seg(rq(T + 0x3d8 + 8ull * j), 0xc8, ECF_SURFACE);
}
/* (the depth of field's view update at its entry: x0 the settings, w1 the view, s0 the field of view; the main view's) */
PATCH_AT(0x8034c1b0, word(0xd503237f), before, none, mirror_dof_view, x0, w1, s0) {
    if (!level() || !hr.engine_block || !x0 || w1 != 0) return;
    static struct dof_in in;
    memset(&in, 0, sizeof in);
    in.fovy = s0;
    sread(rq(hos_img_addr(0x84ca5858)), &in.depth_mode, 4);
    const uint64_t stage = rq(x0 + 0x18);
    if (!stage || !sread(x0, in.settings, sizeof in.settings) || !sread(rq(x0 + 0x10), in.view, sizeof in.view)) return;
    uint32_t mask = 0;
    uint8_t on = 0;
    sread(stage + 8, &mask, 4), sread(stage + 0x10e0, &on, 1), sread(stage + 0x7c0, &in.stage_type, 4);
    in.stage_on = on == 1 && (mask & 1);
    if (sread(rq(rq(stage + 0x5d0)), in.context, sizeof in.context))
        hr.engine_block(EB_DOF_IN, hos_present_count, (const uint8_t *)&in, sizeof in);
}
PATCH_AT(0x8035ca3c, word(0x94000319), before, none, mirror_env_cube_frame, x0) {
    if (!level() || !hr.engine_block || !x0) return;
    const uint64_t M = x0, P = M + 0x848;
    struct ecf_header h;
    memset(&h, 0, sizeof h);
    h.version = ECF_VERSION, h.manager = M;
    sread(rq(hos_img_addr(0x84cb4c38)), &h.rotation, 4);
    sread(hos_img_addr(0x84d61fcc), &h.z_scale, 4), sread(hos_img_addr(0x84e9f6bc), &h.z_offset, 4);
    sread(rq(hos_img_addr(0x84ca5858)), &h.depth_mode, 4);
    h.unk470_source = rq(hos_img_addr(0x84ca23c0));
    if (h.unk470_source) sread(h.unk470_source, &h.unk470_value, 8);
    sread(hos_img_addr(0x84ea18c0), h.face_table, sizeof h.face_table);
    s_ecf_used = (uint32_t)sizeof h, s_ecf_nseg = 0, s_ecf_dropped = 0;
    ecf_seg(M, 0x12b8, ECF_MANAGER);
    int32_t count = 0;
    uint32_t target_count = 0, view_count = 0, record_count = 0;
    sread(M + 0xee8, &count, 4), sread(P + 0x258, &target_count, 4), sread(M + 0x268, &view_count, 4), sread(M + 0x248, &record_count, 4);
    if (count < 0 || count > kEcfMaxEntries) {
        static int logged;
        if (logged++ < 4) hos_log("model mirror: env cube frame hand-over at present %lld: %d entries; not sent", (long long)hos_present_count, count);
        return;
    }
    const uint64_t E0 = rq(M + 0xef0);
    if (count) ecf_seg(E0, 0x1c0u * (uint32_t)count, ECF_ENTRIES);
    /* (the pool's targets first: an entry's target ref is one of them) */
    const uint32_t nt = target_count < (uint32_t)count ? target_count : (uint32_t)count;
    const uint64_t PT = rq(P + 0x260);
    if (PT && nt) {
        ecf_seg(PT, 0x420u * nt, ECF_POOL_TARGETS);
        for (uint32_t i = 0; i < nt; i++) ecf_target(PT + 0x420ull * i);
    }
    for (int32_t i = 0; i < count; i++) {
        const uint64_t E = E0 + 0x1c0ull * (uint32_t)i;
        ecf_unit(rq(E + 0x160));
        ecf_target(rq(E + 0x150));
    }
    {   /* (the request ring: each node in its unit) */
        int32_t pending = 0, node_offset = 0;
        sread(P + 0x250, &pending, 4), sread(P + 0x254, &node_offset, 4);
        uint64_t node = rq(P + 0x240 + 8);
        for (int32_t k = 0; node && node != P + 0x240 && k < pending && k < kEcfMaxEntries; k++) {
            ecf_unit(node - (uint64_t)(int64_t)node_offset);
            ecf_seg(node, 0x10, ECF_REQUEST_NODE);
            node = rq(node + 8);
        }
    }
    const uint64_t V0 = rq(M + 0x270);
    const uint32_t nv = view_count < kEcfMaxViews ? view_count : kEcfMaxViews;
    if (V0 && nv && ecf_seg(V0, 0x480u * nv, ECF_VIEWS))
        for (uint32_t i = 0; i < nv; i++) {
            const uint64_t layout = rq(V0 + 0x480ull * i + 0x3f0);
            if (layout && ecf_seg(layout, 0x10, ECF_VIEW_LAYOUT) && rq(layout)) ecf_seg(rq(layout), 0x24, ECF_VIEW_MEMBERS);
        }
    const uint32_t nr = record_count < 0x40 ? record_count : 0x40;   /* (record 0 at least: the writes past the count go to it) */
    if (rq(M + 0x250)) ecf_seg(rq(M + 0x250), 0xc0u * (nr ? nr : 1), ECF_RECORDS);
    if (s_ecf_dropped) {
        static int logged;
        if (logged++ < 4)
            hos_log("model mirror: env cube frame hand-over at present %lld: %u segments past %u bytes; not sent", (long long)hos_present_count,
                    s_ecf_dropped, (unsigned)kEcfBuf);
        return;
    }
    h.segments = s_ecf_nseg;
    memcpy(s_ecf_buf, &h, sizeof h);
    hr.engine_block(EB_ENV_CUBE_FRAME_IN, hos_present_count, s_ecf_buf, s_ecf_used);
    static int logged;
    if (logged++ < 4)
        hos_log("model mirror: env cube frame hand-over at present %lld: %d entries, %u segments, %u bytes sent", (long long)hos_present_count, count,
                h.segments, s_ecf_used);
}
PATCH_AT(0x80664fbc, word(0x97f0c3dd), before, none, mirror_cluster_inputs, x0) {
    if (!level() || !x0) return;
    const uint64_t C = x0;
    if (s_cluster_check_gpu && hos_present_count == s_cluster_check_present + 1) {   /* (the check value) */
        uint8_t *buf = malloc(s_cluster_check_size);
        if (buf && nvn_gpu_read(s_cluster_check_gpu, buf, s_cluster_check_size)) {
            FILE *f = fopen("cluster_engine.bin", "wb");
            if (f) {
                const uint32_t h[2] = {(uint32_t)s_cluster_check_present, s_cluster_check_size};
                fwrite(h, 1, 8, f), fwrite(buf, 1, s_cluster_check_size, f), fclose(f);
                hos_log("model mirror: cluster check: ClusterData of present %lld (%u bytes) in cluster_engine.bin", s_cluster_check_present, s_cluster_check_size);
            }
        }
        free(buf);
        s_cluster_check_gpu = 0;
    }
    if (!snap_on()) return;
    struct cluster_rec *r = (struct cluster_rec *)s_cluster_buf;
    memset(r, 0, sizeof *r);
    r->obj = C;
    if (!sread(C, r->object, sizeof r->object)) return;
    const uint64_t cd = rq(C + 0x420), bd = rq(C + 0x428);
    if (cd) sread(cd, r->cluster_data, sizeof r->cluster_data);
    if (bd) sread(bd, r->bounding, sizeof r->bounding);
    int32_t types = 0;
    memcpy(&types, r->object + 0x5d8, 4);
    if (types > 16) types = 16;
    if (types > 0) sread(rq(C + 0x5e0), r->counters, 4u * (uint32_t)types);
    uint8_t *p = s_cluster_buf + sizeof *r;
    uint32_t ib = 0;
    memcpy(&ib, r->object + 0x4b8 + 0x40, 4);   /* (the index block's member size) */
    if (ib > 0x1000) ib = 0x1000;
    if (ib && snap_cpu_map_read(rq(C + 0x4d0), p, ib)) r->index_bytes = ib, p += ib;
    if (bd) {
        const uint64_t E = bd - 0x1c8c0;
        uint32_t n = 0, cap = 0;
        sread(E + 0x1c828, &n, 4);
        const uint64_t eod = rq(E + 0x1c818), brec = rq(E + 0x1c820);
        if (eod) snap_cpu_map_read(eod + 8, &cap, 4);
        if (n > 0x400) n = 0x400;
        if (cap && n > cap) n = cap;
        r->eod_capacity = cap;
        if (n && snap_cpu_map_read(brec, p, 0x50u * n)) {
            p += 0x50u * n;
            if (snap_cpu_map_read(eod, p, 0x10 + 0x60u * n)) r->records = n, p += 0x10 + 0x60u * n;
            else p -= 0x50u * n;
        }
    }
    const uint64_t occ = rq(C + 0x5e8);
    if (occ) {
        uint8_t cur = 0;
        sread(occ + 0x13, &cur, 1);
        uint32_t os = 0;
        const uint64_t g = ubo_copy_address(occ + 0x2bb0 + 0x90ull * cur, &os);
        if (g && os && os <= 0x10000 && nvn_gpu_read(g, p, os)) r->occlusion_bytes = os, p += os;
    }
    snap_record(SNAP_CLUSTER, s_cluster_buf, (uint32_t)(p - s_cluster_buf));
    s_cluster_check_gpu = ubo_copy_address(cd, &s_cluster_check_size), s_cluster_check_present = hos_present_count;
    if (s_cluster_check_size > (64u << 20)) s_cluster_check_gpu = 0;
}
PATCH_AT(0x812bda2c, word(0xd61f0060), before, none, mirror_vfx_nvn_program, x1) { if (vfx_in() && x1) vfx_program(x1); }
PATCH_AT(0x8003822c, word(0xd63f0100), before, none, mirror_vfx_nvn_blend, x1) { if (vfx_in()) vfx_obj(x1, (uint32_t)sizeof(nvn_blend_st)); }
PATCH_AT(0x80038250, word(0xd63f0100), before, none, mirror_vfx_nvn_chmask, x1) { if (vfx_in()) vfx_obj(x1, (uint32_t)sizeof(nvn_chmask_st)); }
PATCH_AT(0x80038268, word(0xd63f0100), before, none, mirror_vfx_nvn_color, x1) { if (vfx_in()) vfx_obj(x1, (uint32_t)sizeof(nvn_color_st)); }
PATCH_AT(0x80038294, word(0xd61f0040), before, none, mirror_vfx_nvn_blend_color, x1) { if (vfx_in()) vfx_obj(x1, 16); }
PATCH_AT(0x80105eec, word(0xd63f0100), before, none, mirror_vfx_nvn_depth, x1) { if (vfx_in()) vfx_obj(x1, (uint32_t)sizeof(nvn_ds_st)); }
PATCH_AT(0x812bd90c, word(0xd63f0100), before, none, mirror_vfx_nvn_polygon, x1) { if (vfx_in()) vfx_obj(x1, (uint32_t)sizeof(nvn_poly_st)); }
PATCH_AT(0x812bd940, word(0xd63f0100), before, none, mirror_vfx_nvn_multisample, x1) { if (vfx_in()) vfx_obj(x1, (uint32_t)sizeof(nvn_ms_st)); }
PATCH_AT(0x802a03c0, word(0xd63f0100), before, none, mirror_vfx_nvn_attribs, w1, x2) {
    if (vfx_in() && (int32_t)w1 > 0 && (int32_t)w1 <= 32) vfx_obj(x2, (uint32_t)sizeof(nvn_va_st) * w1);
}
PATCH_AT(0x802a03e8, word(0xd61f0060), before, none, mirror_vfx_nvn_streams, w1, x2) {
    if (vfx_in() && (int32_t)w1 > 0 && (int32_t)w1 <= 32) vfx_obj(x2, (uint32_t)sizeof(nvn_vs_st) * w1);
}
PATCH_AT(0x802a0384, word(0xd61f0080), before, none, mirror_vfx_nvn_vertex_buffer, x2, x3) { if (vfx_in()) vfx_gpu(x2, x3); }
/* (DrawElementsInstanced (draw_elements_instanced 0x8008f8dc): w2 the NVN index type (0 u8, 1 u16, 2 u32), w3 the count, x4
   the index buffer's GPU address) */
/* (draw_elements_instanced after f_812c3500 (0x8008f898): x0 the index buffer's GPU address of the {buffer, offset} pair
   at x23, w24 the NVN index type: VFX_OUT_INDEX {cb 0, a the pair's address, b the type, value the GPU address}) */
PATCH_AT(0x8008f898, word(0xd00260c8), before, none, mirror_vfx_index_address, x0, x23, w24) {
    if (vfx_in()) vfx_out(0, VFX_OUT_INDEX, x23, w24, x0);
}
PATCH_AT(0x8008f8dc, word(0xd61f0100), before, none, mirror_vfx_nvn_indices, w2, w3, x4) {
    if (vfx_in() && w2 <= 2) vfx_gpu(x4, (uint64_t)w3 << w2);
}
/* (nvnDeviceGetTextureHandle (draw_texture_handle 0x80104e1c): w1 the texture id, w2 the sampler id) */
PATCH_AT(0x80104e1c, word(0xd63f0100), before, none, mirror_vfx_texture_handle, w1, w2) {
    if (vfx_in()) vfx_desc(1, w1), vfx_desc(2, w2);
}

/* (vfx_gsys_eset_cull 0x82bf1020's and vfx_gsys_renderer_pass_switch 0x8003bf90's objects for one camera block CB:
   E = [CB+0xa0] 0x1d0; the group set's M = [[CB+0xe0]] 0xd68 with its view records [M+0xd60] 0x15d0 x w[M+0xd58] (at
   most 32) and the record the CB picks (CB+0xb8, clamped to 0) its planes records [+0x390] 0x628 x w[+0x388] (at most
   64); V = [[CB+0xe0]+8] 0xce8 with its occluder O = V+0x608's cells: [O+0x668] 8 x w[O+0x5c0] x w[O+0x5c4], the
   pyramid [O+0x6b8] 12 x w[O+0x6b0], the levels [O+0x6c8] 6 x w[O+0x6c0]; the gsys words +0x300 0x10, +0x3f0 0x18,
   the switch records +0xf2d0 0x18; the default radius [g_84eb3030]+0x13c 4) */
static void vfx_cull_inputs(uint64_t cb, uint64_t gsys, uint64_t defaults) {
    vfx_obj(rq(cb + 0xa0), 0x1d0);
    const uint64_t gs = rq(cb + 0xe0);
    const uint64_t M = gs ? rq(gs) : 0, V = gs ? rq(gs + 8) : 0;
    if (vfx_obj(M, 0xd68)) {
        uint32_t n = 0, vi = 0;
        sread(M + 0xd58, &n, 4), sread(cb + 0xb8, &vi, 4);
        const uint64_t recs = rq(M + 0xd60);
        if (n && n <= 32 && vfx_obj(recs, 0x15d0u * n)) {
            const uint64_t rec = recs + 0x15d0ull * (vi < n ? vi : 0);
            uint32_t ns = 0;
            sread(rec + 0x388, &ns, 4);
            if (ns && ns <= 64) vfx_obj(rq(rec + 0x390), 0x628u * ns);
        }
    }
    if (vfx_obj(V, 0xce8)) {
        const uint64_t O = V + 0x608;
        int32_t stride = 0, rows = 0;
        uint32_t np = 0, nl = 0;
        sread(O + 0x5c0, &stride, 4), sread(O + 0x5c4, &rows, 4), sread(O + 0x6b0, &np, 4), sread(O + 0x6c0, &nl, 4);
        if (stride > 0 && rows > 0 && (uint64_t)stride * rows <= 0x10000) vfx_obj(rq(O + 0x668), 8u * (uint32_t)stride * (uint32_t)rows);
        if (np && np <= 0x10000) vfx_obj(rq(O + 0x6b8), 12u * np);
        if (nl && nl <= 64) vfx_obj(rq(O + 0x6c8), 6u * nl);
    }
    if (gsys) vfx_obj(gsys + 0x300, 0x10), vfx_obj(gsys + 0x3f0, 0x18), vfx_obj(gsys + 0xf2d0, 0x18);
    if (defaults) vfx_obj(defaults + 0x13c, 4);
}
PATCH_AT(0x8027c9e0, word(0xd503237f), before, none, mirror_vfx_dispatch, x0, x1, x2, w3, w4, x5, w6, x30) {
    if (!level() || !snap_on() || !x0 || !x5) return;
    struct vfx_call c;
    memset(&c, 0, sizeof c);
    c.mgr = x0, c.gfx = x1, c.groups = x2, c.cb = x5, c.count = w3, c.mask = w4, c.last = w6 & 1;
    c.gsys = g_84e41668;
    c.defaults = g_84eb3030;
    c.caller = guest_of(x30);
    sread(x5, c.cb_bytes, sizeof c.cb_bytes);
    if (x2 && (int32_t)w3 > 0) sread(x2, c.group_words, 4u * ((int32_t)w3 < 32 ? w3 : 32));
    snap_record(SNAP_VFX_CALL, &c, sizeof c);
    vfx_walk(x0);
    vfx_obj(x1, 0x188);
    const uint64_t L = rq(x5 + 0xe8);
    if (vfx_obj(L, 0xc0)) vfx_obj(rq(L + 0x28), 0x188);
    vfx_obj(rq(x5 + 0xb0), 0x188);
    vfx_obj(rq(x5 + 0xe0), 0x100);   /* (the group set: gsys +0x140 reads its first word) */
    vfx_cull_inputs(x5, c.gsys, c.defaults);
    s_vfx_in = 1;
    if (c.gsys)   /* (the gsys blend state objects +0xef18 / +0xef40 / +0xef68 and their blend states, 8 x b[+0x25]) */
        for (int k = 0; k < 3; k++) {
            const uint64_t B = c.gsys + 0xef18 + 0x28ull * k;
            uint8_t nb = 0;
            if (vfx_obj(B, 0x28) && sread(B + 0x25, &nb, 1) && nb) vfx_obj(rq(B), 8u * nb);
        }
}
PATCH_AT(0x8027c880, word(0xd503237f), before, none, mirror_vfx_method, x0, x1, w2, x3, x4, w5) {
    if (!level() || !snap_on() || !x0 || !x4) return;
    static uint8_t buf[sizeof(struct vfx_method) + 16 * 4096];
    static os_mutex lock = OS_MUTEX_INIT;
    os_mutex_lock(&lock);
    struct vfx_method m;
    memset(&m, 0, sizeof m);
    m.sys = x0, m.cmd8 = x1, m.pass = (int32_t)w2, m.mask = x3, m.core = (int32_t)w5;
    m.view = rq(x4), m.cb = rq(x4 + 8);
    if (m.view) sread(m.view, m.view_bytes, sizeof m.view_bytes);
    const uint64_t dl = rq(x0 + 0x50), v = dl ? rq(dl + 0x18ll * (int32_t)w5) : 0;
    const uint64_t b = v ? rq(v) : 0, e = v ? rq(v + 8) : 0;
    uint32_t n = b && e > b ? (uint32_t)((e - b) >> 4) : 0;
    if (n > 4096) n = 4096;
    m.n = n;
    memcpy(buf, &m, sizeof m);
    if (n && !sread(b, buf + sizeof m, 16u * n)) m.n = n = 0, memcpy(buf, &m, sizeof m);
    snap_record(SNAP_VFX_METHOD, buf, sizeof m + 16u * n);
    os_mutex_unlock(&lock);
}
static void vfx_out(uint64_t cb, uint32_t kind, uint64_t a, uint64_t b, uint64_t value) {
    if (!level() || !snap_on()) return;
    const struct vfx_out o = {cb, a, b, value, kind, 0};
    snap_record(SNAP_VFX_OUT, &o, sizeof o);
}
/* (a module of the renderer r by the fan-out's post-incremented index pointer p: [[r+0x30] + 8 b[p-1]]) */
static uint64_t vfx_module(uint64_t r, uint64_t p) {
    uint8_t i = 0;
    return sread(p - 1, &i, 1) ? rq(rq(r + 0x30) + 8ull * i) : 0;
}
/* (vfx_gsys_eset_cull and vfx_gsys_renderer_pass_switch run on their ports in hr/vfx_port.cpp: their engine answers,
   VFX_OUT_ESET_CULL (vfx_callback_eset_draw_check 0x812ad758) and VFX_OUT_PREPARE (vfx_callback_renderer_prepare
   0x812ad884), are no longer handed over; Kokiri 1100 matched them 98 / 98 and 87 / 87 before) */
/* vfx_renderer_draw_setup after the resource's +0x320 (x20 the renderer, x19 the render info) */
/* (vfx_gsys_renderer_pass_switch's renderer parameter "NSurface/AfterDofAutoSwitchDist": blr [[r]+0x18] (0x8003c344) writes
   the value's address to [sp+8]; at 0x8003c348 x20 is ri, x22 the renderer (neither written after 0x8003c008). value:
   bit 32 set with the float's bits when the address is not null, else 0) */
PATCH_AT(0x8003c348, word(0xf94007e8), before, none, mirror_vfx_switch_param, x20, x22, sp) {
    const uint64_t p = rq(sp + 8);
    uint32_t f = 0;
    if (p) sread(p, &f, 4);
    vfx_out(rq(x20 + 0x68), VFX_OUT_SWITCH_PARAM, x22, 0, p ? (1ull << 32 | f) : 0);
}
PATCH_AT(0x805e5aac, word(0x36000820), before, none, mirror_vfx_ready, x0, x19, x20) {
    vfx_out(rq(x19 + 0x68), VFX_OUT_READY, x20, rq(x20 + 0x190), x0 & 1);
}
/* vfx_gsys_renderer_draw_check after the resource's +0x330 (x19 the renderer, x20 the render info) */
PATCH_AT(0x8002e284, word(0x52800028), before, none, mirror_vfx_type_a, x0, x19, x20) {
    vfx_out(rq(x20 + 0x68), VFX_OUT_TYPE, x19, rq(x19 + 0x190), (uint32_t)x0);
}
PATCH_AT(0x8002e300, word(0x52800028), before, none, mirror_vfx_type_b, x0, x19, x20) {
    vfx_out(rq(x20 + 0x68), VFX_OUT_TYPE, x19, rq(x19 + 0x190), (uint32_t)x0);
}
/* the renderer's module fan-outs after each module's call: +0x348 (x21 r, x22 index pointer, x19 ri), +0x350 (x22 r,
   x23, x19), +0x370 (x20 r, x22, x19; the primitive taken), +0x378 (x20 r, x22, x19) */
PATCH_AT(0x81252ba0, word(0x36000080), before, none, mirror_vfx_m348, x0, x19, x21, x22) {
    vfx_out(rq(x19 + 0x68), VFX_OUT_M348, x21, vfx_module(x21, x22), x0 & 1);
}
PATCH_AT(0x81252c44, word(0x36000080), before, none, mirror_vfx_m350, x0, x19, x22, x23) {
    vfx_out(rq(x19 + 0x68), VFX_OUT_M350, x22, vfx_module(x22, x23), x0 & 1);
}
PATCH_AT(0x81252e64, word(0xb5000080), before, none, mirror_vfx_m370, x0, x19, x20, x22) {
    vfx_out(rq(x19 + 0x68), VFX_OUT_M370, x20, vfx_module(x20, x22), x0);
    if (snap_on() && x0) vfx_walk_primitive(x0);
}
PATCH_AT(0x81252ee4, word(0xf10006b5), before, none, mirror_vfx_m378, x0, x19, x20, x22) {
    vfx_out(rq(x19 + 0x68), VFX_OUT_M378, x20, vfx_module(x20, x22), (uint32_t)x0);
}
/* vfx_particle_renderer_inst_draw after vfx_particle_sort_runs (x20 the renderer, x19 the render info, x25 the run
   buffer, the count at x29-0x1c) */
PATCH_AT(0x81291f14, word(0xb85e43a8), before, none, mirror_vfx_sort, x19, x20, x25, x29) {
    if (!level() || !snap_on()) return;
    static uint8_t buf[sizeof(struct vfx_sort) + 8 * 8192];
    static os_mutex lock = OS_MUTEX_INIT;
    os_mutex_lock(&lock);
    struct vfx_sort s = {rq(x19 + 0x68), x20, rq(x19 + 0x48), x25, 0, 0};
    sread(x29 - 0x1c, &s.count, 4);
    uint32_t n = s.count > 0 ? (uint32_t)s.count : 0;
    if (n > 8192) n = 8192;
    memcpy(buf, &s, sizeof s);
    if (n && !sread(x25, buf + sizeof s, 8u * n)) n = 0;
    snap_record(SNAP_VFX_SORT, buf, sizeof s + 8u * n);
    os_mutex_unlock(&lock);
}
/* ---- the draw queues' build (hr/port/render/draw_queue_build.h) ----
   At draw_queues_build's entry, once per present: the first scheduler thread there takes the inputs while the others
   wait at their entries (so no claim, sort or group write has run): the manager M 0x220, its layers [M+0x38]
   8 x w[M+0x30]; per layer L the ranges +0x3200 0x100 and +0x3b00 0x190, the config [[L+0x3270]+0x1b70] 0x20, the
   views [L+0x3280] 0x830 x w[L+0x3278]; per view its queues' record pointers [V+0x1f8+0x100q] 8 x w[V+0x204+0x100q]
   and each record 0x18, each record's model view word [[[R+0x10]+8]+0x40] + 0x100 h[V] + 0x60 (0x10), the material
   groups' list [V+0x7f8] 8 x w[V+0x7f4] and entries [V+0x808] 8 x w[V+0x800] */
static int qb_obj(uint64_t a, uint32_t n) { return a && n && snap_obj(a, n, SNAP_QUEUE_OBJ, 0); }
static long long s_qb_present = -1;
static uint64_t s_qb_seen[16];   /* (the managers taken at this present) */
static void queue_build_take(uint64_t x0);
PATCH_AT(0x800738e0, word(0xd503237f), before, none, mirror_queue_build, x0) {
    if (!level() || !x0) return;
    static os_mutex lock = OS_MUTEX_INIT;   /* (held by the first thread while it takes; the others wait here) */
    os_mutex_lock(&lock);
    if (s_qb_present != hos_present_count) s_qb_present = hos_present_count, memset(s_qb_seen, 0, sizeof s_qb_seen);
    /* (each manager's first entry at the present, whether or not the snapshot is on yet) */
    int seen = 0, k = 0;
    for (; k < 16 && s_qb_seen[k]; k++) seen |= s_qb_seen[k] == x0;
    if (!seen && k < 16) {
        s_qb_seen[k] = x0;
        if (snap_on() || fs_open()) queue_build_take(x0);
    }
    os_mutex_unlock(&lock);
}
static void queue_build_take(uint64_t x0) {
    uint64_t rec[2] = {x0, 0};
    rec[1] = g_worker_tls_slot;
    snap_record(SNAP_QUEUE_BUILD, rec, sizeof rec);
    int32_t nl = 0;
    if (qb_obj(x0, 0x220)) sread(x0 + 0x30, &nl, 4);
    const uint64_t layers = rq(x0 + 0x38);
    if (nl > 0 && nl <= 32 && qb_obj(layers, 8u * nl))
        for (int i = 0; i < nl; i++) {
            const uint64_t L = rq(layers + 8ull * i);
            if (!qb_obj(L + 0x3200, 0x100) || !qb_obj(L + 0x3b00, 0x190)) continue;
            const uint64_t C = rq(L + 0x3270);
            if (C && qb_obj(C + 0x1b70, 8)) qb_obj(rq(C + 0x1b70), 0x20);
            int32_t lc = 0;
            sread(L + 0x32b4, &lc, 4);
            if (lc > 0 && lc <= 0x10000) qb_obj(rq(L + 0x32b8), 8u * lc);   /* (the queue list as at the entry) */
            /* (the queues listed before the entry (by f_80074b60 / dynres_update / dynres_ratio_listener, 0x800751c0 /
               0x8007c738 / 0x80077348): each queue's 0x30, its records 0x18 and their items' first 0x30) */
            int32_t ln = 0;
            sread(L + 0x32b0, &ln, 4);
            if (ln > lc) ln = lc;
            for (int32_t k = 0; k < ln; k++) {
                const uint64_t Q = rq(rq(L + 0x32b8) + 8ull * k);
                int32_t n = 0;
                if (!qb_obj(Q, 0x30)) continue;
                sread(Q + 0x2c, &n, 4);
                const uint64_t R = rq(Q + 0x20);
                if (n <= 0 || n > 0x40000 || !qb_obj(R, 8u * n)) continue;
                for (int32_t j = 0; j < n; j++) {
                    const uint64_t r = rq(R + 8ull * j);
                    if (qb_obj(r, 0x18)) qb_obj(rq(r + 0x10), 0x30);
                }
            }
            uint32_t nv = 0;
            sread(L + 0x3278, &nv, 4);
            const uint64_t views = rq(L + 0x3280);
            if (nv > 64 || !qb_obj(views, 0x830u * nv)) continue;
            for (uint32_t v = 0; v < nv; v++) {
                const uint64_t V = views + 0x830ull * v;
                uint16_t vi = 0;
                sread(V, &vi, 2);
                for (int q = 0; q < 6; q++) {
                    const uint64_t Q = V + 0x1d8 + 0x100ull * q;
                    int32_t n = 0;
                    sread(Q + 0x2c, &n, 4);
                    const uint64_t R = rq(Q + 0x20);
                    if (n <= 0 || n > 0x40000 || !qb_obj(R, 8u * n)) continue;
                    for (int32_t j = 0; j < n; j++) {
                        const uint64_t r = rq(R + 8ull * j);
                        if (!qb_obj(r, 0x18)) continue;
                        const uint64_t m = rq(rq(r + 0x10) + 8), mv = m ? rq(m + 0x40) : 0;
                        if (mv) qb_obj(mv + 0x100ull * vi + 0x60, 0x10);
                    }
                }
                int32_t cap = 0;
                uint32_t lim = 0;
                sread(V + 0x7f4, &cap, 4), sread(V + 0x800, &lim, 4);
                if (cap > 0 && cap <= 0x10000) qb_obj(rq(V + 0x7f8), 8u * cap);
                if (lim && lim <= 0x10000) qb_obj(rq(V + 0x808), 8u * lim);
            }
        }
}
/* ---- a view's passes (hr/port/render/pass_setup.h view_passes_create, f_80553cd0 (L, E)): per call, in order, the
   record {L, E, w[g_84e9f6b8], the key frame's stack bytes (render_pass_desc_init's sp + 8: the entry's sp - 0x40 -
   0x150 + 8, 0xc0), g_83e400e0's first 0x40 words}; the objects (tag 71) the pass setup reads, as at the call */
static int vp_obj(uint64_t a, uint32_t n) { return a && n && snap_obj(a, n, SNAP_VIEW_PASSES_OBJ, 0); }
/* (a pass P's observer (P+0x568) and the observer defaults, as guest code addresses: record SNAP_PASS_OBSERVER) */
static void vp_observer(uint64_t E) {
    const uint64_t vt = rq(E + 0x568), tgt = rq(E + 0x570), mf = rq(E + 0x578), adj = rq(E + 0x580);
    uint64_t member = 0;
    if (adj & 1) {
        const uint64_t obj = tgt ? tgt + (uint64_t)((int64_t)adj >> 1) : 0, ovt = obj ? rq(obj) : 0;
        member = ovt ? guest_of(hos_code_ptr_as_guest(rq(ovt + mf))) : 0;
    } else if (mf) member = guest_of(hos_code_ptr_as_guest(mf));
    const uint64_t orec[8] = {E, vt ? guest_of(hos_code_ptr_as_guest(rq(vt))) : 0,
                              vt ? guest_of(hos_code_ptr_as_guest(rq(vt + 0x10))) : 0, member,
                              guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(0x84cb5d98)))),
                              guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(0x84caa400)))),
                              guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(0x84caa3f8)))),
                              guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(0x84caa3d8))))};
    snap_record(SNAP_PASS_OBSERVER, orec, sizeof orec);
}
/* (a pass P as render_job_record reads it: 0x5d0, its views [P+0x18] (0x480 x w[P+0x10]), its table [P+0x450] (0x18 x
   w[P+0x448]) and each entry's items (8 x count)) */
static void vp_pass(uint64_t E) {
    uint32_t nv = 0, nt = 0;
    if (vp_obj(E, 0x5d0)) sread(E + 0x10, &nv, 4), sread(E + 0x448, &nt, 4);
    if (nv && nv <= 64) vp_obj(rq(E + 0x18), 0x480u * nv);
    if (nt && nt <= 256 && vp_obj(rq(E + 0x450), 0x18u * nt))
        for (uint32_t i = 0; i < nt; i++) {
            const uint64_t T = rq(E + 0x450) + 0x18ull * i;
            uint32_t n = 0;
            sread(T, &n, 4);
            if (n && n <= 4096) vp_obj(rq(T + 8), 8u * n);
        }
}
PATCH_AT(0x80553cd0, word(0xd503237f), before, none, mirror_view_passes, sp, x0, x1) {
    if (!level() || !(snap_on() || fs_open()) || !x0 || !x1) return;
    const uint64_t L = x0, E = x1;
    uint8_t r[24 + 0xc0 + 0x100 + 16];
    uint64_t w[3] = {L, E, 0};
    const uint32_t a0 = g_84e9f6b8;
    w[2] = a0;
    memcpy(r, w, 24);
    if (!sread(sp - 0x40 - 0x150 + 8, r + 24, 0xc0)) memset(r + 24, 0, 0xc0);
    memcpy(r + 24 + 0xc0, g_83e400e0, 0x100);
    {   /* the job mask's two functions [g_84cb5da8], [g_84ca9d48] (guest addresses) */
        const uint64_t f[2] = {guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(0x84cb5da8)))),
                               guest_of(hos_code_ptr_as_guest(rq(hos_img_addr(0x84ca9d48))))};
        memcpy(r + 24 + 0xc0 + 0x100, f, 16);
    }
    snap_record(SNAP_VIEW_PASSES, r, sizeof r);
    /* L: the pass enables and settings words, the shadow module (L+0xae0), the deferred / config words, the tone
       gate word, +0x27c0..+0x2a00, +0x2ed0..+0x2f10, the probe / reflection words, +0x3b00..+0x3d00 */
    vp_obj(L + 0x140, 0x30), vp_obj(L + 0xae0, 0xe30), vp_obj(L + 0x1b60, 0x18), vp_obj(L + 0x2050, 8);
    vp_obj(L + 0x27c0, 0x240), vp_obj(L + 0x2ed0, 0x40), vp_obj(L + 0x30f0, 0x10), vp_obj(L + 0x3b00, 0x200);
    vp_obj(rq(L + 0x168), 0x1590);              /* the render settings */
    vp_obj(rq(L + 0xae8), 0x1a40);              /* the shadow settings */
    {   /* the sun shadows (0x15d0 each; +0..+0x490 read) */
        uint32_t n = 0;
        sread(L + 0xd58, &n, 4);
        for (uint32_t i = 0; i < n && i < 16; i++) vp_obj(rq(L + 0xd60) + 0x15d0ull * i, 0x490);
    }
    vp_obj(rq(L + 0x1b60), 0x1190);             /* the deferred settings */
    {   /* the pass configuration, its entries (0x53d8), their formats (0x15c0) and channel objects (0xc8) */
        const uint64_t C = rq(L + 0x1b70);
        uint32_t n = 0;
        if (vp_obj(C, 0x48)) sread(C + 8, &n, 4);
        const uint64_t N0 = rq(C + 0x10);
        for (uint32_t i = 0; i < n && i < 16; i++) {
            const uint64_t N = N0 + 0x53d8ull * i;
            if (!vp_obj(N, 0x53d8)) continue;
            vp_obj(rq(N + 0x5338), 0x15c0);
            for (int j = 0; j < 9; j++) vp_obj(rq(N + 0x60 + 8 * j), 0xc8), vp_obj(rq(N + 0x3a20 + 8 * j), 0xc8);
        }
    }
    vp_obj(rq(L + 0x2050), 8);                  /* the tone gate */
    {   /* the shading set and its records (0xec8) */
        const uint64_t S = rq(L + 0x2ed8);
        uint32_t n = 0;
        if (vp_obj(S, 0x20)) sread(S + 0x10, &n, 4);
        for (uint32_t i = 0; i < n && i < 16; i++) vp_obj(rq(S + 0x18) + 0xec8ull * i, 0xec8);
    }
    vp_obj(rq(L + 0x2f08), 0x570);              /* the probe settings */
    {   /* the probe set X: 0xf18, its entries (0x1c0), keys (0xc0 by key_limit) and list (4 by list_limit) */
        const uint64_t X = rq(L + 0x30f0);
        if (vp_obj(X, 0xf18)) {
            int32_t ne = 0;
            uint32_t nk = 0, nl = 0;
            sread(X + 0xee8, &ne, 4), sread(X + 0x248, &nk, 4), sread(X + 0xf00, &nl, 4);
            if (ne > 0 && ne <= 256) vp_obj(rq(X + 0xef0), 0x1c0u * ne);
            if (nk && nk <= 256) vp_obj(rq(X + 0x250), 0xc0u * nk);
            if (nl && nl <= 4096) vp_obj(rq(X + 0xf08), 4u * nl);
        }
    }
    vp_obj(rq(L + 0x30f8), 0x340);              /* the reflection target */
    /* E: the view slot, the pass entries (0xd0 x 0x23 from +0x3828), +0x54d8..+0x54e0 */
    vp_obj(E + 0x3828, 0xd0 * 0x23), vp_obj(E + 0x54d8, 8);
    {   /* the keys' job mask functions [[K+0x50]+0x10]: E's 0x23 keys and the probe set's */
        uint64_t ks[0x23 + 256];
        uint32_t nk = 0, np = 0;
        for (uint32_t i = 0; i < 0x23; i++) ks[nk++] = E + 0x3828 + 0xd0ull * i + 8;
        const uint64_t X = rq(L + 0x30f0);
        if (X && sread(X + 0x248, &np, 4) && np <= 256)
            for (uint32_t j = 0; j < np; j++) ks[nk++] = rq(X + 0x250) + 0xc0ull * j;
        for (uint32_t i = 0; i < nk; i++) {
            const uint64_t vt = rq(ks[i] + 0x50);
            if (!vt) continue;
            const uint64_t kr[2] = {ks[i], guest_of(hos_code_ptr_as_guest(rq(vt + 0x10)))};
            snap_record(SNAP_KEY_MASK_FN, kr, sizeof kr);
        }
    }
    vp_observer(E), vp_pass(E);
    {   /* the probe set's pass X+0x258 (the env cube's key jobs' P), as E's */
        const uint64_t X = rq(L + 0x30f0);
        if (X) vp_observer(X + 0x258), vp_pass(X + 0x258);
    }
    {   /* the view's queue set's queues (V+0x1d8, 6 x 0x100: their registered masks as at the call) */
        int8_t set = 0;
        uint32_t lim = 0;
        sread(E + 0x54df, &set, 1), sread(L + 0x3278, &lim, 4);
        vp_obj(rq(L + 0x3280) + 0x830ull * (lim > (uint32_t)(int32_t)set ? (uint32_t)(int32_t)set : 0u) + 0x1d8, 0x600);
    }
}
/* (f_83613830 (E, 0x13), the vfx emitter query, as pass_tone_target_gate's call returned it: {E, w0}) */
PATCH_AT(0x8360e05c, word(0x37000100), before, none, mirror_vfx_emitter_query, x20, w0) {
    if (!level() || !(snap_on() || fs_open())) return;
    const uint64_t r[2] = {x20, w0 & 1u};
    snap_record(SNAP_VFX_EMITTER_QUERY, r, sizeof r);
}
/* N11, the local shadows' lists (EB_LOCAL_SHADOW_LISTS_IN, its layout in hrhost/engine_blocks.h; hr runs libs
   gsys::SubmitModelShadowLists per model on them in hr/local_shadow_port.cpp and checks the lists against 0x21700 of the
   same present). cull_cpu_shapes' region F (0x8009fa6c, hooked at 0x8009fa70: x19 the model, past its test of the pass flags) and its
   out-of-line copy model_mgr_shadow_lists_submit 0x8051a9a0 (x1 the model) put the model's shapes into its local
   shadow's light pass list and casters' list; the cull jobs run them in parallel. The first region F of a present takes
   the lists (the managers, their slots and lights, the cull camera, the pass list and the queues' counts) before its own
   code; every region F takes its model. cull_occluder_aabb_test's answers (0x8009ffa8: x25 the light; 0x8051ac54: x22)
   are taken as they come. The present's records go out with 0x21700 (mirror_local_shadow) and are dropped there; only
   the presents 0x21700 is sent for take anything. (A cull job past its own region F while the first one copies the
   lists would show in the copy: U whether the jobs start together.) */
enum { kLslListsBuf = 0x80000, kLslModelsBuf = 0x200000 };
static uint8_t s_lsl_lists[kLslListsBuf];
static uint8_t s_lsl_models[kLslModelsBuf];
static struct lsl_answer s_lsl_answers[LSL_MAX_ANSWERS];
static volatile long long s_lsl_present = -1;
static volatile uint32_t s_lsl_lists_used, s_lsl_models_used, s_lsl_nmodels, s_lsl_nanswers, s_lsl_flags;
static int lsl_window(void) { return hos_present_count <= dump_present() && hos_present_count + 4 >= dump_present(); }
static void lsl_put(uint32_t *o, const void *v, uint32_t n) {
    if (*o + n > kLslListsBuf) { s_lsl_flags |= LSL_SHADOW_CUT; return; }
    memcpy(s_lsl_lists + *o, v, n), *o += n;
}
static void lsl_read(uint32_t *o, uint64_t a, uint32_t n) {
    if (*o + n > kLslListsBuf) { s_lsl_flags |= LSL_SHADOW_CUT; return; }
    if (!a || !sread(a, s_lsl_lists + *o, n)) memset(s_lsl_lists + *o, 0, n);
    *o += n;
}
/* (the lists of the present, before its first region F) */
static void lsl_lists(void) {
    struct lsl_header h;
    memset(&h, 0, sizeof h);
    h.version = LSL_VERSION, h.present = hos_present_count;
    const uint64_t S = g_scene_owner ? rq(g_scene_owner + 0x1e8) : 0;
    h.scene = S;
    if (S) h.shadow[0] = rq(S + 0xba8), h.shadow[1] = rq(S + 0xcc0), h.sign_source = rq(S + 0xb90);
    if (h.sign_source) sread(h.sign_source + 0xc, &h.sign_c, 4), sread(h.sign_source + 0x10, &h.sign_10, 4);
    uint32_t o = (uint32_t)sizeof h;
    for (int k = 0; k < 2; k++) {
        const uint64_t M = h.shadow[k];
        if (!M) continue;
        struct lsl_shadow s;
        memset(&s, 0, sizeof s);
        s.address = M;
        sread(M + 0xa88, &s.slot_count, 4), sread(M + 0xb10, &s.pass_list_count, 4);
        if (s.slot_count > LSL_MAX_SLOTS) s.slot_count = LSL_MAX_SLOTS, s_lsl_flags |= LSL_SHADOW_CUT;
        if (s.pass_list_count > LSL_MAX_LISTS) s.pass_list_count = LSL_MAX_LISTS, s_lsl_flags |= LSL_SHADOW_CUT;
        const uint64_t pool = rq(M + 0xb40);
        if (pool) sread(pool + 8, &s.pool_capacity, 4);
        lsl_put(&o, &s, sizeof s);
        lsl_read(&o, M, 0xc70);
        const uint64_t slots = rq(M + 0xa90);
        lsl_read(&o, slots, 0x20u * s.slot_count);
        for (uint32_t i = 0; i < s.slot_count; i++) {
            struct lsl_light l;
            memset(&l, 0, sizeof l);
            l.address = slots ? rq(slots + 0x20ull * i + 0x10) : 0;
            if (l.address) {
                sread(l.address + 0x5f8, &l.flags, 4), sread(l.address + 0x680, l.box, 0x18);
                sread(l.address + 0x7c0, &l.intensity, 4), sread(l.address + 0x7c8, &l.distance_fade, 4);
            }
            lsl_put(&o, &l, sizeof l);
        }
        lsl_read(&o, rq(M + 0xb00), 0x268);
        const uint64_t list = rq(M + 0xb18);
        lsl_read(&o, list, 0x10u * s.pass_list_count);
        for (uint32_t i = 0; i <= s.pass_list_count; i++) {
            const uint64_t Q = i < s.pass_list_count ? (list ? rq(list + 0x10ull * i + 8) : 0) : rq(M + 0xb28);
            lsl_read(&o, Q ? Q + 0x2c : 0, 4);
        }
        o = (o + 7) & ~7u;
    }
    if (o <= kLslListsBuf) memcpy(s_lsl_lists, &h, sizeof h);
    __atomic_store_n(&s_lsl_lists_used, o <= kLslListsBuf ? o : 0, __ATOMIC_RELEASE);
}
/* (one model at its region F) */
static void lsl_model(uint64_t m, uint8_t out_of_line) {
    if (!m || !hr.engine_block || !lsl_window()) return;
    const long long pc = hos_present_count;
    long long was = s_lsl_present;
    if (was != pc && __atomic_compare_exchange_n(&s_lsl_present, &was, pc, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) lsl_lists();
    struct lsl_model r;
    memset(&r, 0, sizeof r);
    r.model = m, r.out_of_line = out_of_line;
    const uint64_t vt = rq(m), P = rq(m + 0x38), mats = P ? rq(P + 8) : 0, X = rq(m + 0x80), ids = rq(m + 0x30), items = rq(m + 0x158);
    r.shape_getter = vt ? guest_of(hos_code_ptr_as_guest(rq(vt + 0x1f0))) : 0;
    r.submit = X && rq(X) ? guest_of(hos_code_ptr_as_guest(rq(rq(X) + 0x10))) : 0;
    if (P) sread(P + 0x2a, &r.pass_flags_any, 2);
    sread(m + 0x24, &r.shape_count, 2);
    if (r.shape_count > LSL_MAX_SHAPES) r.shape_count = LSL_MAX_SHAPES;
    if (rq(m + 0x40)) sread(rq(m + 0x40) + 0x64, &r.lod, 1);
    const uint64_t par = rq(m + 0x78) ? rq(rq(m + 0x78) + 0x18) : 0;
    r.has_params = par != 0;
    const uint32_t need = (uint32_t)sizeof r + 0x90 + (uint32_t)sizeof(struct lsl_shape) * r.shape_count;
    const uint32_t at = __atomic_fetch_add(&s_lsl_models_used, need, __ATOMIC_ACQ_REL);
    if (at + need > kLslModelsBuf) { __atomic_fetch_or(&s_lsl_flags, LSL_MODELS_DROPPED, __ATOMIC_RELAXED); return; }
    uint8_t *w = s_lsl_models + at;
    memset(w, 0, need);
    if (par) sread(par, w + sizeof r, 0x90);
    struct lsl_shape *sh = (struct lsl_shape *)(w + sizeof r + 0x90);
    for (uint32_t k = 0; k < r.shape_count; k++) {
        struct lsl_shape s;
        memset(&s, 0, sizeof s);
        if (ids) sread(ids + 2ull * k, &s.id, 2);
        s.item = items ? rq(items + 8ull * s.id) : 0;
        if (s.item) {
            s.owner = rq(s.item + 8);
            sread(s.item + 0x1a, &s.material_index, 2), sread(s.item + 0x1e, &s.flags, 2);
            if (mats) sread(mats + 0x14ull * s.material_index + 0xe, &s.pass_flags, 2);
            const uint64_t OP = s.owner ? rq(s.owner + 0x38) : 0, om = OP ? rq(OP + 8) : 0;
            if (om) sread(om + 0x14ull * s.material_index + 0x10, &s.state_class, 1);
        }
        memcpy(sh + k, &s, sizeof s);
    }
    memcpy(w, &r, sizeof r);   /* (the head last: the sender takes a record whose model is set) */
    __atomic_fetch_add(&s_lsl_nmodels, 1, __ATOMIC_ACQ_REL);
}
/* (0x8009fa70: 0x8009fa6c, region F's first instruction, is a branch target (from 0x8009fa18); x19 is unchanged there) */
PATCH_AT(0x8009fa70, word(0xb401e520), before, none, mirror_lsl_region_f, x19) { if (level()) lsl_model(x19, 0); }
PATCH_AT(0x8051a9a0, word(0xd503237f), before, none, mirror_lsl_submit, x1) { if (level()) lsl_model(x1, 1); }
static void lsl_answer(uint64_t L, uint32_t w0) {
    if (!level() || !hr.engine_block || !lsl_window()) return;
    const uint32_t i = __atomic_fetch_add(&s_lsl_nanswers, 1, __ATOMIC_ACQ_REL);
    if (i >= LSL_MAX_ANSWERS) { __atomic_fetch_or(&s_lsl_flags, LSL_ANSWERS_DROPPED, __ATOMIC_RELAXED); return; }
    s_lsl_answers[i].light = L, s_lsl_answers[i].result = w0;
}
PATCH_AT(0x8009ffa8, word(0x36000080), before, none, mirror_lsl_occluder, x25, w0) { lsl_answer(x25, w0); }
PATCH_AT(0x8051ac54, word(0x360009a0), before, none, mirror_lsl_occluder_b, x22, w0) { lsl_answer(x22, w0); }
/* (the present's records out with 0x21700, then dropped) */
static void lsl_send(void) {
    static uint8_t s_out[kLslListsBuf + kLslModelsBuf + sizeof s_lsl_answers];
    const uint32_t lists = __atomic_load_n(&s_lsl_lists_used, __ATOMIC_ACQUIRE);
    if (lists >= sizeof(struct lsl_header) && __atomic_load_n(&s_lsl_present, __ATOMIC_ACQUIRE) == hos_present_count) {
        struct lsl_header h;
        memcpy(&h, s_lsl_lists, sizeof h);
        uint32_t o = 0, mo = 0, n = 0;
        memcpy(s_out, s_lsl_lists, lists), o = lists;
        const uint32_t used = s_lsl_models_used < kLslModelsBuf ? s_lsl_models_used : kLslModelsBuf;
        while (mo + sizeof(struct lsl_model) <= used) {   /* (whole records only) */
            struct lsl_model r;
            memcpy(&r, s_lsl_models + mo, sizeof r);
            const uint32_t size = (uint32_t)sizeof r + 0x90 + (uint32_t)sizeof(struct lsl_shape) * r.shape_count;
            if (!r.model || mo + size > used) break;
            mo += size, n++;
        }
        memcpy(s_out + o, s_lsl_models, mo), o += mo;
        const uint32_t na = s_lsl_nanswers < LSL_MAX_ANSWERS ? s_lsl_nanswers : LSL_MAX_ANSWERS;
        memcpy(s_out + o, s_lsl_answers, sizeof(struct lsl_answer) * na), o += (uint32_t)sizeof(struct lsl_answer) * na;
        h.models = n, h.answers = na, h.flags |= s_lsl_flags;
        memcpy(s_out, &h, sizeof h);
        hr.engine_block(EB_LOCAL_SHADOW_LISTS_IN, h.present, s_out, o);
        static int logged;
        if (logged++ < 4)
            hos_log("model mirror: local shadow lists hand-over at present %lld: %u models, %u answers, flags %#x, %u bytes", h.present, n, na,
                    h.flags, o);
    }
    s_lsl_lists_used = 0, s_lsl_models_used = 0, s_lsl_nmodels = 0, s_lsl_nanswers = 0, s_lsl_flags = 0;
    __atomic_store_n(&s_lsl_present, -1, __ATOMIC_RELEASE);
}
static uint8_t s_lds_buf[0x60000];
static void lds_put(uint32_t *o, const void *v, uint32_t n) {
    if (*o + n > sizeof s_lds_buf) return;
    memcpy(s_lds_buf + *o, v, n), *o += n;
}
static void lds_read(uint32_t *o, uint64_t a, uint32_t n) {
    if (*o + n > sizeof s_lds_buf) return;
    if (!a || !sread(a, s_lds_buf + *o, n)) memset(s_lds_buf + *o, 0, n);
    *o += n;
}
PATCH_AT(0x80255c18, word(0xf9468476), before, none, mirror_local_shadow, x0, x2, x3, x4, x5, w6) {
    if (!level() || !hr.engine_block || !x0 || !x2 || hos_present_count > dump_present() || hos_present_count + 4 < dump_present()) return;
    const uint64_t M = x0, S = g_scene_owner ? rq(g_scene_owner + 0x1e8) : 0;
    {
        uint32_t lights = 0, slots = 0, lists = 0, models = 0;
        sread(M + 0xaa8, &lights, 4), sread(M + 0xa88, &slots, 4), sread(M + 0xb10, &lists, 4), sread(M + 0xb30, &models, 4);
        static int logged;
        if (logged++ < 16)
            hos_log("model mirror: local shadow pass at present %lld: %s scene, %u lights, %u slots, %u lists, %u caster models", (long long)hos_present_count,
                    S && M == rq(S + 0xba8) ? "main" : "another", lights, slots, lists, models);
    }
    if (S && M != rq(S + 0xba8)) return;   /* (the second scene's: it would take the place of the main one's) */
    uint32_t o = 0;
    const uint64_t R = rq(x3 + 0xd08);
    uint8_t rgate = 0; uint32_t rvar = 0;
    if (R) sread(R + 0x248, &rgate, 1), sread(R + 0x268, &rvar, 4);
    lds_put(&o, &rgate, 1), lds_put(&o, &rvar, 4), lds_put(&o, &w6, 4);
    lds_read(&o, (uint64_t)&g_84e9f6b8, 4);
    const uint64_t G = g_84e9fca8;   /* (the graphics object) */
    lds_read(&o, G ? G + 0x9cc : 0, 4);
    lds_read(&o, x2 + 8, 1);
    lds_read(&o, M + 0xaa8, 4), lds_read(&o, M + 0xad4, 1), lds_read(&o, M + 0xad8, 8), lds_read(&o, M + 0xb10, 4);
    lds_read(&o, M + 0xb4c, 8), lds_read(&o, M + 0xbc8, 1), lds_read(&o, M + 0xc08, 4), lds_read(&o, M + 0xc0c, 4);
    lds_read(&o, M + 0xc60, 4);
    const uint64_t a50 = rq(M + 0xa50), prog = a50 ? rq(a50 + 8) : 0, opts = prog ? rq(prog + 0x30) : 0;
    lds_read(&o, prog ? prog + 0x18 : 0, 4), lds_read(&o, prog ? prog + 0x28 : 0, 4);
    for (int k = 0; k < 16; k++) lds_read(&o, opts ? opts + 0x28ull * k + 0x20 : 0, 2);
    const uint64_t cam = rq(x2 + 0x18), vt5 = rq(x5);
    lds_read(&o, cam ? cam + 0x30 : 0, 0x30), lds_read(&o, x4 ? x4 + 8 : 0, 0x30);
    lds_read(&o, x5 + 0x98, 4), lds_read(&o, x5 + 0x9c, 4), lds_read(&o, x5 + 0xa0, 4), lds_read(&o, x5 + 0xb0, 4);
    lds_read(&o, vt5 ? vt5 + 0x20 : 0, 8), lds_read(&o, vt5 ? vt5 + 0x28 : 0, 8), lds_read(&o, vt5 ? vt5 + 0x30 : 0, 8), lds_read(&o, vt5 ? vt5 + 0x40 : 0, 8);
    lds_read(&o, rq(x2 + 0x48), 0x68), lds_read(&o, rq(x2 + 0xc0), 0x68), lds_read(&o, rq(x2 + 0xc8), 0x68);
    uint32_t nl = 0, np = 0, nc = 0;
    sread(M + 0xaa8, &nl, 4), sread(M + 0xb10, &np, 4), sread(M + 0xb30, &nc, 4);
    if (nl > 128) nl = 0;
    if (np > 32) np = 0;
    if (nc > 0x400) nc = 0;
    lds_put(&o, &nl, 4);
    const uint64_t lights = rq(M + 0xab0);
    for (uint32_t i = 0; i < nl; i++) {
        const uint64_t E = lights ? rq(lights + 8ull * i) : 0, L = E ? rq(E + 0x10) : 0;
        lds_read(&o, E ? E + 8 : 0, 4), lds_put(&o, &L, 8), lds_read(&o, L ? L + 0x100 : 0, 0x770);
    }
    lds_put(&o, &np, 4);
    const uint64_t pl = rq(M + 0xb18);
    for (uint32_t i = 0; i < np; i++) {
        const uint64_t V = pl ? rq(pl + 16ull * i) : 0, Q = pl ? rq(pl + 16ull * i + 8) : 0;
        lds_put(&o, &V, 8), lds_read(&o, V ? V + 8 : 0, 1), lds_read(&o, V ? V + 0xa : 0, 1), lds_read(&o, V ? V + 0xc : 0, 2);
        lds_read(&o, V ? V + 0x4d0 : 0, 8), lds_put(&o, &Q, 8);
        lds_read(&o, Q ? Q + 0x10 : 0, 4), lds_read(&o, Q ? Q + 0x14 : 0, 4), lds_read(&o, Q ? Q + 0x1c : 0, 4);
        lds_read(&o, Q ? Q + 0x2c : 0, 4), lds_read(&o, Q ? Q + 0x30 : 0, 4), lds_read(&o, Q ? Q + 0x40 : 0, 4);
        snap_queue(Q);   /* (at the compared present: its records, key records and recorded jobs, EB_GUEST_OBJECTS) */
    }
    lds_put(&o, &nc, 4);
    const uint64_t cm = rq(M + 0xb38);
    for (uint32_t i = 0; i < nc; i++) lds_read(&o, cm ? cm + 8ull * i : 0, 8);
    hr.engine_block(0x21700, hos_present_count, s_lds_buf, o);
    lsl_send();
}
/* ---- vegetation_ctx_update 0x80587c80's inputs (hr/port/foliage/ctx_update.h CtxState, CtxView, CtxArgs, CtxScene,
   CtxGlobals), engine block EB_FOLIAGE_CTX_IN | j (j the view: (x1 - [C+0x2a0]) / 0x498), at the compared present:
   taken at its entry (x0 C, x1 the view, x2 the args, sp the entry sp), the wind vfunc's results at its two calls
   (0x8058b35c: x0 the 4 words of vfunc +0x148(W, 0); 0x8058c200 (past the adrp at 0x8058c1fc): of (W, 1)); sent at
   cull_frame_begin 0x80587ae0 after its loop over the views (mirror_foliage_ctx). Layout (struct fol_ctx_in, then the
   bytes): the args' 0x32 bytes; the view's 0x498 bytes, [view+0x470] 12 floats, [view+0x478] 16 floats; its copies
   [view+0x488] 0x88 x w[view+0x480] (at most 16); C's first 0x2ab0 bytes (C+0x118.. +0x2aa0: the state words,
   UboBindless +0x2a8, the object list +0x278 / +0x280, the light list selectors and arrays +0x3c8.. +0x13f8 + 2 x 0xb20,
   +0x2a3c, +0x2a40, +0x2a74, +0x2a90); the object inline at C+0x2a48 (0x48 bytes, again); the stage node A = [[C+0x2a90]+0x150] and its
   +0x40 / +0x48 children, 0x100 bytes each (zero when absent), then the objects their `$parent` chains reach (struct
   fol_ctx_in parent_*: at most FCI_PARENTS, 0x100 bytes each); the globals: F = [[g_84c9f2c8]] +0x2b0, +0x2b8 (8 bytes
   each), [[[g_84ca2e00]]+0x20], the 0x24 bytes at g_84d611dc (the three band parameters, as at the image address),
   f[[[[g_84c9e740]]+0x1e8]+0xef4]; the wind source W = [[[g_84c9e898]]+0x578], its default flag (vtable +0x148 ==
   [g_84cad020]) and its +0x12bc..+0x12db; the stack words the wind registers start from when W is absent (U: the frame's
   sp+0x13c..+0x14f, uninitialised, as at the entry: entry sp - 0x6c0 + 0x13c); the two vfunc results (16 bytes each,
   seen bits). Not taken: the light lists' nodes outside C, the gamedata flag tables and the environment value (hooks of
   the port; the check value is the UboCtx copy, 0x20f00) */
/* (struct fol_ctx_in: hrhost/engine_blocks.h) */
enum { kFciMax = sizeof(struct fol_ctx_in) + 0x400 + 0x498 + 0x70 + 16 * 0x88 + 0x2ab0 + 0x48 + 0x300 + FCI_PARENTS * 0x100 };
static uint8_t s_fci_buf[16][kFciMax];
static long long s_fci_present = -1;
static _Thread_local int s_fci_j = -1;
PATCH_AT(0x80587c80, word(0xd503237f), before, none, mirror_foliage_ctx_inputs, x0, x1, x2, sp) {
    s_fci_j = -1;
    if (!level() || !hr.engine_block || !x0 || !x1 || hos_present_count != dump_present()) return;
    const uint64_t views = rq(x0 + 0x2a0);
    if (!views || x1 < views || (x1 - views) % 0x498 || (x1 - views) / 0x498 >= 16) return;
    const int j = (int)((x1 - views) / 0x498);
    if (s_fci_present != hos_present_count) {
        for (int k = 0; k < 16; k++) memset(s_fci_buf[k], 0, sizeof(struct fol_ctx_in));
        s_fci_present = hos_present_count;
    }
    uint8_t *b = s_fci_buf[j];
    static _Thread_local struct fol_ctx_in h;   /* (about 11 KB: off the stack) */
    memset(&h, 0, sizeof h);
    h.ctx = x0, h.view = x1, h.args = x2, h.view_index = (uint32_t)j;
    uint32_t o = sizeof h;
    o = (o + 7) & ~7u;
    memset(b + o, 0, 0x38), sread(x2, b + o, 0x32), o += 0x38;
    memset(b + o, 0, 0x498 + 0x70);
    sread(x1, b + o, 0x498), o += 0x498;
    sread(rq(x1 + 0x470), b + o, 0x30), o += 0x30;
    sread(rq(x1 + 0x478), b + o, 0x40), o += 0x40;
    int32_t nc = 0;
    sread(x1 + 0x480, &nc, 4);
    if (nc < 0 || nc > 16) nc = 0;
    h.copies = (uint32_t)nc;
    const uint64_t cps = rq(x1 + 0x488);
    memset(b + o, 0, 0x88ull * nc);
    if (cps) sread(cps, b + o, 0x88u * (uint32_t)nc);
    o += 0x88u * (uint32_t)nc;
    memset(b + o, 0, 0x2ab0 + 0x48 + 0x300);
    sread(x0, b + o, 0x2ab0), o += 0x2ab0;
    sread(x0 + 0x2a48, b + o, 0x48);   /* (the object inline at C+0x2a48: f_82c1f8c0's x0 = C + 0x2a48, 0x805891c8) */
    o += 0x48;
    const uint64_t st = rq(x0 + 0x2a90), A = st ? rq(st + 0x150) : 0;
    if (A) {
        sread(A, b + o, 0x100);
        const uint64_t c40 = rq(A + 0x40), c48 = rq(A + 0x48);
        if (c40) sread(c40, b + o + 0x100, 0x100);
        if (c48) sread(c48, b + o + 0x200, 0x100);
        h.has_stage_node = 1;
        const uint64_t nodes[3] = {A, c40, c48};
        for (int k = 0; k < 3; k++) {
            const uint64_t lk = nodes[k] ? rq(nodes[k] + 0x18) : 0;
            if (lk) h.link_object[k] = rq(lk), sread(lk + 0xc, &h.link_gen[k], 4);
        }
    }
    o += 0x300;
    /* (the `$parent` chains the update's inherited reads walk (agl::utl::FindParameterOwner): the objects the nodes'
       live links reach, their links' and the stage parameters' LodSettings, 0x100 bytes each after the nodes) */
    if (A) {
        h.node_addr[0] = A, h.node_addr[1] = rq(A + 0x40), h.node_addr[2] = rq(A + 0x48);
        for (uint32_t i = 0; i < 3 + h.parent_count; i++) {
            const uint64_t X = i < 3 ? h.node_addr[i] : h.parent_addr[i - 3];
            const uint8_t kind = i < 3 ? (uint8_t)(i != 0) : h.parent_kind[i - 3];
            if (!X) continue;
            const uint64_t lk = rq(X + 0x18);
            uint32_t lg = 0, xg = 0;
            if (lk) sread(lk + 0xc, &lg, 4);
            sread(X + 0x20, &xg, 4);
            const uint64_t reach[3] = {rq(X + 0x10) && lk && lg == xg ? rq(lk) : 0, kind == 0 ? rq(X + 0x40) : 0, kind == 0 ? rq(X + 0x48) : 0};
            for (int r = 0; r < 3; r++) {
                const uint64_t P = reach[r];
                int known = !P;
                for (uint32_t k = 0; k < 3 && !known; k++) known = h.node_addr[k] == P;
                for (uint32_t k = 0; k < h.parent_count && !known; k++) known = h.parent_addr[k] == P;
                if (known) continue;
                if (h.parent_count == FCI_PARENTS) {
                    h.parents_cut = 1;
                    continue;
                }
                const uint32_t n = h.parent_count++;
                h.parent_addr[n] = P, h.parent_kind[n] = r == 0 ? kind : 1;
                memset(b + o + 0x100u * n, 0, 0x100), sread(P, b + o + 0x100u * n, 0x100);
                const uint64_t pl = rq(P + 0x18);
                if (pl) h.parent_link_object[n] = rq(pl), sread(pl + 0xc, &h.parent_link_gen[n], 4);
            }
        }
        o += 0x100u * h.parent_count;
    }
    const uint64_t F = g_84e42540;
    if (F) sread(F + 0x2b0, &h.flags_2b0, 8), sread(F + 0x2b8, &h.flags_2b8, 8);
    const uint64_t X = g_84eb7dd8;
    if (X) sread(X + 0x20, &h.w_2e00_20, 4);
    memcpy(h.bands, g_84d611dc, sizeof h.bands);
    const uint64_t S = g_scene_owner, S2 = S ? rq(S + 0x1e8) : 0;
    if (S2) sread(S2 + 0xef4, &h.ef4, 4);
    const uint64_t E = g_84e9eab0, W = E ? rq(E + 0x578) : 0;
    h.wind_source = W, h.has_wind = W != 0;
    if (W) {
        const uint64_t vt = rq(W);
        h.wind_default = vt && rq(vt + 0x148) == CODE_PTR(f_wind_entry_get);
        sread(W + 0x12bc, h.wind, sizeof h.wind);
    }
    sread(sp - 0x6c0 + 0x13c, h.wind_stack, sizeof h.wind_stack);
    for (int k = 0; k < 17; k++) {
        if (k < 16 && k >= nc) continue;
        const uint64_t obj = k < 16 ? cps + 0x88ull * k : x0 + 0x2a8;
        if (k < 16 && !cps) continue;
        const uint64_t m10p = rq(obj + 0x10), mt = m10p ? rq(m10p) : 0, vt = rq(obj), m38 = rq(obj + 0x38), m10 = m38 ? rq(m38 + 0x10) : 0;
        for (int m = 0; m < 16 && mt; m++) sread(mt + 0xcull * m + 4, &h.blk[k].offset[m], 4), sread(mt + 0xcull * m + 0xa, &h.blk[k].type[m], 1);
        h.blk[k].align_slot = vt ? guest_of(hos_code_ptr_as_guest(rq(vt + 0x28))) : 0;
        h.blk[k].cpu_base = m10 ? rq(m10 + 0x100) : 0;
    }
    for (int k = 0; k < 2; k++) {
        const uint64_t P = x0 + 0x3d0 + 0x800ull * k, L = x0 + 0x13f8 + 0xb20ull * k;
        uint64_t n = rq(P + 8);
        for (uint32_t i = 0; n && n != P && i < 64; i++, n = rq(n + 8)) sread(n - 0x18, h.points[k][i], 0x18), h.point_count[k] = i + 1;
        n = rq(L + 8);
        for (uint32_t i = 0; n && n != L && i < 64; i++, n = rq(n + 8)) sread(n - 0x28, h.lines[k][i], 0x28), h.line_count[k] = i + 1;
    }
    h.size = o;
    memcpy(b, &h, sizeof h);
    s_fci_j = j;
}
static void fci_wind(uint32_t k, uint64_t p) {
    const int j = s_fci_j;
    if (j < 0 || !p || s_fci_present != hos_present_count) return;
    struct fol_ctx_in *h = (struct fol_ctx_in *)(void *)s_fci_buf[j];
    if (h->seen >> k & 1) return;
    sread(p, h->wind_call[k], 16);
    h->seen |= 1u << k;
}
PATCH_AT(0x80588b98, word(0xf9408bf4), before, none, mirror_foliage_ctx_probes, sp, s12, x25) {
    const int j = s_fci_j;
    if (j < 0 || s_fci_present != hos_present_count) return;
    struct fol_ctx_in *h = (struct fol_ctx_in *)(void *)s_fci_buf[j];
    if (h->probe_seen & 1) return;
    sread(sp + 0xe8, &h->flags_e8, 4), sread(sp + 0x108, &h->env_108, 4);
    /* (scn's words after the context objects' updates (B), as the copy loop reads them) */
    const uint64_t scn = rq(x25 + 0x338);
    if (scn) {
        sread(scn + 0xc20, h->scn_c20, sizeof h->scn_c20), sread(scn + 0xd50, h->scn_d50, sizeof h->scn_d50);
        sread(scn + 0xe88, h->scn_e88, sizeof h->scn_e88);
        for (int k = 0; k < 4; k++) {
            const uint64_t R = scn + 0x598 + 0x90ull * (uint64_t)(k >> 1) + 0x48ull * (uint64_t)(k & 1);
            sread(R + 8, &h->unit_flags[k], 1), sread(R + 0x20, &h->unit_count[k], 4);
        }
        for (int u = 0; u < 6; u++) sread(scn + 0x878 + 0x130ull * u + 8, &h->grid_loaded[u], 1), sread(scn + 0x878 + 0x130ull * u + 0x14, &h->grid_cells[u], 4);
    }
    memcpy(&h->s12, &s12, 4);
    h->probe_seen |= 1;
}
PATCH_AT(0x8058b35c, word(0xaa0003e8), before, none, mirror_foliage_ctx_wind0, x0) { fci_wind(0, x0); }
PATCH_AT(0x8058c200, word(0xf940abf9), before, none, mirror_foliage_ctx_wind1, x0) { fci_wind(1, x0); }
static void fci_send(void) {
    if (s_fci_present != hos_present_count || !hr.engine_block) return;
    for (int j = 0; j < 16; j++) {
        const struct fol_ctx_in *h = (const struct fol_ctx_in *)(const void *)s_fci_buf[j];
        if (!h->ctx || !h->size) continue;
        hr.engine_block(EB_FOLIAGE_CTX_IN | (uint32_t)j, hos_present_count, s_fci_buf[j], h->size);
        hos_log("model mirror: foliage ctx inputs view %d at present %lld: %u bytes, %u copies, wind source %#llx (default %u), wind calls seen %#x",
                j, (long long)hos_present_count, h->size, h->copies, (unsigned long long)h->wind_source, h->wind_default, h->seen);
    }
    s_fci_present = -1;
}
static uint8_t s_ctx_buf[0x1000];
PATCH_AT(0x80587ae0, word(0x8b080260), before, none, mirror_foliage_ctx, x19) {
    if (level()) fci_send();
    if (!level() || !hr.engine_block || !x19 || hos_present_count > dump_present() || hos_present_count + 4 < dump_present()) return;
    uint32_t nobj = 0;
    sread(x19 + 0x298, &nobj, 4);
    const uint64_t objs = rq(x19 + 0x2a0);
    if (!objs || nobj > 16) return;
    for (uint32_t j = 0; j < nobj; j++) {
        const uint64_t obj = objs + 0x498ull * j;
        uint32_t nc = 0;
        sread(obj + 0x480, &nc, 4);
        const uint64_t cps = rq(obj + 0x488);
        if (!cps || nc > 16) continue;
        for (uint32_t i = 0; i < nc; i++) {
            const uint64_t B = cps + 0x88ull * i, cpu = rq(B + 0x18);
            uint32_t size = 0;
            sread(B + 0x40, &size, 4);
            if (!cpu || !size || size > sizeof s_ctx_buf || !hos_guest_range(cpu, size)) continue;
            memcpy(s_ctx_buf, GP(cpu), size);
            hr.engine_block(0x20f00 | j << 4 | i, hos_present_count, s_ctx_buf, size);
        }
    }
}
PATCH_AT(0x805879e0, word(0xd503237f), before, none, mirror_foliage_frame, x0) {
    if (!level() || !hr.foliage_frame) return;
    uint8_t flags[0x32] = {0};
    float wind[8] = {0}, step = 0;
    const uint64_t F = g_84e42540;
    if (F) sread(F + 0x140, flags, sizeof flags);
    const uint64_t P = g_oot_ring_owner;
    if (P) sread(P + 0x10, &step, 4);
    const uint64_t E = g_84e9eab0;
    const uint64_t W = E ? rq(E + 0x578) : 0;
    if (W) {
        const uint64_t vt = rq(W);
        const uint64_t fn = vt ? rq(vt + 0x148) : 0;
        if (fn == CODE_PTR(f_wind_entry_get)) sread(W + 0x12bc, wind, sizeof wind);
        else {
            static int said;
            if (!said) said = 1, hos_log("model mirror: foliage frame: the wind object's vfunc +0x148 is %#llx, not the default: wind left 0", (unsigned long long)fn);
        }
    }
    hr.foliage_frame(wind, step, flags);
    foliage_blocks_handover();
}

/* (the cross-check: the engine's main view takes them in f_8035a240 (job_calc_runner): view 0 from the layer L =
   [pipeline+0x5f0], x2 = [L+0x78]+8 the view matrix, x3 = [L+0x80] the projection) */
PATCH_AT(0x8035a2d4, word(0x9400004f), before, none, mirror_camera_taken, x2, x3) {
    if (!level() || !hr.check_camera || !x3) return;
    float rows[12], p[9], q[6];
    if (!sread(x2, rows, sizeof rows) || !sread(x3 + 0x98, p, sizeof p)) return;
    q[0] = p[0], q[1] = p[1], q[2] = p[2], q[3] = p[6], q[4] = p[7], q[5] = p[8];
    hr.check_camera(x2 - 8, rows, x3, q);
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


/* (each object is read in one block, so a snapshot of a few thousand placements stays a few thousand reads) */
static uint8_t s_nodes[kMaxNodes * 0x38];
static uint8_t s_vchk[16384 * 16];
static uint32_t s_vchk_n;
static uint64_t s_iptr[kMaxInstances];

/* (each ModelUnit once per snapshot: the pre-actor manager's two groups hold the same ones) */
enum { kSeen = 1 << 14 };
static uint64_t s_seen[kSeen];
static int first_visit(uint64_t mu) {
    for (uint32_t h = (uint32_t)(mu >> 4) * 2654435761u >> 18, i = 0; i < kSeen; i++, h = (h + 1) & (kSeen - 1)) {
        if (s_seen[h] == mu) return 0;
        if (!s_seen[h]) return s_seen[h] = mu, 1;
    }
    return 0;
}
/* (the engine's bone local records and visibility words of one ModelUnit, handed to the mirror's cross-check) */
enum { kMaxBones = 1024 };
static uint8_t s_rec[kMaxBones * 0x60];
static void check_model(uint64_t mu, uint64_t bone_words, uint64_t shape_words) {
    const uint64_t SK = rq(mu + 0xf8), res = SK ? rq(SK) : 0, recs = SK ? rq(SK + 0x18) : 0;
    uint16_t nb = 0;
    if (res) sread(res + 0x38, &nb, 2);
    if (nb > kMaxBones) nb = kMaxBones;
    if (recs && nb && sread(recs, s_rec, 0x60ull * nb))
        for (uint32_t b = 0; b < nb; b++) {
            const uint8_t *r = s_rec + 0x60ull * b;
            float rows[12], sc[3], col[4][4];
            memcpy(sc, r + 0x10, sizeof sc);
            memcpy(col, r + 0x20, sizeof col);
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 4; j++) rows[i * 4 + j] = col[j][i];
            hr.check_bone(mu, b, rows, sc, fw(r, 0));
        }
    /* (the bone world matrices [SK+0x20] + 0x40 b, columns, which the world pass wrote: for hr's skeleton pass) */
    const uint64_t worlds = SK ? rq(SK + 0x20) : 0;
    if (worlds && nb && hr.check_bone_world && sread(worlds, s_rec, 0x40ull * nb))
        for (uint32_t b = 0; b < nb; b++) {
            float col[4][4], rows[12];
            memcpy(col, s_rec + 0x40ull * b, sizeof col);
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 4; j++) rows[i * 4 + j] = col[j][i];
            hr.check_bone_world(mu, b, rows);
        }
    uint32_t bw[kMaxBones / 32], sw[8];
    const uint32_t nbw = bone_words && sread(bone_words, bw, 4ull * ((nb + 31) / 32)) ? (nb + 31) / 32 : 0;
    uint32_t nsw = 8;
    while (nsw && !(shape_words && sread(shape_words, sw, 4ull * nsw))) nsw /= 2;
    hr.check_visibility(mu, bw, nbw, sw, nsw);
}
/* (the unit's material value stores as they are at the hand-over: the values every writer since the unit's creation
   left (a parameter set once at the actor's first calc included, before the mirror's hooks saw it). Per material m <
   h[mu+0xf6] (the count, vfunc +0xc8 f_80519830): the copy MC = [[mu+0x110] + 8m] when [mu+0x110] is set, else
   [mu+0x108] + 0x80m (model_unit_material_param_set 0x80513420..0x80513430, 0x80513490), its store [MC+0x48]
   (0x8051347c), handed over as parameter ~0 with the store's first bytes (up to 0x800; the host clips to the file's
   param size)) */
static uint8_t s_store[0x800];
static void unit_param_stores(uint64_t mu) {
    if (!hr.material_param) return;
    uint16_t nm = 0;
    if (!sread(mu + 0xf6, &nm, 2)) return;
    if (nm > 64) nm = 64;
    const uint64_t q108 = rq(mu + 0x108), q110 = rq(mu + 0x110);
    for (uint32_t i = 0; i < nm; i++) {
        const uint64_t mc = q110 ? rq(q110 + 8ull * i) : (q108 ? q108 + 0x80ull * i : 0);
        const uint64_t st = mc ? rq(mc + 0x48) : 0;
        if (!st) continue;
        uint32_t n = sizeof s_store;
        while (n >= 0x40 && !sread(st, s_store, n)) n >>= 1;
        if (n >= 0x40) hr.material_param(mu, i, ~0u, s_store, n);
    }
}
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
        m->model = mu, m->node = i, m->impl = impl_of(fq(M, 0));
        m->parent = fh(node, 0x18), m->parent_bone = fh(node, 0x1a), m->node_flags = node[0x1e];
        m->scene_id = (int32_t)fw(M, 0xb0);
        unit_name(mu, s_names[k], sizeof s_names[k]);
        m->name = s_names[k];
        unit_param_stores(mu);
        const uint64_t shapes = fq(M, 0xe8), bones = fq(M, 0xe0);
        if (!shapes || !sread(shapes, m->shape_bits, sizeof m->shape_bits)) memset(m->shape_bits, 0xff, sizeof m->shape_bits);
        if (!bones || !sread(bones, m->bone_bits, sizeof m->bone_bits)) memset(m->bone_bits, 0xff, sizeof m->bone_bits);
        m->unit_flags = fh(M, 0x12);
        if (first_visit(mu)) {
            wrap(mu);
            check_model(mu, fq(M, 0xe0), fq(M, 0xe8));
        }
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
                /* (the check value: view 0's record [I+8], its visibility mask +0x08 and LOD +0x14, block 0x21310,
                   16 bytes {I, w mask, b LOD}, the cull's result, compared only) */
                if (s_vchk_n < 16384) {
                    uint8_t V[0x18];
                    const uint64_t vr = fq(I, 8);
                    if (vr && sread(vr, V, sizeof V)) {
                        uint8_t *o = s_vchk + 16ull * s_vchk_n++;
                        memset(o, 0, 16), memcpy(o, &s_iptr[j], 8), memcpy(o + 8, V + 8, 4), o[12] = V[0x14];
                    }
                }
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

/* (the draw tests' engine fields at the fence, for each node of each shown group: the run request of "What makes a model
   draw", read after the frame's walk; a cross-check, not the mirror's input. mirror_drawtests.tsv in the run folder) */
static uint64_t s_list[8192];
static int in_list(uint64_t list, uint32_t n, uint64_t g) {
    if (!list || !n) return 0;
    if (n > 8192) n = 8192;
    if (!sread(list, s_list, 8ull * n)) return -1;
    for (uint32_t i = 0; i < n; i++)
        if (s_list[i] == g) return 1;
    return 0;
}
static uint8_t s_scene[0x3278];
/* ---- the draw request (docs/graphics/injection.md "Who puts a group in the walk lists"): game logic appends the
   groups it wants drawn to its scene's walk list k = b g+0x24a each frame, through model_group_walk_list_add
   0x803f2d60 or a copy of it inlined in its caller. Each hook sits on the copy's store of g into the list (reached
   only when (b g+0x241 & 3) == 0, w[g+0x20] > 0, the scene's +0x3200 bit 0 and the list has room); the copies are the
   functions that load the capacity [S + 0x3244 + 0x10 k] (re field 0x3244: nine functions, ten stores) */
static uint64_t s_walk_win[1024];
static uint32_t s_walk_win_n;
static os_mutex s_walk_lock;
static void walk_add(uint64_t g) {
    /* (debug.watch roots, each once: $wscene the first requested group's scene (its walk lists); $navi / $redead /
       $peahat the skeleton object of the first unit of that name requested for drawing (its name is known by then),
       for its bone records' writers; with the calculator fields [SK+0x50], h[SK+0x4a] and the delegate [mu+0x170],
       [mu+0x178] logged) */
    static int roots_done, wscene;
    if (!wscene && rq(g + 0x60)) wscene = 1, texwatch_root_set("wscene", rq(g + 0x60));
    if (roots_done != 7) {
        static const char *const kRoot[3][2] = {{"Npc_Navi", "navi"}, {"Enemy_ReDead", "redead"}, {"Enemy_Peahat", "peahat"}};
        const uint64_t nodes = rq(g + 0x18), mu = nodes ? rq(nodes) : 0;
        char name[128] = "";
        if (mu) unit_name(mu, name, sizeof name);
        for (int i = 0; i < 3; i++) {
            const uint64_t sk = mu ? rq(mu + 0xf8) : 0;
            if (roots_done >> i & 1 || strcmp(name, kRoot[i][0]) || !sk) continue;
            roots_done |= 1 << i, texwatch_root_set(kRoot[i][1], sk);
            if (i == 2) s_peahat_sk = sk;
            uint16_t b4a = 0;
            sread(sk + 0x4a, &b4a, 2);
            hos_log("model mirror: $%s = SK %#llx of %s unit %#llx: [SK+0x50] %#llx h[SK+0x4a] %u; delegate [mu+0x170] %#llx [mu+0x178] %#llx",
                    kRoot[i][1], (unsigned long long)sk, name, (unsigned long long)mu, (unsigned long long)rq(sk + 0x50), b4a,
                    (unsigned long long)rq(mu + 0x170), (unsigned long long)rq(mu + 0x178));
        }
    }
    uint8_t k = 0;
    sread(g + 0x24a, &k, 1);
    hr.walk_add(g, k);
    const long long at = dump_present();
    if (at < 0 || hos_present_count != at) return;   /* (the census: the requests of the dump's window) */
    os_mutex_lock(&s_walk_lock);
    if (s_walk_win_n < 1024) s_walk_win[s_walk_win_n++] = g;
    os_mutex_unlock(&s_walk_lock);
}
PATCH_AT(0x803f2db0, word(0xf829d900), before, none, mirror_walk_add, x0) { if (level()) walk_add(x0); }
PATCH_AT(0x800d02e8, word(0xf82fd9d0), before, none, mirror_walk_calc_a, x16) { if (level()) walk_add(x16); }
PATCH_AT(0x800d12dc, word(0xf82fd9d0), before, none, mirror_walk_calc_b, x16) { if (level()) walk_add(x16); }
PATCH_AT(0x80224e60, word(0xf82ad928), before, none, mirror_walk_80224c80, x8) { if (level()) walk_add(x8); }
PATCH_AT(0x8034ed18, word(0xf82ad928), before, none, mirror_walk_dynres, x8) { if (level()) walk_add(x8); }
PATCH_AT(0x80409d90, word(0xf829d917), before, none, mirror_walk_80406b80, x23) { if (level()) walk_add(x23); }
PATCH_AT(0x8042a6dc, word(0xf82ad928), before, none, mirror_walk_804295a0, x8) { if (level()) walk_add(x8); }
PATCH_AT(0x8052436c, word(0xf82ad928), before, none, mirror_walk_805242e0, x8) { if (level()) walk_add(x8); }
PATCH_AT(0x82c49150, word(0xf82ad928), before, none, mirror_walk_82c490c0, x8) { if (level()) walk_add(x8); }
PATCH_AT(0x8325d660, word(0xf829d915), before, none, mirror_walk_8325c580, x21) { if (level()) walk_add(x21); }

/* ---- view bit 0 of w[mu+8] (docs/graphics/injection.md "Who clears view bit 0"): actor_model_state_update 0x800d43d0
   writes it from the actor's draw state D (x28) +0xe5 for the units of the holder's main group (0x800d6c00 clear,
   0x800d8dc0 set) and of every group of its holder list (0x800d6fc0 clear, 0x800d6fe8 set). The census keeps mu -> D */
enum { kViewD = 4096 };
static struct { uint64_t mu, D; } s_view_d[kViewD];
static void view_bit0(uint64_t mu, uint32_t w, uint64_t D) {
    hr.model_view_bit0(mu, (int)(w & 1));
    uint32_t h = (uint32_t)((mu >> 4 ^ mu >> 16) % kViewD);
    for (uint32_t i = 0; i < 16; i++, h = (h + 1) % kViewD)
        if (!s_view_d[h].mu || s_view_d[h].mu == mu) {
            s_view_d[h].mu = mu, s_view_d[h].D = D;
            break;
        }
}
static uint64_t view_d_of(uint64_t mu) {
    uint32_t h = (uint32_t)((mu >> 4 ^ mu >> 16) % kViewD);
    for (uint32_t i = 0; i < 16; i++, h = (h + 1) % kViewD)
        if (s_view_d[h].mu == mu) return s_view_d[h].D;
    return 0;
}
/* ---- the terrain module's handover. tera_scene_load_tscb 0x80a34fa0 (scene, ..., data, size, name, flag): x0 the tera
   scene, x4 the name as f_80a38110 made it ({char *, capacity}: the load's file path, extension cut); its one caller
   f_80a38110 is called only from f_80b0c4e0 (+0x694), the module's scene load */
PATCH_AT(0x80a34fa0, word(0xd503237f), before, none, mirror_terrain_scene, x0, x4) {
    if (!level()) return;
    char path[264] = "";
    const uint64_t p = rq(x4);
    if (p) sread(p, path, sizeof path - 1);
    path[sizeof path - 1] = 0;
    hos_log("model mirror: terrain scene %#llx loads \"%s\" at present %lld", (unsigned long long)x0, path, (long long)hos_present_count);
    hr.terrain_scene(x0, path);
    static int rooted;
    if (!rooted) rooted = 1, texwatch_root_set("tscene", x0);   /* (the debug.watch root $tscene: the first tera scene) */
}
/* (tera_scene_game_setup: the scene's offset scene+0x30 is its actor's position: x8 x and y, w9 z; x24 its component: +0x48 the
   ending of the colour files, +0x50 of the baked light files) */
PATCH_AT(0x82ee3664, word(0xf9001a88), before, none, mirror_terrain_offset, x20, x24, x8, w9) {
    if (!level() || !hr.terrain_scene_placed) return;
    float o[3];
    const uint32_t z = w9;
    memcpy(o, &x8, 8), memcpy(o + 2, &z, 4);
    char colour[32] = "", bake[32] = "";
    const uint64_t c = rq(x24 + 0x48), b = rq(x24 + 0x50);
    if (c) sread(c, colour, sizeof colour - 1);
    if (b) sread(b, bake, sizeof bake - 1);
    hos_log("model mirror: terrain scene %#llx offset %g %g %g, colour files \"%s\", bake files \"%s\" at present %lld", (unsigned long long)x20,
            o[0], o[1], o[2], colour, bake, (long long)hos_present_count);
    hr.terrain_scene_placed(x20, o, bake);
}
/* tera_scene_view_update 0x80a3ba20 (s0 the LOD scale, x0 the scene, w1 the view index, w2 the mask), called per frame
   and view from f_8079d830 */
PATCH_AT(0x80a3ba20, word(0xb9400008), before, none, mirror_terrain_view, s0, x0, w1) {
    if (!level()) return;
    hr.terrain_view(x0, (uint32_t)w1, s0);
}
/* The LOD centre. f_80b0df00 (scene, view, &centre, priority, flag) stores the centre into the view entry when its
   priority is not below the entry's (0x80b0e004..0x80b0e018: x21 the scene, x23 the entry, x19 the centre's address);
   its callers are the module's scene load f_80b0ce10 (+0x4a4) and f_80b0de10 (a command's slot, pointer 0x84bcb088).
   tera_scene_view_update takes the pending centre into the current one at 0x80a3bb38 (hooked at 0x80a3bb3c, the next instruction: 0x80a3bb38 is a branch target; x19 the scene, x21 the entry) */
PATCH_AT(0x80b0e00c, word(0xf9400268), before, none, mirror_terrain_centre_set, x19, x21, x23) {
    if (!level()) return;
    float c[3] = {0, 0, 0};
    sread(x19, c, sizeof c);
    static int lines;
    if (lines < 8 || (hos_present_count >= dump_present() - 2 && hos_present_count <= dump_present() && lines < 40)) {
        lines++;
        hos_log("model mirror: terrain centre set: scene %#llx entry %#llx (%g, %g, %g) at present %lld", (unsigned long long)x21,
                (unsigned long long)x23, c[0], c[1], c[2], (long long)hos_present_count);
    }
    hr.terrain_centre_set(x21, x23, c);
}
/* f_802320b0 (an actor's terrain component, from actor_model_calc +0x3184) sets the centre too, with priority 1, inlined
   (0x80232580..0x80232598: when the entry's priority w[entry+0x14] < 2; s8, s9, s10 the centre, x21 the entry). In the
   steady state it is the only writer (mirror_draw_19's watch on the entry's +0x1c). Its centre is
   [[g_84c9ea58]+0x2b8]+0x38 when the module's scene is this one, else the other branches of f_802320b0 */
PATCH_AT(0x80232590, word(0x2d03a6a8), before, none, mirror_terrain_centre_set_actor, s8, s9, s10, x21) {
    if (!level()) return;
    const float c[3] = {s8, s9, s10};
    hr.terrain_centre_set(0, x21, c);
}
PATCH_AT(0x80a3bb3c, word(0xaa1503e2), before, none, mirror_terrain_centre_take, x19, x21) {
    if (!level()) return;
    hr.terrain_centre_take(x19, x21);
}
/* f_80a2ee50 (scene): the scene's destruction, from the module's unload f_80a2ea40 (which first drops it from the module's
   list [M+0x2d0]) and from f_8093ad10 */
PATCH_AT(0x80a2ee50, word(0xd503237f), before, none, mirror_terrain_unload, x0) {
    if (!level()) return;
    hos_log("model mirror: terrain scene %#llx unloaded at present %lld", (unsigned long long)x0, (long long)hos_present_count);
    hr.terrain_scene_unload(x0);
}
/* duplicated_model_setup 0x82e0b9d0 (the DuplicatedModel component) clears view bit 0 of its main group's units
   (0x82e0c518..0x82e0c588; x19 the component, [x19+0x18] the actor): counted from boot, the first 32 logged */
static uint32_t s_dup_clear;
PATCH_AT(0x82e0c584, word(0xb900094b), before, none, mirror_view_dup_clear, x10, x11, x19) {
    if (!level()) return;
    view_bit0(x10, (uint32_t)x11, 0);
    const uint32_t n = __atomic_add_fetch(&s_dup_clear, 1, __ATOMIC_RELAXED);
    if (n <= 32) {
        char name[128];
        unit_name(x10, name, sizeof name);
        hos_log("model mirror: duplicated_model_setup clears view bit 0 of %s unit %#llx (actor %#llx) at present %lld (hit %u)",
                *name ? name : "?", (unsigned long long)x10, (unsigned long long)rq(x19 + 0x18), (long long)hos_present_count, n);
    }
}
PATCH_AT(0x800d6c00, word(0xb900094b), before, none, mirror_view_main_clear, x10, x11, x28) { if (level()) view_bit0(x10, (uint32_t)x11, x28); }
PATCH_AT(0x800d8dc0, word(0xb900094b), before, none, mirror_view_main_set, x10, x11, x28) { if (level()) view_bit0(x10, (uint32_t)x11, x28); }
PATCH_AT(0x800d6fc0, word(0xb90009cf), before, none, mirror_view_list_clear, x14, x15, x28) { if (level()) view_bit0(x14, (uint32_t)x15, x28); }
PATCH_AT(0x800d6fe8, word(0xb90009cf), before, none, mirror_view_list_set, x14, x15, x28) { if (level()) view_bit0(x14, (uint32_t)x15, x28); }
/* The other writers of bit 0 of w[mu+8] (docs/graphics/injection.md "Other writers of bit 0"). actor_link_unit_view_bit0
   0x800d4120 (x1 = A) stores it at 0x800d42f8 and 0x800d431c (x0 mu, w8 the word; both branch targets of the
   instanced path's set, so hooked at the branch after each store): those two go to hr. f_83379c40 (0x83379c94: x9 mu, w10), f_82965d20 (0x82965d6c: x8, w9) and f_831e1cc0 (0x831e1da8: x8, w10)
   are logged only, until a run shows which of them hits the Carriage / HidingHoleCover / DrawBridge second units. Each
   site logs its first 16 hits and every hit on a unit of those three names (64 lines in all); actor_link_unit_view_bit0's
   lines carry its caller (x30 at entry) and the caller's x19 (the actor in actor_model_calc) */
static __thread uint64_t t_link_lr, t_link_x19, t_link_a;
PATCH_AT(0x800d4120, word(0xd503237f), before, none, mirror_view_link_entry, x1, x19, x30) {
    if (level()) t_link_lr = x30, t_link_x19 = x19, t_link_a = x1;
}
static void view_other(int site, uint64_t mu, uint32_t w) {
    static const char *const kSite[5] = {"actor_link_unit_view_bit0 0x800d42f8", "actor_link_unit_view_bit0 0x800d431c",
                                         "f_83379c40 0x83379c94", "f_82965d20 0x82965d6c", "f_831e1cc0 0x831e1da8"};
    static uint32_t hits[5], lines;
    const uint32_t n = __atomic_add_fetch(&hits[site], 1, __ATOMIC_RELAXED);
    char name[128] = "";
    unit_name(mu, name, sizeof name);
    const int named = strstr(name, "Carriage") || strstr(name, "HidingHoleCover") || strstr(name, "DrawBridge");
    if (!(n <= 16 || named) || __atomic_add_fetch(&lines, 1, __ATOMIC_RELAXED) > 64) return;
    if (site < 2)
        hos_log("model mirror: %s: %s unit %#llx word %#x (hit %u) at present %lld; A %#llx, caller %#llx, its x19 %#llx", kSite[site],
                *name ? name : "?", (unsigned long long)mu, w, n, (long long)hos_present_count, (unsigned long long)t_link_a,
                (unsigned long long)t_link_lr, (unsigned long long)t_link_x19);
    else
        hos_log("model mirror: %s: %s unit %#llx word %#x (hit %u) at present %lld", kSite[site], *name ? name : "?",
                (unsigned long long)mu, w, n, (long long)hos_present_count);
}
PATCH_AT(0x800d42fc, word(0x17ffffae), before, none, mirror_view_link_a, x0, x8) {
    if (!level()) return;
    hr.model_view_bit0(x0, (int)(x8 & 1));
    view_other(0, x0, (uint32_t)x8);
}
PATCH_AT(0x800d4320, word(0x17ffffb9), before, none, mirror_view_link_b, x0, x8) {
    if (!level()) return;
    hr.model_view_bit0(x0, (int)(x8 & 1));
    view_other(1, x0, (uint32_t)x8);
}
/* the cube probes' window: the 240 presents up to the dump (the env cube is not drawn every frame) */
static int cube_window(void) {
    return level() && hos_present_count <= dump_present() && hos_present_count + 240 >= dump_present();
}
/* ---- run request (census only, the dump's present): which tera view each pass draws and whether the occluder is
   valid (docs/graphics/terrain.md "Recipe: the shader LOD class, the pass's tera view and the seam programs").
   draw_shape 0x8008f9e4: x19 the draw context, w1 = c1 the tera view byte [[[g_84eb0cf8]+0x68]+0x158 + 2 ctx+0x38].
   draw_deformable_model's call of tera_view_mask_build at 0x80436d10: w2 the tera view, w3 the camera index (ctx+0x63),
   x4 the frustum record F, x5 the occluder O (0 unless pass byte 0 / 3), w28 the pass byte (ctx+0x39). Each distinct
   tuple is logged once */
enum { kTvSeen = 64 };
static uint64_t s_tv_seen[kTvSeen];
static uint32_t s_tv_n;
static int tv_first(uint64_t key) {
    os_mutex_lock(&s_walk_lock);
    uint32_t i = 0;
    for (; i < s_tv_n && s_tv_seen[i] != key; i++) {}
    const int fresh = i == s_tv_n && s_tv_n < kTvSeen;
    if (fresh) s_tv_seen[s_tv_n++] = key;
    os_mutex_unlock(&s_walk_lock);
    return fresh;
}
PATCH_AT(0x8008f9e4, word(0x3100043f), before, none, mirror_probe_tera_view, x19, w1) {
    if (!cube_window()) return;
    uint8_t b[3] = {0, 0, 0};
    sread(x19 + 0x38, &b[0], 1), sread(x19 + 0x39, &b[1], 1), sread(x19 + 0x63, &b[2], 1);
    if (b[1] == 7) {   /* (the cube passes: the camera record's stamp (record + 0x46c, draw_deformable_model 0x80436034) per draw) */
        static int s_cube_draws;
        if (s_cube_draws < 400) {
            s_cube_draws++;
            uint64_t c = 0;
            uint32_t stamp = 0;
            float pl[4] = {0, 0, 0, 0};
            sread(x19 + 0x18, &c, 8), sread(c + 0x18, &c, 8), sread(c + 0x480ull * b[2] + 0x46c, &stamp, 4);
            sread(c + 0x480ull * b[2] + 0x60 + 0x1f0, pl, sizeof pl);
            static uint32_t s_last = ~0u;
            static float s_last_pl = 0;
            if (stamp != s_last || pl[0] != s_last_pl || s_cube_draws == 400)
                hos_log("model mirror: probe cube draw %d: camera %u stamp %u plane 0 (%g %g %g %g) at present %lld", s_cube_draws, b[2], stamp, pl[0], pl[1],
                        pl[2], pl[3], (long long)hos_present_count),
                    s_last = stamp, s_last_pl = pl[0];
        }
    }
    if (hos_present_count != dump_present()) return;
    const uint64_t key = 1ull << 40 | (uint64_t)b[0] << 24 | (uint64_t)b[1] << 16 | (uint64_t)b[2] << 8 | (uint8_t)w1;
    if (tv_first(key))
        hos_log("model mirror: probe draw_shape: ctx+0x38 %u ctx+0x39 %u ctx+0x63 %u -> tera view %d at present %lld", b[0], b[1], b[2],
                (int)(int8_t)w1, (long long)hos_present_count);
}
PATCH_AT(0x80436d10, word(0x94001a84), before, none, mirror_probe_tera_mask, w2, w3, x4, x5, w28) {
    if (cube_window()) {   /* (the cube's builds: every call, F's stamp, world planes and box) */
        static int s_cube_logs;
        if (s_cube_logs < 12) {
            s_cube_logs++;
            float pl[24], bx[6];
            uint32_t stamp = 0;
            sread(x4 + 0x40c, &stamp, 4), sread(x4 + 0x1f0, pl, sizeof pl), sread(x4 + 0x250, bx, sizeof bx);
            hos_log("model mirror: probe cube mask build %d: F %#llx stamp %u planes (%g %g %g %g) (%g %g %g %g) (%g %g %g %g) (%g %g %g %g) "
                    "(%g %g %g %g) (%g %g %g %g) box (%g %g %g)..(%g %g %g)", s_cube_logs, (unsigned long long)x4, stamp, pl[0], pl[1], pl[2], pl[3],
                    pl[4], pl[5], pl[6], pl[7], pl[8], pl[9], pl[10], pl[11], pl[12], pl[13], pl[14], pl[15], pl[16], pl[17], pl[18], pl[19],
                    pl[20], pl[21], pl[22], pl[23], bx[0], bx[1], bx[2], bx[3], bx[4], bx[5]);
            hos_log("model mirror: probe cube mask build %d at present %lld", s_cube_logs, (long long)hos_present_count);
        }
    }
    if (!level() || hos_present_count != dump_present()) return;
    const uint64_t key = 2ull << 40 | (uint64_t)(w2 & 0xff) << 24 | (uint64_t)(w3 & 0xff) << 16 | (uint64_t)(w28 & 0xff) << 8 | (x5 != 0);
    if (!tv_first(key)) return;
    float f[2] = {0, 0}, e[3] = {0, 0, 0}, o6a0 = 0;
    uint32_t o0 = 0;
    uint8_t o6df = 0;
    sread(x4 + 0x1c8, f, sizeof f);   /* (near, far) */
    sread(x4 + 0xe4, &e[0], 4), sread(x4 + 0xf4, &e[1], 4), sread(x4 + 0x104, &e[2], 4);   /* (the eye: the inverse view's translation) */
    float fovy = 0;
    sread(x4 + 0x1d0, &fovy, 4);
    if (x5) sread(x5, &o0, 4), sread(x5 + 0x6a0, &o6a0, 4), sread(x5 + 0x6df, &o6df, 1);
    hos_log("model mirror: probe tera_view_mask_build: tera view %u camera %u pass byte %u; F %#llx near %g far %g fovy %g eye (%g, %g, %g); "
            "O %#llx w[O] %#x f[O+0x6a0] %g b[O+0x6df] %u at present %lld", (unsigned)(w2 & 0xff), (unsigned)(w3 & 0xff), (unsigned)(w28 & 0xff),
            (unsigned long long)x4, f[0], f[1], fovy, e[0], e[1], e[2], (unsigned long long)x5, o0, o6a0, o6df, (long long)hos_present_count);
}
/* ---- the terrain's Ground stage for hr's ground_draw port (SceneInputs::TerrainSelection), every present.
   Engine-computed: tera_ground_select and its post phases are pure functions of the eye, the file data and the
   residency; the record mask is tera_view_mask_build's (STOPGAP(tera-view-mask), no draws, until its port). Three blocks:
   - 0x21000 | camera << 4 | tera view: the record mask. The main view's and the cascades' masks are built by
     f_83a741c0 (draw_deformable_model reuses them from its per-camera cache): at its call of tera_view_mask_build
     (bl 0x83a7437c) x0 is the mask (2 bits a record, memset to (2 n + 7) / 8 bytes at 0x8043d74c..0x8043d780), x6
     the stage S + 0xa0 (the pre-index load at 0x83a74370), w2 the tera view, w3 the camera index, w18 the view. Kept by
     the call's sp and read after the call (0x83a74380). {u64 S, u32 tera view, u32 camera, u32 view, u32 n, u32 mask
     bytes, u32 0}, the mask.
   - 0x21200 | tera view: the stage S, once a present (the first mask call of the present that has it). {u64 S, u32 n,
     u32 z seams, u32 x seams, u32 nodes, u32 extra descriptors, u32 record block size (S+0x120 +0x40), u32 seam block
     size (S+0x1a8 +0x40), u32 0}, S+0x230..+0x3fb, n x {u64 address, 0x80 record} (the list [S+0xa8] in order), the z
     and x seams (S+0xb0 / +0xc0) as {u64 address, 0x20 seam}, the nodes as {u64 address, u64 parent, u8 bits, 3 x u8 0,
     u32 resource_mask, u32 ready bits (28 bytes; bit j: the j-th present slot's resource ready, f_8043cf20's test)} (the records'
     +0x38 and +0x28 nodes and their parents +0x18), the extra descriptors' slot bytes (b[[[S+0x438] + 8k] + 1],
     k < w[S+0x434]).
   - 0x21100 | pass byte: draw_deformable_model's pass inputs, at 0x80435cd0 (after its global gates; x2 the draw
     args, [x2] the draw context: +0x39 the pass byte w23, +0x63 the camera; w1 the tera view; x25 the tera scene; x8
     the TeraView [[scene+0x1e30] + 0xf8 view + 8] (0x80435c38..0x80435c70), its meshes table +0x128 [6]):
     {u32 tera view, u32 camera, u8 b[[scene+0x3438]+0x21], u8 [[g_84ca7c50]]+0x1e8 bit 0 (cascades disabled), u8 the
     mesh 0 vfunc +0x60 is the default (g_84cd9120, 0x8043685c..0x80436870: then the resolution is w[mesh 0 + 0x30]),
     u8 0, u32 resolution, i32 the six meshes' index counts (+0x28), u32 draws with [[x2+0x10]+8] nonzero, u32 draws
     with it zero (0x80435e7c..0x80435e8c, no draw)}, handed at the pass's first draw and again, with the counts, at
     its first draw of the next present; pass 7 (the env cube) takes the alternate meshes [[g_84ca7c50]]+0x1b0 */
enum { kTgMax = 2048, kTgSeams = 2048, kTgNodes = 4096, kTgSlots = 16, kTgExtra = 64 };
static uint8_t s_tg_mask[32 + kTgMax / 4];
static uint8_t s_tg_buf[40 + 0x1cc + kTgMax * 0x88 + 2 * kTgSeams * 0x28 + kTgNodes * 28 + kTgExtra];
static uint8_t s_tg_pool[kTgMax * 0x80];
static uint64_t s_tg_stage_seen[8];
static long long s_tg_present = -1;
static os_mutex s_tg_lock;
/* (a stage's slot in the present: the order its first mask build (or its mask inputs) came in, 0..7; 8: more stages
   than slots (the Deku Tree has five terrain scenes). Several stages share one tera view (Death Mountain Trail: two stages of tera view 0, 173 and 25 records),
   so the blocks keyed by tera view alone (0x21200, 0x21000, EB_TERA_MASK_IN) keep the last writer's; EB_TERA_STAGES /
   EB_TERA_MASKS / EB_TERA_MASK_INS key them by this slot. s_tg_lock held) */
static uint64_t s_tg_slot[8];
static long long s_tg_slot_present = -1;
/* (at the compared present the terrain blocks (stage, mask, mask inputs) are sent only for the builds the passes drew
   with (tc_emit, from the draw side: mirror_tera_consume); every other call of that present sends nothing, so no later
   build (the next frame's pre-cull) overwrites them) */
static _Thread_local int s_tg_consuming;
static int tg_send(void) { return hos_present_count != dump_present() || s_tg_consuming; }
/* (a camera's mask and its inputs: the shadow cameras 5..7 are not drawn through the mask cache (pass 8 does not reach
   it, 0x80435fec), so no consumption names theirs: at the compared present each call sends, as at the others, and the
   present's last call is the one handed over) */
static int tg_send_cam(uint32_t cam) { return tg_send() || cam >= 5; }
static uint32_t tg_slot(uint64_t S) {
    if (s_tg_slot_present != hos_present_count) s_tg_slot_present = hos_present_count, memset(s_tg_slot, 0, sizeof s_tg_slot);
    uint32_t k = 0;
    while (k < 8 && s_tg_slot[k] && s_tg_slot[k] != S) k++;
    if (k < 8) s_tg_slot[k] = S;
    return k;
}
static struct { uint64_t sp, mask, stage; uint32_t tv, cam, view; } s_tg_call[kTgSlots];
static uint64_t s_tg_node_set[2 * kTgNodes];
static int tg_node_add(uint64_t a) {   /* (1: new) */
    for (uint32_t h = (uint32_t)(a >> 6) * 2654435761u % (2 * kTgNodes), i = 0; i < 2 * kTgNodes; i++, h = (h + 1) % (2 * kTgNodes)) {
        if (s_tg_node_set[h] == a) return 0;
        if (!s_tg_node_set[h]) return s_tg_node_set[h] = a, 1;
    }
    return 0;
}
static void tg_stage(uint64_t S, uint32_t tv) {   /* (s_tg_lock held) */
    uint32_t n = 0, sl[2][4] = {{0}}, xc = 0, rbs = 0, sbs = 0;
    uint64_t pool[2] = {0, 0};
    const uint64_t recs = rq(S + 0xa8);
    sread(S + 0xa0, &n, 4), sread(S + 0xb0, sl[0], 16), sread(S + 0xc0, sl[1], 16), sread(S + 0xd0, pool, 16);
    sread(S + 0x434, &xc, 4), sread(S + 0x120 + 0x40, &rbs, 4), sread(S + 0x1a8 + 0x40, &sbs, 4);
    if (n > kTgMax) n = kTgMax;
    if (xc > kTgExtra) xc = kTgExtra;
    const uint32_t ns[2] = {sl[0][0] > kTgSeams ? kTgSeams : sl[0][0], sl[1][0] > kTgSeams ? kTgSeams : sl[1][0]};
    uint8_t *p = s_tg_buf + 40;
    if (!sread(S + 0x230, p, 0x1cc)) return;
    p += 0x1cc;
    /* (the records: from the pool in one read when the list's all lie in it) */
    static uint64_t ptr[kTgMax];
    if (n && !sread(recs, ptr, 8ull * n)) return;
    const uint32_t cap = (uint32_t)pool[0] > kTgMax ? kTgMax : (uint32_t)pool[0];
    const uint64_t pb = pool[1];
    int in_pool = pb && cap && sread(pb, s_tg_pool, 0x80ull * cap);
    memset(s_tg_node_set, 0, sizeof s_tg_node_set);
    static uint64_t nodes[kTgNodes];
    uint32_t nn = 0;
    for (uint32_t k = 0; k < n; k++) {
        const uint64_t r = ptr[k];
        memcpy(p, &r, 8);
        if (in_pool && r >= pb && r + 0x80 <= pb + 0x80ull * cap && (r - pb) % 0x80 == 0) memcpy(p + 8, s_tg_pool + (r - pb), 0x80);
        else if (!r || !sread(r, p + 8, 0x80)) memset(p + 8, 0, 0x80);
        uint64_t nd[2];
        memcpy(&nd[0], p + 8 + 0x38, 8), memcpy(&nd[1], p + 8 + 0x28, 8);
        for (int j = 0; j < 2; j++)
            if (nd[j] && nn < kTgNodes && tg_node_add(nd[j])) nodes[nn++] = nd[j];
        p += 0x88;
    }
    for (int s = 0; s < 2; s++) {
        const uint64_t items = (uint64_t)sl[s][2] | (uint64_t)sl[s][3] << 32;
        static uint64_t sp_[kTgSeams];
        if (ns[s] && (!items || !sread(items, sp_, 8ull * ns[s]))) memset(sp_, 0, 8ull * ns[s]);
        for (uint32_t k = 0; k < ns[s]; k++) {
            memcpy(p, &sp_[k], 8);
            if (!sp_[k] || !sread(sp_[k], p + 8, 0x20)) memset(p + 8, 0, 0x20);
            p += 0x28;
        }
    }
    /* (the nodes and their parents; per present slot the resource's ready test, ground_draw.cpp slot_ready) */
    for (uint32_t k = 0; k < nn; k++) {
        uint8_t N[0x40];
        uint32_t ready = 0, mask = 0;
        uint64_t parent = 0;
        memset(N, 0, sizeof N);
        if (sread(nodes[k], N, sizeof N)) {
            memcpy(&mask, N + 0xc, 4), memcpy(&parent, N + 0x18, 8);
            uint64_t res = 0, rp[32];
            memcpy(&res, N + 0x10, 8);
            const uint32_t cnt = (uint32_t)__builtin_popcount(mask);
            if (res && cnt && sread(res, rp, 8ull * cnt))
                for (uint32_t j = 0; j < cnt; j++) {
                    uint8_t R[0x20];
                    if (!rp[j] || !sread(rp[j], R, sizeof R)) continue;
                    uint64_t data;
                    uint32_t fl, st;
                    memcpy(&data, R + 8, 8), memcpy(&fl, R + 0x14, 4), memcpy(&st, R + 0x18, 4);
                    if ((fl & 4) || (data && st && (st >> 30) == 0)) ready |= 1u << j;
                }
            if (parent && nn < kTgNodes && tg_node_add(parent)) nodes[nn++] = parent;
        }
        memcpy(p, &nodes[k], 8), memcpy(p + 8, &parent, 8);
        p[16] = N[0], p[17] = p[18] = p[19] = 0;
        memcpy(p + 20, &mask, 4), memcpy(p + 24, &ready, 4);
        p += 28;
    }
    const uint64_t xd = rq(S + 0x438);
    for (uint32_t k = 0; k < xc; k++) {
        const uint64_t d = xd ? rq(xd + 8ull * k) : 0;
        uint8_t slot = 0;
        if (d) sread(d + 1, &slot, 1);
        *p++ = slot;
    }
    const uint32_t h[8] = {n, ns[0], ns[1], nn, xc, rbs, sbs, 0};
    memcpy(s_tg_buf, &S, 8), memcpy(s_tg_buf + 8, h, 32);
    if (!tg_send()) return;
    hr.engine_block(0x21200 | (tv & 0xf), hos_present_count, s_tg_buf, (uint32_t)(p - s_tg_buf));
    const uint32_t slot = tg_slot(S);
    if (slot < 8) hr.engine_block(EB_TERA_STAGES | slot, hos_present_count, s_tg_buf, (uint32_t)(p - s_tg_buf));
    if (hos_present_count == dump_present())
        hos_log("model mirror: tera stage %#llx tera view %u: %u records (%s), %u + %u seams, %u nodes, %u extra descriptors, blocks %#x / %#x at present %lld",
                (unsigned long long)S, tv, n, in_pool ? "from the pool" : "one by one", ns[0], ns[1], nn, xc, rbs, sbs, (long long)hos_present_count);
}
/* (the mask 0x21000 | camera << 4 | tera view and, once a present per stage, the stage 0x21200 | tera view; s_tg_lock
   held) */
static void tg_mask_emit(uint64_t S, uint64_t M, uint32_t tv, uint32_t cam, uint32_t view) {
    if (!tg_send_cam(cam)) return;
    if (s_tg_present != hos_present_count) s_tg_present = hos_present_count, memset(s_tg_stage_seen, 0, sizeof s_tg_stage_seen);
    uint32_t n = 0;
    sread(S + 0xa0, &n, 4);
    if (n > kTgMax) n = kTgMax;
    const uint32_t mb = (2 * n + 7) / 8, h[6] = {tv, cam, view, n, mb, 0};
    memcpy(s_tg_mask, &S, 8), memcpy(s_tg_mask + 8, h, 24);
    if (sread(M, s_tg_mask + 32, mb)) {
        hr.engine_block(0x21000 | (cam & 0xf) << 4 | (tv & 0xf), hos_present_count, s_tg_mask, 32 + mb);
        const uint32_t slot = tg_slot(S);
        if (slot < 8) hr.engine_block(EB_TERA_MASKS | slot << 8 | (cam & 0xf) << 4 | (tv & 0xf), hos_present_count, s_tg_mask, 32 + mb);
    }
    if (!tg_send()) return;   /* (a shadow camera's call at the compared present: the stage is the consumption's) */
    uint32_t k = 0;
    while (k < 8 && s_tg_stage_seen[k] && s_tg_stage_seen[k] != S) k++;
    if (k < 8 && !s_tg_stage_seen[k]) s_tg_stage_seen[k] = S, tg_stage(S, tv);
}
PATCH_AT(0x83a7437c, word(0x972724e9), before, none, mirror_tera_mask_call, sp, x0, x6, w2, w3, w18) {
    if (!level() || !hr.engine_block) return;
    os_mutex_lock(&s_tg_lock);
    uint32_t i = 0;
    while (i < kTgSlots && s_tg_call[i].sp && s_tg_call[i].sp != sp) i++;
    if (i < kTgSlots) s_tg_call[i].sp = sp, s_tg_call[i].mask = x0, s_tg_call[i].stage = x6 - 0xa0, s_tg_call[i].tv = w2 & 0xff,
                      s_tg_call[i].cam = w3 & 0xff, s_tg_call[i].view = w18;
    os_mutex_unlock(&s_tg_lock);
}
PATCH_AT(0x83a74380, word(0x900091cb), before, none, mirror_tera_selection, sp) {
    if (!level() || !hr.engine_block) return;
    os_mutex_lock(&s_tg_lock);
    uint32_t i = 0;
    while (i < kTgSlots && s_tg_call[i].sp != sp) i++;
    if (i == kTgSlots) { os_mutex_unlock(&s_tg_lock); return; }
    const uint64_t S = s_tg_call[i].stage, M = s_tg_call[i].mask;
    const uint32_t tv = s_tg_call[i].tv, cam = s_tg_call[i].cam, view = s_tg_call[i].view;
    s_tg_call[i].sp = 0;
    if (S && M) tg_mask_emit(S, M, tv, cam, view);
    os_mutex_unlock(&s_tg_lock);
}
/* ---- the terrain ports' inputs (hr/terrain_port.cpp; SceneInputs::TerrainSelection::mask_in / select_in). The blocks
   above (records, seams, post, mask) stay the check values.
   - EB_TERA_MASK_IN | camera << 4 | tera view: tera_view_mask_build's arguments at its call in f_83a741c0, read at
     0x83a74378 (strb w8, [sp], the last store before bl 0x83a7437c; x4 = x12 the camera record (0x83a74368), w7 the
     record count (0x83a74370), [sp+8] = 0 (0x83a74374), w8 the cascade byte [sp]; x1 (not the stage: S = x6 - 0xa0, x6 pre-indexed at 0x83a74370), w2 the tera view, w3 the
     camera, x5 the occluder, s0 the far override). Every present. Layout: {u32 tera view, u32 camera, u32 w7, u32 w[sp+8],
     f32 s0, u8 w8, u8 x5 != 0, u8 x5 == the main view's O (s_main_occluder), u8 cascades read, u64 x5, u64 that O, u64 the stage S}, the
     camera record's 0x270 bytes, u32 deformable count n, n x {u8 group +0x28, 3 x u8 0, f32 +0x68, f32 +0x6c, u32 +0x294}
     (S+0x2d58's list from head.next to the head, object = node - w[S+0x2d6c]; the call locks S+0x2d38 itself, read here
     unlocked); with camera 5..8 the cascade system G2 = [[[g_84eb0cf8]+0x68]+0x138]: {u8 X+0x4e0, X+0xa40, X+0x19f8, u8 0,
     u32 G2+0xe40, u32 view count w[G2+0xd58]} (X = [G2+0xae8]), per view at [G2+0xd60] + 0x15d0 v: {u32 count w+0x388},
     per cascade at [+0x390] + 0x628 c: {i32 +0x490, 24 x 16 bytes +0x494}. */
enum { kTmDeform = 256, kTmViews = 8, kTmCascades = 8 };
static uint8_t s_tm_buf[48 + 0x270 + 4 + kTmDeform * 16 + 16 + kTmViews * (4 + kTmCascades * (4 + 24 * 16))];
static os_mutex s_tm_lock;
static _Thread_local int s_tm_covered;   /* (tera_scene_precull's call: its inputs taken at 0x83a74378, its mask at 0x83a74380) */
/* ---- which build a pass drew with. Every tera_view_mask_build call near the compared present (from dump - 4) is kept
   by its mask M (a cache entry, terrain/mask_cache.h): its inputs (the EB_TERA_MASK_IN bytes), the entry's key +0x204
   and stamp +0x200 as the caller tagged them before the call, the present, the stage's select count at the call
   (s_tsq) and a hash of the stage's records (the pointers [S+0xa8] and their 0x80 bytes) the build read. The draw
   (draw_deformable_model at 0x80436124, mirror_tera_consume) names the entry it draws with; tc_emit sends that build's
   inputs, the entry's mask and the stage (s_tm_lock held while recording) */
enum { kTbSlots = 256 };
static struct { uint64_t M, S; uint32_t key, stamp, tv, cam, len, sel, rh; long long present; } s_tb[kTbSlots];
static uint8_t s_tb_bytes[kTbSlots][sizeof s_tm_buf];
static uint32_t s_tb_next;
/* (tera_ground_select's calls per stage, counted at its entry: the select a build's records came from) */
static struct { uint64_t S; uint32_t n; } s_tsq[16];
static uint32_t tsq_get(uint64_t S) {
    for (int i = 0; i < 16; i++)
        if (__atomic_load_n(&s_tsq[i].S, __ATOMIC_ACQUIRE) == S) return __atomic_load_n(&s_tsq[i].n, __ATOMIC_ACQUIRE);
    return 0;
}
static uint32_t tg_records_hash(uint64_t S) {
    uint32_t n = 0, h = 2166136261u;
    sread(S + 0xa0, &n, 4);
    if (n > kTgMax) n = kTgMax;
    static uint64_t ptr[kTgMax];   /* (s_tm_lock held by every caller) */
    static uint8_t r[0x80];
    const uint64_t recs = rq(S + 0xa8);
    if (n && !sread(recs, ptr, 8ull * n)) return 0;
    for (uint32_t k = 0; k <= n; k++) {
        const uint8_t *q = (const uint8_t *)&n;
        uint32_t len = 4;
        if (k < n) {
            if (!ptr[k] || !sread(ptr[k], r, 0x80)) memset(r, 0, 0x80);
            for (int j = 0; j < 8; j++) h = (h ^ (uint8_t)(ptr[k] >> 8 * j)) * 16777619u;
            q = r, len = 0x80;
        }
        for (uint32_t j = 0; j < len; j++) h = (h ^ q[j]) * 16777619u;
    }
    return h;
}
static void tb_record(uint64_t S, uint64_t M, uint32_t tv, uint32_t cam, const uint8_t *b, uint32_t len) {
    const long long d = dump_present();
    if (!M || d < 0 || hos_present_count < d - 4 || hos_present_count > d) return;
    uint32_t i = 0;
    while (i < kTbSlots && s_tb[i].M != M) i++;
    if (i == kTbSlots) i = s_tb_next++ % kTbSlots;
    s_tb[i].M = M, s_tb[i].S = S, s_tb[i].tv = tv, s_tb[i].cam = cam, s_tb[i].len = len, s_tb[i].present = hos_present_count;
    sread(M + 0x204, &s_tb[i].key, 4), sread(M + 0x200, &s_tb[i].stamp, 4);
    s_tb[i].sel = tsq_get(S), s_tb[i].rh = tg_records_hash(S);
    memcpy(s_tb_bytes[i], b, len);
}
static void tm_inputs(uint64_t S, uint64_t M, uint64_t sp, uint64_t x1, uint32_t w2, uint32_t w3, uint64_t x4, uint64_t x5, uint32_t w7, uint32_t w8, float s0);
PATCH_AT(0x83a74378, word(0x390003e8), before, none, mirror_tera_mask_inputs, sp, x0, x1, w2, w3, x4, x5, x6, w7, w8, s0) {
    s_tm_covered = 1;
    tm_inputs(x6 - 0xa0, x0, sp, x1, w2, w3, x4, x5, w7, w8, s0);
}
static void tm_inputs(uint64_t S, uint64_t M, uint64_t sp, uint64_t x1, uint32_t w2, uint32_t w3, uint64_t x4, uint64_t x5, uint32_t w7, uint32_t w8, float s0) {
    if (!level() || !hr.engine_block || !x1) return;
    os_mutex_lock(&s_tg_lock);
    const uint32_t slot = tg_slot(S);   /* (the stage S = x6 - 0xa0: x1 is not S) */
    os_mutex_unlock(&s_tg_lock);
    os_mutex_lock(&s_tm_lock);
    uint8_t *b = s_tm_buf, *p = b + 48;
    uint32_t sp8 = 0;
    sread(sp + 8, &sp8, 4);
    const uint64_t mo = __atomic_load_n(&s_main_occluder, __ATOMIC_ACQUIRE);
    const uint32_t cam = w3 & 0xff, tv = w2 & 0xff;
    if (!x4 || !sread(x4, p, 0x270)) memset(p, 0, 0x270);
    p += 0x270;
    /* (the deformables) */
    uint8_t *pn = p;
    p += 4;
    uint32_t nd = 0, cnt = 0;
    int32_t off = 0;
    sread(x1 + 0x2d68, &cnt, 4), sread(x1 + 0x2d6c, &off, 4);
    if (cnt) {
        const uint64_t head = x1 + 0x2d58;
        for (uint64_t n = rq(head + 8); n && n != head && nd < kTmDeform; n = rq(n + 8), nd++) {
            const uint64_t o = n - (int64_t)off;
            uint8_t g = 0;
            sread(o + 0x28, &g, 1);
            p[0] = g, p[1] = p[2] = p[3] = 0;
            if (!sread(o + 0x68, p + 4, 8)) memset(p + 4, 0, 8);
            if (!sread(o + 0x294, p + 12, 4)) memset(p + 12, 0, 4);
            p += 16;
        }
    }
    memcpy(pn, &nd, 4);
    /* (the cascade system, on the cascade cameras) */
    uint8_t casc = 0;
    if (cam >= 5 && cam <= 8) {
        /* (tera_view_mask_build 0x8043d97c..0x8043d988: ldr [g], ldr +0x68, ldr +0x138) */
        const uint64_t g0 = g_84eb0cf8, g2a = g0 ? rq(g0 + 0x68) : 0, G2 = g2a ? rq(g2a + 0x138) : 0;
        const uint64_t X = G2 ? rq(G2 + 0xae8) : 0;
        if (G2 && X) {
            casc = 1;
            uint32_t vm = 0, nv = 0;
            sread(X + 0x4e0, p, 1), sread(X + 0xa40, p + 1, 1), sread(X + 0x19f8, p + 2, 1), p[3] = 0;
            sread(G2 + 0xe40, &vm, 4), sread(G2 + 0xd58, &nv, 4);
            if (nv > kTmViews) nv = kTmViews;
            memcpy(p + 4, &vm, 4), memcpy(p + 8, &nv, 4);
            p += 12;
            const uint64_t views = rq(G2 + 0xd60);
            for (uint32_t v = 0; v < nv; v++) {
                const uint64_t V = views ? views + 0x15d0ull * v : 0;
                uint32_t nc = 0;
                if (V) sread(V + 0x388, &nc, 4);
                if (nc > kTmCascades) nc = kTmCascades;
                memcpy(p, &nc, 4), p += 4;
                const uint64_t cs = V ? rq(V + 0x390) : 0;
                for (uint32_t c = 0; c < nc; c++, p += 4 + 24 * 16)
                    if (!cs || !sread(cs + 0x628ull * c + 0x490, p, 4) || !sread(cs + 0x628ull * c + 0x494, p + 4, 24 * 16)) memset(p, 0, 4 + 24 * 16);
            }
        }
    }
    const uint32_t h[4] = {tv, cam, w7, sp8};
    memcpy(b, h, 16), memcpy(b + 16, &s0, 4);
    b[20] = (uint8_t)w8, b[21] = x5 != 0, b[22] = x5 && x5 == mo, b[23] = casc;
    memcpy(b + 24, &x5, 8), memcpy(b + 32, &mo, 8), memcpy(b + 40, &S, 8);
    tb_record(S, M, tv, cam, b, (uint32_t)(p - b));
    if (tg_send_cam(cam)) {
        hr.engine_block(EB_TERA_MASK_IN | (cam & 0xf) << 4 | (tv & 0xf), hos_present_count, b, (uint32_t)(p - b));
        if (slot < 8) hr.engine_block(EB_TERA_MASK_INS | slot << 8 | (cam & 0xf) << 4 | (tv & 0xf), hos_present_count, b, (uint32_t)(p - b));
    }
    os_mutex_unlock(&s_tm_lock);
}

/* (tera_view_mask_build's other two callers, draw_deformable_model 0x80436d10 (its per-camera cache's miss) and
   tera_drawable_precull 0x8339867c: the other tera views' masks and stages. At the entry 0x8043d720 the same arguments
   as at 0x83a74378 (the cascade byte is [sp], both callers store it last), x6 = S + 0xa0 (both callers' ldr w7,
   [x6, #0xa0]!); the mask and the stage are handed over at the single exit 0x8043e028 (after add sp: B74 starts at
   0x8043e024), as 0x83a74380 does for tera_scene_precull's call (s_tm_covered: that call is skipped here). View: ~0 (not
   read at these callers)) */
static _Thread_local struct { uint64_t mask, stage; uint32_t tv, cam; } s_tm_pending;
PATCH_AT(0x8043d720, word(0xd503237f), before, none, mirror_tera_mask_entry, sp, x0, x1, w2, w3, x4, x5, x6, w7, s0) {
    s_tm_pending.mask = 0;
    if (s_tm_covered) { s_tm_covered = 0; return; }
    if (!level() || !hr.engine_block || !x1) return;
    uint8_t casc = 0;
    sread(sp, &casc, 1);
    tm_inputs(x6 - 0xa0, x0, sp, x1, w2, w3, x4, x5, w7, casc, s0);
    s_tm_pending.mask = x0, s_tm_pending.stage = x6 - 0xa0, s_tm_pending.tv = w2 & 0xff, s_tm_pending.cam = w3 & 0xff;
}
static void tc_emit(uint32_t pass, uint64_t M, uint64_t S, uint32_t key, int rebuilt);
static uint32_t ts_snap_sel(uint64_t S);
static _Thread_local struct { uint64_t M, S; uint32_t pass, key; } s_tc_pending;
PATCH_AT(0x8043e028, word(0xa9464ff4), before, none, mirror_tera_mask_exit) {
    if (!s_tm_pending.mask) return;
    const uint64_t M = s_tm_pending.mask, S = s_tm_pending.stage;
    s_tm_pending.mask = 0;
    if (!level() || !hr.engine_block || S < 0xa0) return;
    os_mutex_lock(&s_tg_lock);
    tg_mask_emit(S, M, s_tm_pending.tv, s_tm_pending.cam, ~0u);
    os_mutex_unlock(&s_tg_lock);
    if (s_tc_pending.M == M) {
        s_tc_pending.M = 0;
        tc_emit(s_tc_pending.pass, M, s_tc_pending.S, s_tc_pending.key, 1);
    }
}
/* draw_deformable_model's mask cache (terrain/mask_cache.h) at 0x80436124 (str x17, [sp, #0xd0]: not a branch target;
   0x80436120 is): x17 the entry the pass draws with, w21 its key (drawer view << 16 | tera view << 8 | camera), x26 the
   camera's stamp word, w28 the pass byte, [sp+0x108] the Ground stage. The entry is either a hit (its +0x204 / +0x200
   equal the key and the stamp: an earlier build, found in s_tb) or rebuilt right after (0x8043613c -> 0x80436cb8 -> bl
   0x8043d720 at 0x80436d10: sent at that build's exit). Passes 0, 2 and 8 at the compared present */
/* - EB_TERA_BINDS | pass: the inputs of the Ground drawer's texture slots (hr/port/terrain/ground_binds.h steps 2..4) at
     draw_deformable_model 0x80436418 (ldr x15, [sp, #0xc0]; 0x80436414 is the branch target, not this): x8 the shape's
     program ([sp+0x110]), x27 U, [sp+0xc0] the material slot m (stored at 0x80436014), w28 the pass, [sp+0x108] the
     stage. At the compared present, one record per distinct (pass, m, program, stage), the pass's records resent whole
     with each new one (at most 16), 64 + 8 n bytes each:
       u64 U, program, stage; u32 pass, m; i32 the nine words w[U + 0x1284 + 0x24 m + 4k]; u8 b[[g_84ca7c40]],
       b[[g_84ca7c48]], b[[g_84ca7c38]], 0; u32 n = b[program+0x308] (at most 32); per sampler i (program + 8 + 0x18 i):
       u32 its location word +0, u8 its texture slot +0x10, 3 bytes 0.
     The drawer's texture list is the scene T's (draw_deformable_model's x25 = tera_view_mask_build's x1): the select
     snapshot's descriptors (w[T+0x80], 5 bytes of each [[T+0x88] + 8i]: +0 the kind, +1 the resource slot) and the
     default [g_84cac5c8] */
static uint8_t ts_r8(uint64_t a);
enum { kTbiMax = 16, kTbiRec = 64 + 8 * 32 };
static struct { long long present; uint32_t n, len; uint64_t key[kTbiMax][3]; uint8_t buf[kTbiMax * kTbiRec]; } s_tbi[16];
static os_mutex s_tbi_lock;
static _Thread_local uint32_t s_tbi_pass = ~0u;   /* (the pass byte w28 of this thread's draw_deformable_model call, set at 0x80436124) */
PATCH_AT(0x80436418, word(0xf94063ef), before, none, mirror_tera_binds, sp, x8, x27) {
    if (!level() || !hr.engine_block || hos_present_count != dump_present()) return;
    const uint32_t pass = s_tbi_pass;
    static int told;
    if (!told) told = 1, hos_log("model mirror: tera binds: first call at the compared present: pass %u program %#llx U %#llx", pass,
                                 (unsigned long long)x8, (unsigned long long)x27);
    if (pass >= 16 || !x8 || !x27) return;
    uint32_t m = 0;
    sread(sp + 0xc0, &m, 4);
    const uint64_t S = rq(sp + 0x108);
    os_mutex_lock(&s_tbi_lock);
    if (s_tbi[pass].present != hos_present_count) s_tbi[pass].present = hos_present_count, s_tbi[pass].n = 0, s_tbi[pass].len = 0;
    int dup = 0;
    for (uint32_t i = 0; i < s_tbi[pass].n; i++)
        if (s_tbi[pass].key[i][0] == ((uint64_t)m << 32 | pass) && s_tbi[pass].key[i][1] == x8 && s_tbi[pass].key[i][2] == S) dup = 1;
    if (dup || s_tbi[pass].n == kTbiMax) { os_mutex_unlock(&s_tbi_lock); return; }
    const uint32_t i = s_tbi[pass].n++;
    s_tbi[pass].key[i][0] = (uint64_t)m << 32 | pass, s_tbi[pass].key[i][1] = x8, s_tbi[pass].key[i][2] = S;
    uint8_t *r = s_tbi[pass].buf + s_tbi[pass].len, *p = r;
    memcpy(p, &x27, 8), memcpy(p + 8, &x8, 8), memcpy(p + 16, &S, 8), memcpy(p + 24, &pass, 4), memcpy(p + 28, &m, 4);
    if (!sread(x27 + 0x1284 + 0x24ull * m, p + 32, 36)) memset(p + 32, 0xff, 36);
    p[68] = ts_r8((uint64_t)&g_84d61f80), p[69] = ts_r8((uint64_t)&g_84d61f81), p[70] = ts_r8((uint64_t)&g_84d61f82), p[71] = 0;
    uint32_t n = ts_r8(x8 + 0x308);
    if (n > 32) n = 32;
    memcpy(p + 72, &n, 4);
    p += 76;
    for (uint32_t k = 0; k < n; k++, p += 8) {
        memset(p, 0, 8);
        sread(x8 + 8 + 0x18ull * k, p, 4), sread(x8 + 8 + 0x18ull * k + 0x10, p + 4, 1);
    }
    s_tbi[pass].len += (uint32_t)(p - r);
    hr.engine_block(EB_TERA_BINDS | pass, hos_present_count, s_tbi[pass].buf, s_tbi[pass].len);
    int32_t w[9];
    memcpy(w, r + 32, 36);
    hos_log("model mirror: tera binds: pass %u m %u program %#llx: slots %d %d %d %d %d %d %d %d %d, %u samplers, kinds %u %u %u at present %lld",
            pass, m, (unsigned long long)x8, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], n, r[68], r[69], r[70], (long long)hos_present_count);
    os_mutex_unlock(&s_tbi_lock);
}
PATCH_AT(0x80436124, word(0xf9006bf1), before, none, mirror_tera_consume, sp, x17, w21, x26, w28) {
    s_tbi_pass = w28 & 0xff;
    if (!level() || !hr.engine_block || hos_present_count != dump_present()) return;
    const uint32_t pass = w28 & 0xff;
    {   /* (probe: each pass byte's first cache lookup of the present) */
        static long long s_pp;
        static uint32_t s_pm;
        if (s_pp != hos_present_count) s_pp = hos_present_count, s_pm = 0;
        if (pass < 32 && !(__atomic_fetch_or(&s_pm, 1u << pass, __ATOMIC_ACQ_REL) & (1u << pass)))
            hos_log("model mirror: probe tera mask lookup: pass %u key %#x at present %lld", pass, w21, (long long)hos_present_count);
    }
    if (pass != 0 && pass != 2 && pass != 7 && pass != 8) return;
    uint32_t stamp = 0, ek = 0, es = 0;
    sread(x26, &stamp, 4), sread(x17 + 0x204, &ek, 4), sread(x17 + 0x200, &es, 4);
    const uint64_t S = rq(sp + 0x108);
    if (ek == w21 && es == stamp) tc_emit(pass, x17, S, w21, 0);
    else s_tc_pending.M = x17, s_tc_pending.S = S, s_tc_pending.pass = pass, s_tc_pending.key = w21;
}
/* (one drawn (pass, camera, tera view, stage) once a present: the build's inputs as EB_TERA_MASK_IN (and
   EB_TERA_MASK_INS), the entry's mask as 0x21000 (EB_TERA_MASKS), the stage as 0x21200 (EB_TERA_STAGES); per tera-view
   ids the first drawn pass's (a later pass of the same camera and tera view with another mask is logged)) */
static struct { long long present; uint32_t n; struct { uint64_t S; uint32_t pass, cam, tv, hash; } e[32]; } s_tc;
static void tc_emit(uint32_t pass, uint64_t M, uint64_t S, uint32_t key, int rebuilt) {
    const uint32_t tv = key >> 8 & 0xff, cam = key & 0xff;
    os_mutex_lock(&s_tg_lock);
    os_mutex_lock(&s_tm_lock);
    if (s_tc.present != hos_present_count) s_tc.present = hos_present_count, s_tc.n = 0;
    uint32_t n = 0;
    sread(S + 0xa0, &n, 4);
    if (n > kTgMax) n = kTgMax;
    const uint32_t mb = (2 * n + 7) / 8;
    static uint8_t m[kTgMax / 4];
    if (!sread(M, m, mb)) memset(m, 0, mb);
    uint32_t mh = 2166136261u, drawn = 0;
    for (uint32_t j = 0; j < mb; j++) mh = (mh ^ m[j]) * 16777619u;
    for (uint32_t r = 0; r < n; r++) drawn += (m[r >> 2] >> 2 * (r & 3) & 3) != 0;
    int seen = 0, same_ids = 0;
    for (uint32_t i = 0; i < s_tc.n; i++) {
        if (s_tc.e[i].S == S && s_tc.e[i].pass == pass && s_tc.e[i].cam == cam && s_tc.e[i].tv == tv) seen = 1;
        if (s_tc.e[i].S == S && s_tc.e[i].cam == cam && s_tc.e[i].tv == tv && (s_tc.e[i].pass == 7) == (pass == 7)) {
            same_ids = 1;
            if (!seen && s_tc.e[i].hash != mh)
                hos_log("model mirror: tera drawn: pass %u camera %u tera view %u stage %#llx draws another mask than pass %u (%#x / %#x): the blocks keep pass %u's",
                        pass, cam, tv, (unsigned long long)S, s_tc.e[i].pass, mh, s_tc.e[i].hash, s_tc.e[i].pass);
        }
    }
    if (seen || s_tc.n == 32) { os_mutex_unlock(&s_tm_lock); os_mutex_unlock(&s_tg_lock); return; }
    s_tc.e[s_tc.n].S = S, s_tc.e[s_tc.n].pass = pass, s_tc.e[s_tc.n].cam = cam, s_tc.e[s_tc.n].tv = tv, s_tc.e[s_tc.n].hash = mh, s_tc.n++;
    uint32_t i = 0;
    while (i < kTbSlots && s_tb[i].M != M) i++;
    const int found = i < kTbSlots && s_tb[i].key == key;
    uint32_t es = 0;
    sread(M + 0x200, &es, 4);
    const uint32_t rh = tg_records_hash(S), sel_now = tsq_get(S);
    const uint32_t snap_sel = ts_snap_sel(S);
    hos_log("model mirror: tera drawn: pass %u camera %u tera view %u view %u stage %#llx entry %#llx (%s): %u of %u records drawn; "
            "its build %s present %lld (stamp %u, now %u), select %u (now %u, the select snapshot's %u), records %s",
            pass, cam, tv, key >> 16, (unsigned long long)S, (unsigned long long)M, rebuilt ? "rebuilt by this draw" : "a hit", drawn, n,
            found ? "at" : "not recorded:", found ? s_tb[i].present : -1LL, found ? s_tb[i].stamp : 0, es, found ? s_tb[i].sel : 0, sel_now,
            snap_sel, !found ? "?" : s_tb[i].rh == rh ? "unchanged since the build" : "CHANGED since the build");
    if (!same_ids && found) {
        s_tg_consuming = 1;
        const uint32_t slot = tg_slot(S);
        const uint32_t len = s_tb[i].len;
        if (pass == 7) {   /* (the env cube face: its own banks, the stage shared) */
            const uint32_t h[6] = {tv, cam, key >> 16, n, mb, 0};
            memcpy(s_tg_mask, &S, 8), memcpy(s_tg_mask + 8, h, 24), memcpy(s_tg_mask + 32, m, mb);
            if (slot < 8) {
                hr.engine_block(EB_TERA_CUBE_MASK_INS | slot << 4 | (tv & 0xf), hos_present_count, s_tb_bytes[i], len);
                hr.engine_block(EB_TERA_CUBE_MASKS | slot << 4 | (tv & 0xf), hos_present_count, s_tg_mask, 32 + mb);
            }
        } else {
        hr.engine_block(EB_TERA_MASK_IN | (cam & 0xf) << 4 | (tv & 0xf), hos_present_count, s_tb_bytes[i], len);
        if (slot < 8) hr.engine_block(EB_TERA_MASK_INS | slot << 8 | (cam & 0xf) << 4 | (tv & 0xf), hos_present_count, s_tb_bytes[i], len);
        const uint32_t h[6] = {tv, cam, key >> 16, n, mb, 0};
        memcpy(s_tg_mask, &S, 8), memcpy(s_tg_mask + 8, h, 24), memcpy(s_tg_mask + 32, m, mb);
        hr.engine_block(0x21000 | (cam & 0xf) << 4 | (tv & 0xf), hos_present_count, s_tg_mask, 32 + mb);
        if (slot < 8) hr.engine_block(EB_TERA_MASKS | slot << 8 | (cam & 0xf) << 4 | (tv & 0xf), hos_present_count, s_tg_mask, 32 + mb);
        }
        uint32_t k = 0;
        if (s_tg_present != hos_present_count) s_tg_present = hos_present_count, memset(s_tg_stage_seen, 0, sizeof s_tg_stage_seen);
        while (k < 8 && s_tg_stage_seen[k] && s_tg_stage_seen[k] != S) k++;
        if (k < 8 && !s_tg_stage_seen[k]) s_tg_stage_seen[k] = S, tg_stage(S, tv);
        s_tg_consuming = 0;
    }
    os_mutex_unlock(&s_tm_lock);
    os_mutex_unlock(&s_tg_lock);
}
/* EB_TERA_NORMALMAP: tera_normalmap_draw 0x809f1e80 (terrain/normalmap_draw.h) at 0x809f2190 (ldapr w9, [x8]: after the
   six blocks' values are stored, before the first slot read; not a branch target, the sync loop returns to 0x809f2198),
   each call (stage load). s8 = s (s0 at the entry: the resource's +8), x21 the output, x23 the input view, x22 the program
   gen_normalmap, w28 out_w (raised to 1). The values the six inline updates send, from the stack: block 0 sp+0x28, 1
   sp+0x18, 2 [g_84ca3490] (four words), 3 x29-0x48 = sp+0x58, 4 sp+0x48, 5 sp+0x38. Layout: {f32 s, u16 output +0x40,
   u8 output +0x49, u8 the format byte b[g_83f47b44 + 0x15 b[output +0xb8] + 0xa], u16 input +0x40, u16 0, u32 out_w (w28),
   u32 w[prog+0x38], 6 x i32 the slot words [[prog+0x40] + 0x10 k] (k < w[prog+0x38], else 0x7fffffff), u64 output, u64
   input, u64 prog}, 6 x 16 bytes the blocks by index, u32 n, n bytes the buffer [[g_84cb4fd0]+0x78] (size w[+0x38]: its
   CPU-visible bytes before this pass's updates execute; 0 when unreadable) */
PATCH_AT(0x809f2190, word(0xb8bfc109), before, none, mirror_tera_normalmap, sp, x21, x22, x23, w28, s8) {
    if (!level() || !hr.engine_block) return;
    static uint8_t b[96 + 96 + 4 + 0x1000];
    static os_mutex lk;
    os_mutex_lock(&lk);
    memset(b, 0, 192);
    float s = s8;
    uint16_t ow = 0, iw = 0;
    uint8_t ol = 0, fb = 0, fmt = 0;
    sread(x21 + 0x40, &ow, 2), sread(x21 + 0x49, &ol, 1), sread(x21 + 0xb8, &fmt, 1), sread(x23 + 0x40, &iw, 2);
    fb = g_83f47b44[0x15u * fmt + 0xa];
    uint32_t bc = 0;
    sread(x22 + 0x38, &bc, 4);
    const uint64_t st = rq(x22 + 0x40);
    memcpy(b, &s, 4), memcpy(b + 4, &ow, 2), b[6] = ol, b[7] = fb, memcpy(b + 8, &iw, 2);
    memcpy(b + 12, &w28, 4), memcpy(b + 16, &bc, 4);
    for (uint32_t k = 0; k < 6; k++) {
        int32_t w = 0x7fffffff;
        if (k < bc && st) sread(st + 0x10ull * k, &w, 4);
        memcpy(b + 20 + 4 * k, &w, 4);
    }
    memcpy(b + 44, &x21, 8), memcpy(b + 52, &x23, 8), memcpy(b + 60, &x22, 8);
    uint8_t *v = b + 96;
    const uint64_t src[6] = {sp + 0x28, sp + 0x18, (uint64_t)g_83f0ffb0, sp + 0x58, sp + 0x48, sp + 0x38};
    for (int k = 0; k < 6; k++)
        if (!src[k] || !sread(src[k], v + 16 * k, 16)) memset(v + 16 * k, 0xff, 16);
    const uint64_t ub = rq((uint64_t)g_84ea1888 + 0x78);
    uint32_t n = 0;
    memcpy(&n, g_84ea1888 + 0x38, 4);
    if (n > 0x1000) n = 0x1000;
    if (!ub || !n || !sread(ub, b + 196, n)) n = 0;
    memcpy(b + 192, &n, 4);
    hr.engine_block(EB_TERA_NORMALMAP, hos_present_count, b, 196 + n);
    float b4[4];
    memcpy(b4, v + 64, 16);
    hos_log("model mirror: tera normalmap: s %g output %#llx w %u levels byte %u format byte %u, input w %u, out_w %u, %u blocks; block 4 (%g %g %g %g); buffer %u bytes at present %lld",
            s, (unsigned long long)x21, ow, ol, fb, iw, w28, bc, b4[0], b4[1], b4[2], b4[3], n, (long long)hos_present_count);
    os_mutex_unlock(&lk);
}
/* - EB_TERA_SELECT_IN | stage slot: tera_ground_select's inputs at its entry 0x807f75e0 (x0 the stage S, x1 the scene T,
     x2 the view context, w3, w4), at the compared present only (dump_present(): the node tree is large). The slot is S's
     index in s_ts_stage (the host matches the block to the 0x21200 block by S). The LOD ranges are the stage vfunc
     +0x28's result (0x807f7728): the Ground stage's (vtable 0x84c77a20) is f_807fae10, a tail call of vfunc +0x20
     f_807fae20 = S + 0x18, read here at the entry (the select writes none of S+0x18..+0xa0 before the call); another
     function: zeros and logged. A stream of fields, in this order (u8 / u32 / u64 / f32 as
     named; "bytes n" a u32 n then n bytes):
     u64 S, T, ctx; u32 w3, w4;
     stage: u8 +0x468, u8 +0x420, bytes w[S+0x404] at [S+0x408]; i32 +0xa0, +0xa4, u64 [+0xa8]; i32 +0xb0, +0xb4, u64
       [+0xb8]; i32 +0xc0, +0xc4, u64 [+0xc8]; u32 +0xd0, u64 [+0xd8]; u32 +0xe0, u64 [+0xe8]; bytes (each of the +0xd0
       pool records' (0x80 bytes) +5); the buffers S+0x120, S+0x1a8: 0x88 bytes each, u64 [[[buf+0x38]+0x10]+0x100] each,
       u32 alignment each (vfunc +0x28: ubo_alignment_get 0x8002a580 = 0x100, ssb_alignment_get 0x80365940 = w[buf+0x88],
       another function 0 and logged); the work state W = [S+0xf0]: u32 w[[W]], w[[W]+0x20], i32 w[W+0xc], w[W+0x2c];
     0x88 bytes the LOD ranges;
     residency R = [S+0x418]: u8 +0x448, u32 words n, n x u64 of the current bitset [R + 8 (b[R+0x448] >> 1 & 1)]
       (n = (the largest node id >> 5) + 2), bytes the slots +1 of the w[R+0x7c] descriptors at [R+0x80], bytes those of
       w[R+0x10c] at [R+0x110];
     scene: u32 +0, u8 +7, f32 +0x18, +0x1c, +0x20, +0x24, +0x30, +0x38, u32 w[T+0x80], 5 bytes each descriptor [[T+0x88]
       + 8i], 5 bytes the default descriptor [g_84cac5c8];
     context: 0x30 bytes [ctx], f32 x 3 +8, u32 +0x14, +0x18;
     nodes: u64 root [T+8], u32 count; per node (breadth first through children +0x20..+0x38): u64 guest, parent +0x18,
       4 children; u8 +0, u16 +2, u32 +0xc; per resource of the packed [+0x10] (popcount(+0xc)): u64 guest, u32 +0x14,
       +0x18, u8 [+8] != 0, i16 +0x1c, +0x1e, u8 bounds; with bounds (the resource of the stage's descriptor's slot: the
       scene descriptor whose id is b[S+0x420], else the default; slot = its +1) 0x208 bytes data +0x4d8.., u32 levels L
       (b[data+0x4d9], at most 16), for k = 1 .. L - 1 bytes (dim_x +0x10 · dim_z +0x12 · stride +0x0e of level k) from
       [level k + 0] - bias (bias = b[data+0x4d8] == 0 ? w[data+0x4e8] : 0). */
enum { kTsStages = 16, kTsNodes = 16384, kTsBuf = 48u << 20 };
static uint8_t s_ts_buf[kTsBuf];
static uint64_t s_ts_stage[kTsStages];
static uint64_t s_ts_nodes[kTsNodes];
static uint32_t s_ts_len;
static int s_ts_over;
static os_mutex s_ts_lock;
static void ts_put(const void *v, uint32_t n) {
    if (s_ts_len + n > kTsBuf) { s_ts_over = 1; return; }
    memcpy(s_ts_buf + s_ts_len, v, n), s_ts_len += n;
}
static void ts_read(uint64_t a, uint32_t n) {
    if (s_ts_len + n > kTsBuf) { s_ts_over = 1; return; }
    if (!a || !sread(a, s_ts_buf + s_ts_len, n)) memset(s_ts_buf + s_ts_len, 0, n);
    s_ts_len += n;
}
static void ts_u8(uint8_t v) { ts_put(&v, 1); }
static void ts_u32(uint32_t v) { ts_put(&v, 4); }
static void ts_u64(uint64_t v) { ts_put(&v, 8); }
static uint32_t ts_r32(uint64_t a) { uint32_t v = 0; if (a) sread(a, &v, 4); return v; }
static uint8_t ts_r8(uint64_t a) { uint8_t v = 0; if (a) sread(a, &v, 1); return v; }
static void ts_bytes(uint64_t a, uint32_t n) { ts_u32(a ? n : 0); if (a) ts_read(a, n); }
static uint32_t ts_alignment(uint64_t buf) {
    /* (a vtable's code pointer is a host one: compared as its relocated image address, hos_code_ptr_as_guest) */
    const uint64_t vt = rq(buf), fn = vt ? hos_code_ptr_as_guest(rq(vt + 0x28)) : 0;
    if (fn == hos_img_addr(0x8002a580)) return 0x100;
    if (fn == hos_img_addr(0x80365940)) return ts_r32(buf + 0x88);
    hos_log("model mirror: tera select: buffer %#llx alignment vfunc %#llx is neither ubo_ nor ssb_alignment_get: 0 handed over",
            (unsigned long long)buf, (unsigned long long)fn);
    return 0;
}
static uint32_t s_ts_sel[kTsStages];   /* (the select count s_tsq of the snapshot in slot k) */
static uint32_t ts_snap_sel(uint64_t S) {
    for (uint32_t k = 0; k < kTsStages; k++)
        if (s_ts_stage[k] == S) return s_ts_sel[k];
    return 0;
}
PATCH_AT(0x807f75e0, word(0x3951a00c), before, none, mirror_tera_select_entry, x0, x1, x2, w3, w4) {
    if (!level() || !hr.engine_block || !x0) return;
    uint32_t sel = 0;
    for (int i = 0; i < 16; i++) {
        uint64_t z = 0;
        if (__atomic_load_n(&s_tsq[i].S, __ATOMIC_ACQUIRE) == x0 || __atomic_compare_exchange_n(&s_tsq[i].S, &z, x0, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            sel = __atomic_add_fetch(&s_tsq[i].n, 1, __ATOMIC_ACQ_REL);
            break;
        }
    }
    if (!x1 || !x2 || hos_present_count != dump_present()) return;
    os_mutex_lock(&s_ts_lock);
    uint32_t k = 0;
    while (k < kTsStages && s_ts_stage[k] && s_ts_stage[k] != x0) k++;
    if (k == kTsStages) { os_mutex_unlock(&s_ts_lock); return; }
    s_ts_stage[k] = x0, s_ts_len = 0, s_ts_over = 0, s_ts_sel[k] = sel;
    const uint64_t S = x0, T = x1, C = x2;
    ts_u64(S), ts_u64(T), ts_u64(C), ts_u32(w3), ts_u32(w4);
    /* (the stage) */
    ts_u8(ts_r8(S + 0x468)), ts_u8(ts_r8(S + 0x420));
    ts_bytes(rq(S + 0x408), ts_r32(S + 0x404));
    for (uint32_t o = 0xa0; o <= 0xc0; o += 0x10) ts_read(S + o, 8), ts_u64(rq(S + o + 8));
    const uint32_t pool_n = ts_r32(S + 0xd0), seam_n = ts_r32(S + 0xe0);
    const uint64_t pool = rq(S + 0xd8);
    ts_u32(pool_n), ts_u64(pool), ts_u32(seam_n), ts_u64(rq(S + 0xe8));
    ts_u32(pool ? pool_n : 0);
    for (uint32_t i = 0; pool && i < pool_n; i++) ts_u8(ts_r8(pool + 0x80ull * i + 5));
    for (int j = 0; j < 2; j++) ts_read(S + (j ? 0x1a8 : 0x120), 0x88);
    for (int j = 0; j < 2; j++) {
        const uint64_t buf = S + (j ? 0x1a8 : 0x120), a = rq(buf + 0x38), b2 = a ? rq(a + 0x10) : 0;
        ts_u64(b2 ? rq(b2 + 0x100) : 0);
    }
    for (int j = 0; j < 2; j++) ts_u32(ts_alignment(S + (j ? 0x1a8 : 0x120)));
    {
        const uint64_t W = rq(S + 0xf0), W0 = W ? rq(W) : 0;
        ts_u32(ts_r32(W0)), ts_u32(W0 ? ts_r32(W0 + 0x20) : 0), ts_u32(W ? ts_r32(W + 0xc) : 0), ts_u32(W ? ts_r32(W + 0x2c) : 0);
    }
    {
        const uint64_t vt = rq(S), f28 = vt ? hos_code_ptr_as_guest(rq(vt + 0x28)) : 0, f20 = vt ? hos_code_ptr_as_guest(rq(vt + 0x20)) : 0;
        const int ground = f28 == hos_img_addr(0x807fae10) && f20 == hos_img_addr(0x807fae20);
        if (!ground)
            hos_log("model mirror: tera select: stage %#llx's LOD ranges vfunc %#llx / %#llx is not the Ground stage's: zeros handed over",
                    (unsigned long long)S, (unsigned long long)f28, (unsigned long long)f20);
        ts_read(ground ? S + 0x18 : 0, 0x88);
    }
    /* (the node tree first, for the largest id; written after the residency) */
    uint32_t nn = 0, maxid = 0;
    const uint64_t root = rq(T + 8);
    if (root) s_ts_nodes[nn++] = root;
    for (uint32_t i = 0; i < nn; i++) {
        uint16_t id = 0;
        sread(s_ts_nodes[i] + 2, &id, 2);
        if (id > maxid) maxid = id;
        uint64_t ch[4] = {0, 0, 0, 0};
        sread(s_ts_nodes[i] + 0x20, ch, sizeof ch);
        for (int c = 0; c < 4; c++)
            if (ch[c] && nn < kTsNodes) s_ts_nodes[nn++] = ch[c];
    }
    /* (the residency) */
    {
        const uint64_t R = rq(S + 0x418);
        const uint8_t f = ts_r8(R ? R + 0x448 : 0);
        const uint32_t nw = (maxid >> 5) + 2;
        ts_u8(f), ts_u32(nw);
        ts_read(R ? rq(R + 8ull * (f >> 1 & 1)) : 0, 8 * nw);
        for (uint32_t o = 0x7c; o <= 0x10c; o += 0x90) {
            const uint32_t n = R ? ts_r32(R + o) : 0;
            const uint64_t L = R ? rq(R + o + 4) : 0;
            ts_u32(L ? n : 0);
            for (uint32_t i = 0; L && i < n; i++) ts_u8(ts_r8(rq(L + 8ull * i) ? rq(L + 8ull * i) + 1 : 0));
        }
    }
    /* (the scene) */
    ts_u32(ts_r32(T)), ts_u8(ts_r8(T + 7));
    ts_read(T + 0x18, 16), ts_read(T + 0x30, 4), ts_read(T + 0x38, 4);
    const uint32_t nd = ts_r32(T + 0x80);
    const uint64_t D = rq(T + 0x88), def = (uint64_t)g_84eb0920;
    const uint8_t want_id = ts_r8(S + 0x420);
    uint64_t sd = 0;
    ts_u32(D ? nd : 0);
    for (uint32_t i = 0; D && i < nd; i++) {
        const uint64_t d = rq(D + 8ull * i);
        ts_read(d, 5);
        if (!sd && d && ts_r8(d) == want_id) sd = d;
    }
    ts_read(def, 5);
    if (!sd) sd = def;
    const uint8_t slot = ts_r8(sd ? sd + 1 : 0);
    /* (the context) */
    ts_read(rq(C), 0x30), ts_read(C + 8, 12), ts_read(C + 0x14, 4), ts_read(C + 0x18, 4);
    /* (the nodes) */
    ts_u64(root), ts_u32(nn);
    for (uint32_t i = 0; i < nn && !s_ts_over; i++) {
        uint8_t N[0x40];
        memset(N, 0, sizeof N);
        sread(s_ts_nodes[i], N, sizeof N);
        uint32_t mask;
        uint64_t res;
        memcpy(&mask, N + 0xc, 4), memcpy(&res, N + 0x10, 8);
        ts_u64(s_ts_nodes[i]), ts_put(N + 0x18, 8), ts_put(N + 0x20, 32);
        ts_u8(N[0]), ts_put(N + 2, 2), ts_u32(mask);
        const uint32_t cnt = (uint32_t)__builtin_popcount(mask);
        const int has_slot = slot < 32 && (mask >> slot & 1);
        const uint32_t slot_k = has_slot ? (uint32_t)__builtin_popcount(mask & ((1u << slot) - 1)) : ~0u;
        for (uint32_t j = 0; j < cnt; j++) {
            const uint64_t r = res ? rq(res + 8ull * j) : 0;
            uint8_t Rb[0x20];
            memset(Rb, 0, sizeof Rb);
            if (r) sread(r, Rb, sizeof Rb);
            uint64_t data;
            memcpy(&data, Rb + 8, 8);
            ts_u64(r), ts_put(Rb + 0x14, 4), ts_put(Rb + 0x18, 4), ts_u8(data != 0), ts_put(Rb + 0x1c, 4);
            const int bounds = j == slot_k && data;
            ts_u8((uint8_t)bounds);
            if (!bounds) continue;
            uint8_t H[0x208];
            if (!sread(data + 0x4d8, H, sizeof H)) memset(H, 0, sizeof H);
            ts_put(H, sizeof H);
            uint32_t L = H[1] > 16 ? 16 : H[1], bias = 0;
            if (H[0] == 0) memcpy(&bias, H + 0x10, 4);
            ts_u32(L);
            for (uint32_t lv = 1; lv < L; lv++) {
                const uint8_t *Lh = H + 8 + 0x20 * lv;
                uint64_t tx;
                uint16_t dx, dz;
                memcpy(&tx, Lh, 8), memcpy(&dx, Lh + 0x10, 2), memcpy(&dz, Lh + 0x12, 2);
                const uint32_t n = (uint32_t)dx * dz * Lh[0x0e];
                ts_bytes(tx ? tx - bias : 0, n);
            }
        }
    }
    ts_read(T + 0x34, 4);   /* (the scene's y offset, last: tera_scene_view_refresh's gsys_user0 +0x14, 0x80a33ba8 / 0x80a33e70) */
    if (s_ts_over) hos_log("model mirror: tera select: the snapshot of stage %#llx is over %u bytes: not handed over",
                           (unsigned long long)S, kTsBuf);
    else {
        hr.engine_block(EB_TERA_SELECT_IN | k, hos_present_count, s_ts_buf, s_ts_len);
        hos_log("model mirror: tera select inputs: stage %#llx slot %u, %u nodes, %u bytes at present %lld", (unsigned long long)S, k, nn,
                s_ts_len, (long long)hos_present_count);
    }
    os_mutex_unlock(&s_ts_lock);
}
static struct { long long present; uint32_t on, zero; uint8_t b[48]; } s_tg_pass[16];
PATCH_AT(0x80435cd0, word(0xf95a1f34), before, none, mirror_tera_pass, w1, x2, w23, x25, x8) {
    if (!level() || !hr.engine_block || (w23 & 0xff) >= 16) return;
    const uint32_t pass = w23 & 0xff;
    const uint64_t ctx = rq(x2), a10 = rq(x2 + 0x10), gate = a10 ? rq(a10 + 8) : 0;
    os_mutex_lock(&s_tg_lock);
    if (s_tg_pass[pass].present != hos_present_count) {
        /* (the previous present's, complete: handed over when this present's first draw comes) */
        if (s_tg_pass[pass].present >= 0) {
            memcpy(s_tg_pass[pass].b + 40, &s_tg_pass[pass].on, 4), memcpy(s_tg_pass[pass].b + 44, &s_tg_pass[pass].zero, 4);
            hr.engine_block(0x21100 | pass, s_tg_pass[pass].present, s_tg_pass[pass].b, 48);
        }
        uint8_t *b = s_tg_pass[pass].b;
        memset(b, 0, 48);
        uint8_t cam = 0, f21 = 0, cd = 0;
        if (ctx) sread(ctx + 0x63, &cam, 1);
        const uint64_t o = rq(x25 + 0x3438);
        if (o) sread(o + 0x21, &f21, 1);
        const uint64_t go = g_84e97e68;
        if (go) sread(go + 0x1e8, &cd, 1);
        const uint32_t hv[2] = {w1, cam};
        memcpy(b, hv, 8);
        b[8] = f21, b[9] = cd & 1;
        uint64_t mesh[6] = {0};
        sread(pass == 7 ? go + 0x1b0 : x8 + 0x128, mesh, sizeof mesh);   /* (pass 7: the alternate meshes, 0x80435c6c..0x80435c7c) */
        if (mesh[0]) {
            const uint64_t vt = rq(mesh[0]), fn = vt ? rq(vt + 0x60) : 0;
            uint32_t res = 0;
            b[10] = fn && fn == CODE_PTR(f_tera_grid_cells_x);
            sread(mesh[0] + 0x30, &res, 4);
            memcpy(b + 12, &res, 4);
        }
        for (int k = 0; k < 6; k++) {
            int32_t c = 0;
            if (mesh[k]) sread(mesh[k] + 0x28, &c, 4);
            memcpy(b + 16 + 4 * k, &c, 4);
        }
        s_tg_pass[pass].present = hos_present_count, s_tg_pass[pass].on = 0, s_tg_pass[pass].zero = 0;
        hr.engine_block(0x21100 | pass, hos_present_count, b, 48);   /* (again with the draw counts at the next present) */
        if (hos_present_count == dump_present())
            hos_log("model mirror: tera pass %u: tera view %u camera %u scene +0x21 %#x cascades disabled %u resolution %u (default vfunc %u) at present %lld",
                    pass, w1, cam, f21, cd & 1, *(uint32_t *)(b + 12), b[10], (long long)hos_present_count);
    }
    if (gate) s_tg_pass[pass].on++;
    else s_tg_pass[pass].zero++;
    os_mutex_unlock(&s_tg_lock);
}
/* tera_view_mask_build's plane build f_8043e080 (bl at 0x8043d880): s0 the far distance (< 0: F's far with the box
   pre-test; 0: no far plane, 5 planes; > 0: the far plane at s0), x24 F. Each distinct (s0, F far) once */
PATCH_AT(0x8043d880, word(0x94000200), before, none, mirror_probe_tera_planes, s0, x24) {
    if (!cube_window()) return;
    float f[3] = {0, 0, 0};
    uint8_t flags = 0;
    uint32_t bits;
    __builtin_memcpy(&bits, &s0, 4);
    sread(x24 + 0x1c8, f, sizeof f), sread(x24 + 0x268, &flags, 1);
    if (!tv_first(4ull << 40 | bits)) return;
    hos_log("model mirror: probe tera planes: s0 %g; F %#llx near %g far %g fovy %g F+0x268 %#x at present %lld", s0, (unsigned long long)x24, f[0],
            f[1], f[2], flags, (long long)hos_present_count);
}
/* tera_view_mask_build 0x8043d720 at entry (all three callers: draw_deformable_model, tera_drawable_precull, f_83a741c0):
   w2 the tera view, w3 the camera index, x4 F, x5 O, x30 the caller. Each distinct (view, camera, O set, caller) once */
PATCH_AT(0x8043d720, word(0xd503237f), before, none, mirror_probe_tera_mask_entry, w2, w3, x4, x5, x30) {
    if (!cube_window()) return;
    const uint64_t lr = guest_of(x30);
    if (hos_present_count != dump_present()) return;
    const uint64_t key = 3ull << 40 | (uint64_t)(w2 & 0xff) << 32 | (uint64_t)(w3 & 0xff) << 24 | (uint64_t)(x5 != 0) << 23 | (lr & 0x7fffff);
    if (!tv_first(key)) return;
    float nf[3] = {0, 0, 0}, o6a0 = 0, o6a4 = 0;
    uint32_t o0 = 0;
    uint8_t o6df = 0;
    sread(x4 + 0x1c8, nf, sizeof nf);
    if (x5) sread(x5, &o0, 4), sread(x5 + 0x6a0, &o6a0, 4), sread(x5 + 0x6a4, &o6a4, 4), sread(x5 + 0x6df, &o6df, 1);
    hos_log("model mirror: probe tera_view_mask_build entry from %#llx: tera view %u camera %u; F %#llx near %g far %g fovy %g; O %#llx "
            "w[O] %#x f[O+0x6a0] %g f[O+0x6a4] %g b[O+0x6df] %u at present %lld", (unsigned long long)lr, (unsigned)(w2 & 0xff),
            (unsigned)(w3 & 0xff), (unsigned long long)x4, nf[0], nf[1], nf[2], (unsigned long long)x5, o0, o6a0, o6a4, o6df,
            (long long)hos_present_count);
}
/* f_804295a0 (a placement unit set: units [[set+0x140] + 8i], i < w[set+0x100]) copies bit 0 of the unit's instance
   record h[rec+0x86] into w[mu+8] at 0x80429b58 and 0x80429cf0 (x24 mu, w9 the word). mirror_draw_24's debug.watch on
   Land_LonLon_Carriage_A_01's w[mu+8] found the first (p356, 0xffffffff -> 0xfffffffe) */
PATCH_AT(0x80429b58, word(0xb9000b09), before, none, mirror_view_placement_a, x24, x9) { if (level()) hr.model_view_bit0(x24, (int)(x9 & 1)); }
PATCH_AT(0x80429cf0, word(0xb9000b09), before, none, mirror_view_placement_b, x24, x9) { if (level()) hr.model_view_bit0(x24, (int)(x9 & 1)); }
PATCH_AT(0x83379c94, word(0xb900092a), before, none, mirror_view_83379c40, x9, x10) { if (level()) view_other(2, x9, (uint32_t)x10); }
PATCH_AT(0x82965d6c, word(0xb9000909), before, none, mirror_view_82965d20, x8, x9) { if (level()) view_other(3, x8, (uint32_t)x9); }
PATCH_AT(0x831e1da8, word(0xb900090a), before, none, mirror_view_831e1cc0, x8, x10) { if (level()) view_other(4, x8, (uint32_t)x10); }

/* ---- run requests (census only). (1) actor_model_calc 0x800cdbe0 (x0 = the actor) in the dump's window: the groups of
   its holder list [[actor+0x270]+0x1d0] (count w +0x20, entries [+0x28] of 0x28: +0 the group, b +8 the add's gate).
   (2) the stores to D+0xe5 that change it: model_draw_state_visible_set 0x82e3d280 (x0 D, w1), model_draw_state_reset's
   0x8088e530 (x0 D, 1), the link copy in actor_model_state_update 0x800d5630 (x28 D, w8), with the caller and the
   link D+0x260 */
enum { kCalc = 2048 };
static struct { uint64_t g; uint8_t b8, k; uint32_t n; } s_calc[kCalc];
static uint32_t s_calc_n;
PATCH_AT(0x800cdbe0, word(0xd503237f), before, none, mirror_actor_model_calc, x0) {
    if (!level()) return;
    const long long at = dump_present();
    if (at < 0 || hos_present_count != at) return;
    const uint64_t h = rq(x0 + 0x270), hl = h ? rq(h + 0x1d0) : 0;
    if (!hl) return;
    uint32_t n = 0;
    sread(hl + 0x20, &n, 4);
    const uint64_t e = rq(hl + 0x28);
    os_mutex_lock(&s_walk_lock);
    for (uint32_t i = 0; i < n && i < 64 && e; i++) {
        const uint64_t g = rq(e + 0x28ull * i);
        uint8_t b8 = 0, k = 0;
        sread(e + 0x28ull * i + 8, &b8, 1);
        if (g) sread(g + 0x24a, &k, 1);
        uint32_t j = 0;
        for (; j < s_calc_n && s_calc[j].g != g; j++) {}
        if (j == s_calc_n && s_calc_n < kCalc) s_calc_n++;
        if (j < kCalc) s_calc[j].g = g, s_calc[j].b8 = b8, s_calc[j].k = k, s_calc[j].n++;
    }
    os_mutex_unlock(&s_walk_lock);
}
enum { kDraw = 1024 };
static struct { uint64_t D, lr, link; long long at; uint8_t v, site; } s_dstate[kDraw];
static uint32_t s_dstate_n;
static void dstate(uint64_t D, uint32_t v, uint64_t lr, int site) {
    uint8_t old = 0;
    sread(D + 0xe5, &old, 1);
    if ((old & 1) == (v & 1) && site == 0) return;
    os_mutex_lock(&s_walk_lock);
    const uint32_t i = s_dstate_n++ % kDraw;
    s_dstate[i].D = D, s_dstate[i].lr = lr, s_dstate[i].link = rq(D + 0x260), s_dstate[i].at = hos_present_count;
    s_dstate[i].v = (uint8_t)(v & 1), s_dstate[i].site = (uint8_t)site;
    os_mutex_unlock(&s_walk_lock);
}
PATCH_AT(0x82e3d280, word(0x39439409), before, none, mirror_dstate_visible_set, x0, x1, x30) { if (level()) dstate(x0, (uint32_t)x1, x30, 0); }
PATCH_AT(0x8088e530, word(0x39039408), before, none, mirror_dstate_reset, x0, x30) { if (level()) dstate(x0, 1, x30, 1); }
PATCH_AT(0x800d5630, word(0x39039788), before, none, mirror_dstate_link, x28, x8, x30) { if (level()) dstate(x28, (uint32_t)x8, x30, 2); }
/* ---- run request (shadows.md "Recipe: the depth bias"): render_job_record's load of the per-view bias table
   (0x80086184: x8 = X + 8m, x9 = X = ctx+0x18; ctx at sp+0x108, so ctx+0x39 = b[sp+0x141], ctx+0x64 = w[sp+0x16c]),
   in debug.dump's frame: the distinct (X, m, kind, cascade, units, factor) */
enum { kBias = 64 };
static struct { uint64_t X; uint32_t m, kind, casc, n; float units, factor; } s_bias[kBias];
static uint32_t s_bias_n;
PATCH_AT(0x80086184, word(0xbd44cd00), before, none, mirror_bias_load, x8, x9, sp) {
    if (!level()) return;
    const long long at = dump_present();
    if (at < 0 || hos_present_count != at) return;
    uint8_t kind = 0;
    uint32_t casc = 0;
    float units = 0, factor = 0;
    sread(sp + 0x141, &kind, 1), sread(sp + 0x16c, &casc, 4), sread(x8 + 0x4c8, &units, 4), sread(x8 + 0x4cc, &factor, 4);
    const uint32_t m = (uint32_t)((x8 - x9) >> 3);
    os_mutex_lock(&s_walk_lock);
    uint32_t i = 0;
    for (; i < s_bias_n && !(s_bias[i].X == x9 && s_bias[i].m == m && s_bias[i].kind == kind && s_bias[i].casc == casc &&
                             s_bias[i].units == units && s_bias[i].factor == factor); i++) {}
    if (i == s_bias_n && s_bias_n < kBias) {
        s_bias_n++;
        s_bias[i].X = x9, s_bias[i].m = m, s_bias[i].kind = kind, s_bias[i].casc = casc, s_bias[i].units = units, s_bias[i].factor = factor;
    }
    if (i < kBias) s_bias[i].n++;
    os_mutex_unlock(&s_walk_lock);
}
static void bias_log(const uint64_t *scenes, uint32_t ns) {
    for (uint32_t i = 0; i < s_bias_n; i++)
        hos_log("model mirror: bias load in the dump's frame: X %#llx m %u ctx+0x39 %u ctx+0x64 %u: units %g factor %g (%u loads)",
                (unsigned long long)s_bias[i].X, s_bias[i].m, s_bias[i].kind, s_bias[i].casc, s_bias[i].units, s_bias[i].factor, s_bias[i].n);
    for (uint32_t i = 0; i < ns; i++) {
        const uint64_t V = rq(scenes[i] + 0x3270), P = V ? rq(V + 0x168) : 0, views = V ? rq(V + 0x138) : 0;
        float u = 0, f = 0;
        if (P) sread(P + 0x1c38, &u, 4), sread(P + 0x1c58, &f, 4);
        hos_log("model mirror: bias params: scene %#llx V %#llx P %#llx: P+0x1c38 %g P+0x1c58 %g; views [V+0x138] %#llx",
                (unsigned long long)scenes[i], (unsigned long long)V, (unsigned long long)P, u, f, (unsigned long long)views);
        for (uint32_t v = 0; views && v < 8; v++) {
            const uint64_t X = views + 0x5548ull * v;
            uint16_t on = 0;
            float t[16];
            sread(X + 0x54dc, &on, 2);
            if (!sread(X + 0x4c8, t, sizeof t)) continue;
            hos_log("model mirror: bias table of view %u (X %#llx, h+0x54dc %#x): m0..7 units/factor %g/%g %g/%g %g/%g %g/%g %g/%g %g/%g %g/%g %g/%g",
                    v, (unsigned long long)X, on, t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8], t[9], t[10], t[11], t[12], t[13], t[14], t[15]);
        }
    }
}
static void walk_census(FILE *f, uint64_t g, uint64_t mu) {
    int req = 0;
    for (uint32_t i = 0; i < s_walk_win_n && !req; i++) req = s_walk_win[i] == g;
    int calc = -1, b8 = -1, k = -1;
    for (uint32_t i = 0; i < s_calc_n; i++)
        if (s_calc[i].g == g) calc = (int)s_calc[i].n, b8 = s_calc[i].b8, k = s_calc[i].k;
    fprintf(f, "\t%d\t%d\t%d\t%d\t%#llx", req, calc, b8, k, (unsigned long long)view_d_of(mu));
}
static void dstate_log(void) {
    static const char *const kSite[3] = {"model_draw_state_visible_set", "model_draw_state_reset", "the link copy"};
    const uint32_t n = s_dstate_n < kDraw ? s_dstate_n : kDraw;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t j = s_dstate_n <= kDraw ? i : (s_dstate_n + i) % kDraw;
        hos_log("model mirror: draw state D %#llx +0xe5 = %u at present %lld by %s, return %#llx, link D+0x260 %#llx",
                (unsigned long long)s_dstate[j].D, s_dstate[j].v, s_dstate[j].at, kSite[s_dstate[j].site],
                (unsigned long long)s_dstate[j].lr, (unsigned long long)s_dstate[j].link);
    }
}
/* the engine's three walk lists of each scene at the fence, for the mirror's check (Mirror::check_walk) */
static void walk_check(const uint64_t *groups, uint32_t ng) {
    uint64_t scenes[16];
    uint32_t ns = 0;
    for (uint32_t i = 0; i < ng; i++) {
        const uint64_t L = rq(groups[i] + 0x60);
        uint32_t j = 0;
        for (; j < ns && scenes[j] != L; j++) {}
        if (L && j == ns && ns < 16) scenes[ns++] = L;
    }
    for (uint32_t i = 0; i < ns; i++)
        for (uint32_t k = 0; k < 3; k++) {
            uint32_t n = 0, cap = 0;
            sread(scenes[i] + 0x3240 + 0x10 * k, &n, 4), sread(scenes[i] + 0x3244 + 0x10 * k, &cap, 4);
            if (n > cap) n = cap;
            const uint64_t a = rq(scenes[i] + 0x3248 + 0x10 * k);
            for (uint32_t e = 0; e < n && a; e++) hr.check_walk(rq(a + 8ull * e), (uint8_t)k);
        }
    hr.check_walk_end();
    hos_log("model mirror: walk lists read at the fence in %u scenes", ns);
    bias_log(scenes, ns);
}

static void drawtests_census(const uint64_t *groups, uint32_t ng) {
    FILE *f = fopen("mirror_drawtests.tsv", "w");
    if (!f) return;
    fprintf(f, "group\tscene\tin3218\tin3248\tin3258\tg240\tg241\tg20\tnode\tnode1e\tmu\tname\tmu8\tmat31\tV3b2c\tV3b39"
               "\tmu24\tmu10\tX\tX22\tinst_bit0\tinst_n\tanim168\tanim10\tanim18\tanim20\tanim28\tanim30\tanim38\tsk\tsk8\tsk4a\tsk50\tnbones"
               "\twalk_req\tcalc_n\tcalc_b8\tg24a\tD\n");
    for (uint32_t gi = 0; gi < ng; gi++) {
        const uint64_t g = groups[gi];
        uint8_t G[0x250];
        if (!sread(g, G, sizeof G)) continue;
        const uint64_t L = fq(G, 0x60);
        int in[3] = {-1, -1, -1};
        uint32_t v3b2c = 0;
        uint8_t v3b39 = 0;
        if (L && sread(L, s_scene, sizeof s_scene)) {
            in[0] = in_list(fq(s_scene, 0x3218), fw(s_scene, 0x3210), g);
            in[1] = in_list(fq(s_scene, 0x3248), fw(s_scene, 0x3240), g);
            in[2] = in_list(fq(s_scene, 0x3258), fw(s_scene, 0x3250), g);
            const uint64_t V = fq(s_scene, 0x3270);
            if (V) sread(V + 0x3b2c, &v3b2c, 4), sread(V + 0x3b39, &v3b39, 1);
        }
        uint32_t n = fw(G, 0x10);
        if (fh(G, 0x248) < n) n = fh(G, 0x248);
        if (n > kMaxNodes) n = kMaxNodes;
        const uint64_t nodes = fq(G, 0x18);
        if (!nodes || !sread(nodes, s_nodes, 0x38ull * n)) n = 0;
        for (uint32_t i = 0; i < n; i++) {
            const uint8_t *node = s_nodes + 0x38ull * i;
            const uint64_t mu = fq(node, 0);
            uint8_t M[0x170];
            if (!mu || !sread(mu, M, sizeof M)) continue;
            char name[128];
            unit_name(mu, name, sizeof name);
            uint8_t mat31 = 0;
            const uint64_t ms = fq(M, 0x38);
            if (ms) sread(ms + 0x31, &mat31, 1);
            const uint64_t X = fq(M, 0x48);
            uint16_t x22 = 0;
            uint32_t bit0 = 0, ninst = 0;
            uint8_t XB[0x28];
            if (X && sread(X, XB, sizeof XB)) {
                x22 = fh(XB, 0x22);
                const uint64_t arr = fq(XB, 0x10);
                const uint32_t ns = x22 < kMaxInstances ? x22 : kMaxInstances;
                if (arr && sread(arr, s_iptr, 8ull * ns))
                    for (uint32_t j = 0; j < ns; j++) {
                        uint16_t h86 = 0;
                        if (s_iptr[j] && sread(s_iptr[j] + 0x86, &h86, 2)) ninst++, bit0 += h86 & 1;
                    }
            }
            const uint64_t SKp = fq(M, 0xf8);
            uint32_t sk8 = 0;
            uint16_t sk4a = 0, nbones = 0;
            uint64_t sk50 = 0;
            if (SKp) {
                sread(SKp + 8, &sk8, 4), sread(SKp + 0x4a, &sk4a, 2), sk50 = rq(SKp + 0x50);
                const uint64_t res = rq(SKp);
                if (res) sread(res + 0x38, &nbones, 2);
            }
            const uint64_t A = fq(M, 0x168);
            uint64_t AB[8] = {0};
            if (A) sread(A, AB, sizeof AB);
            fprintf(f, "%#llx\t%#llx\t%d\t%d\t%d\t%#x\t%#x\t%u\t%u\t%#x\t%#llx\t%s\t%#x\t%#x\t%#x\t%#x\t%u\t%#x\t%#llx\t%u\t%u\t%u"
                       "\t%#llx\t%#llx\t%#llx\t%#llx\t%#llx\t%#llx\t%#llx\t%#llx\t%#x\t%#x\t%#llx\t%u",
                    (unsigned long long)g, (unsigned long long)L, in[0], in[1], in[2], G[0x240], G[0x241], fw(G, 0x20), i,
                    node[0x1e], (unsigned long long)mu, name, fw(M, 8), mat31, v3b2c, v3b39, fh(M, 0x24), fh(M, 0x10),
                    (unsigned long long)X, x22, bit0, ninst, (unsigned long long)A, (unsigned long long)AB[2],
                    (unsigned long long)AB[3], (unsigned long long)AB[4], (unsigned long long)AB[5], (unsigned long long)AB[6],
                    (unsigned long long)AB[7], (unsigned long long)SKp, sk8, sk4a, (unsigned long long)sk50, nbones);
            walk_census(f, g, mu);
            fputc('\n', f);
        }
    }
    fclose(f);
}

/* (debug.dump's present, as diag_trace.c reads it; -1: none) */
static long long dump_present(void) {
    static long long at = -2;
    if (at == -2) {
        const char *p = setting_str(SET_DBG_DUMP);
        if (!p || !*p) p = setting_str(SET_DBG_DRAWLOG);
        if (!p || !*p) p = setting_str(SET_HR_COMPARE);   /* (the comparator's present: hr draws its frame there) */
        at = p && *p ? atoll(p) : -1;
    }
    return at;
}

/* ---- the stage marks and the fence (module_calc, main thread) */

static void stage(int k) {
    if (!level()) return;
    s_stage = k;
    static int told[kStages];
    if (!told[k]) {   // (the first time only: that the steady-state marks are reached)
        told[k] = 1;
        HosThread *th = hos_self();
        hos_log("model mirror: stage mark '%s' on %s at present %lld", kStageNames[k], th ? hos_thread_name(th) : "?",
                (long long)hos_present_count);
    }
}
PATCH_AT(0x80706d3c, word(0x97e5a779), before, none, mirror_stage_a, k(1)) { stage((int)k_1); }
PATCH_AT(0x80706d3c, word(0x97e5a779), after, none, mirror_stage_a_end, k(2)) { stage((int)k_2); }
PATCH_AT(0x80707314, word(0x97e5a603), before, none, mirror_stage_b, k(3)) { stage((int)k_3); }
PATCH_AT(0x80707314, word(0x97e5a603), after, none, mirror_stage_b_end, k(4)) { stage((int)k_4); }
PATCH_AT(0x807074b4, word(0x17e5a59b), before, none, mirror_stage_c, k(5)) { stage((int)k_5); }
/* (the per-call streams (0x20400 | view, 0x20900, 0x20c00, 0x21300, 0x21400, 0x21500) send a present's records when
   the next present's first call comes, after the host took the compared present's state at its fence: at the fence
   (the calc joined: the present's calls are done) the compared present's records are sent too. A stream whose count
   grows after this is logged at its rotation (pstream_check)) */
static uint32_t s_fence_n[6];
static void ps_send_now(struct pstream *s, int i) {
    const long long pc = hos_present_count;
    if (s->present != pc) return;
    const uint32_t n = s->n[pc & 1] < s->max ? s->n[pc & 1] : s->max;
    s_fence_n[i] = n;
    if (n) hr.engine_block(s->bank, pc, s->buf[pc & 1], n * s->rec);
}
static void fence_flush_streams(void) {
    if (!hr.engine_block) return;
    const long long pc = hos_present_count;
    ps_send_now(&s_vl, 0), ps_send_now(&s_in, 1), ps_send_now(&s_dr, 2);
    if (s_vr_present == pc) {
        const uint32_t n = s_vr_n[pc & 1] < kVrMax ? s_vr_n[pc & 1] : kVrMax, ne = s_e5_n[pc & 1] < kE5Max ? s_e5_n[pc & 1] : kE5Max;
        s_fence_n[3] = n, s_fence_n[4] = ne;
        if (n) hr.engine_block(0x20900, pc, s_vr_buf[pc & 1], n * kVrRec);
        if (ne) hr.engine_block(0x20c00, pc, s_e5_buf[pc & 1], ne * kE5Rec);
    }
    if (s_cm_present == pc) s_fence_n[5] = s_cm_n[pc & 1], cm_send(pc);
    hos_log("model mirror: the per-call streams of present %lld sent at its fence: %u / %u / %u / %u / %u / %u records "
            "(0x21500 / 0x21300 / 0x21400 / 0x20900 / 0x20c00 / 0x20400)", (long long)pc, s_fence_n[0], s_fence_n[1], s_fence_n[2],
            s_fence_n[3], s_fence_n[4], s_fence_n[5]);
}
/* (the fence: the main thread's next step after the calc, frame_wait_present_acquire; stage C has joined, the late
   BaseProc step with it. At debug.dump's frame, the cross-check) */
PATCH_AT(0x81207a50, word(0xd503237f), before, none, mirror_fence, k(6)) {
    stage((int)k_6);
    if (level() && hr.walk_frame) hr.walk_frame();   /* (the frame's window of draw requests closes here) */
    fs_flush();   /* (the present's registration objects: before the compared present's draw takes the copy) */
    static int done;
    const long long at = dump_present();
    if (!level() || done || at < 0 || hos_present_count < at) return;
    done = 1;
    s_fencing = 1;
    os_mutex_lock(&m_lock);
    memset(s_seen, 0, sizeof s_seen);
    uint32_t n = hr.shown_groups(s_groups, kMaxGroups), ninst = 0;
    if (n > kMaxGroups) n = kMaxGroups;
    hr.check_begin();
    hr.frame_begin(hos_present_count);
    /* (the scene's clocks (hr/port/view_clocks.h) at the fence, on the scene S dynres_a job 2 last advanced them on (their
       only writer in a frame): the words S+0x3b14 / +0x3b18, the floats S+0x3b3c / +0x3b40, the four (period, time) at
       +0x3bd8) */
    {
        const uint64_t S = s_clock_scene;
        uint8_t c[48];
        if (S && hr.scene_clocks && sread(S + 0x3b14, c, 8) && sread(S + 0x3b3c, c + 8, 8) && sread(S + 0x3bd8, c + 16, 32))
            hr.scene_clocks(c);
    }
    ms_send();
    mc_send();
    s_vchk_n = 0;
    for (uint32_t i = 0; i < n; i++) snapshot_group(s_groups[i], &ninst);
    if (s_vchk_n && hr.engine_block) hr.engine_block(0x21310, hos_present_count, s_vchk, 16 * s_vchk_n);
    walk_check(s_groups, n);
    hr.frame_end(1);
    os_mutex_unlock(&m_lock);
    drawtests_census(s_groups, n);
    dstate_log();
    s_fencing = 0;
    census_log();
    pose_census_log();
    snap_flush(1);
    fence_flush_streams();
    /* (hr.mirror_draw: hr draws what the calls placed, on its own worker, into hr_<present>/ beside the dump) */
    void (*draw)(const char *, int64_t) = NULL;
    if (hr_host_module()) *(void **)&draw = os_lib_sym(hr_host_module(), "hr_host_mirror_draw");
    if (draw) {
        const char *d = setting_str(SET_DBG_DUMPDIR);
        char out[512];
        snprintf(out, sizeof out, "%s/hr_%lld", d && *d ? d : ".", (long long)hos_present_count);
        draw(out, hos_present_count);
    }
}
