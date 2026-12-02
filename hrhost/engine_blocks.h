/* The engine blocks' ids: one registry, shared by the patch (games/oot/patches/model_mirror.c sends through it: an id
   no entry holds is dropped and named) and the host (hrhost/mirror_draw.cpp names every received id that no entry
   holds, and takes a block only by its registered id). Each hand-over owns [id, id + span). C and C++. */
#pragma once

#include <stddef.h>
#include <stdint.h>

enum {
    EB_GRID_M23 = 0x23300,          /* | view: mirror_grid_m23, the staging grid c3's m23 gets, at depth_grid_camera_write (a check value) */
    EB_FOLIAGE_CTX_IN = 0x23400,    /* | view j: mirror_foliage_ctx_inputs, vegetation_ctx_update's inputs (struct fol_ctx_in) */
    EB_VIEW_SLOT_C3 = 0x23200,      /* | k: mirror_view_slot_c3, view k's own context copy ([P+0x18] + 0x480 k; a check value) */
    EB_VIEW_C3 = 0x21a00,           /* | b[E+8] (not 0): c3_block, the other views' c3 */
    EB_FOLIAGE_STATE = 0x21b00,     /* mirror_foliage_state */
    EB_FOLIAGE_DISPATCH = 0x21b01,  /* mirror_foliage_dispatch_* */
    EB_WATER_LIST_IN = 0x21e00,     /* mirror_water_list_inputs (view 0) */
    EB_MODEL_SETUP_IN = 0x21f00,    /* ms_send: the model setup ports' inputs */
    EB_MODEL_CASCADE_SETUP = 0x23000, /* mc_send: model_instance_setup step 4 / f_80513080's inputs per unit, as at the setup */
    EB_MODEL_CASCADE_NOW = 0x23100, /* mc_send: the same re-read at the compared present (the call results cached) */
    EB_GRID_DEPTH_IN = 0x22000,     /* | view: mirror_grid_depth_inputs, cull_grid_occluder's inputs */
    EB_GRID_DEPTH_OUT = 0x22f00,    /* | view: mirror_grid_depth_out, O after cull_grid_occluder (a check value; 0x818's layout after a header) */
    EB_GUEST_OBJECTS = 0x22100,     /* snap_flush: the guest objects the ports read (cull, shadows, effects) */
    EB_VIEW_CAMERA_IN = 0x23a00,    /* mirror_view_slot_c3: the main view's record and its writer's inputs at ubo_view_camera_write's entry (struct view_camera_in) */
    EB_GUEST_DELTA = 0x22101,       /* fs_flush: every present, the registration objects changed since the last (struct guest_delta_head) */
    EB_TERA_NORMALMAP = 0x22300,    /* mirror_tera_normalmap: tera_normalmap_draw's inputs and block values (a check value) */
    EB_TERA_STAGES = 0x22200,       /* | stage slot: every stage of the present (0x21200's layout; tg_slot) */
    EB_TERA_MASKS = 0x24000,        /* | stage slot << 8 | camera << 4 | tera view: every stage's masks (0x21000's layout) */
    EB_TERA_MASK_INS = 0x25000,     /* | stage slot << 8 | camera << 4 | tera view: every stage's mask inputs (EB_TERA_MASK_IN's) */
    EB_TERA_CUBE_MASK_INS = 0x22c00, /* | stage slot << 4 | tera view: pass 7's (the env cube face's) mask inputs (EB_TERA_MASK_IN's) */
    EB_TERA_BINDS = 0x22e00,        /* | pass: the Ground drawer's texture slot inputs per shape (mirror_tera_binds) */
    EB_TERA_CUBE_MASKS = 0x22d00,   /* | stage slot << 4 | tera view: pass 7's mask (0x21000's layout; its camera and drawer view in it) */
    EB_TERA_MASK_IN = 0x21c00,      /* | camera << 4 | tera view: mirror_tera_mask_inputs */
    EB_TERA_SELECT_IN = 0x21d00,    /* | stage slot: mirror_tera_select_entry */
    EB_SHADOW_VIEW_UPDATE = 0x23500, /* | view: mirror_shadow_view_update, sun_shadow_view_update's inputs at its entry */
    EB_SHADOW_LIGHT = 0x23600,      /* | view: mirror_shadow_light, the light's directions after its vfunc +0x88 */
    EB_SHADOW_BIND = 0x23700,       /* | view: mirror_shadow_bind, view_slots_shadow_bind's F words and records at its entry */
    EB_SHADOW_WORDS = 0x23800,      /* | view: mirror_shadow_words, ubo_shadow_cascade_write's view 0 inverse and texel default */
    EB_RENDERING_MODE = 0x23900,    /* mirror_rendering_mode_*: scene_rendering_mode_apply's regions in and out, its calls' results (struct rm_header) */
    EB_RENDERING_MODE_NOW = 0x23901, /* ss_shadow_block at the compared present: the skies' ground and the cube cull far then (struct rm_now) */
    EB_ENV_UPDATE_IN = 0x23b00,     /* mirror_env_*: scene_env_procedural_update's inputs (phase 0, the main view), every present (struct eu_header) */
    EB_ENV_CUBE_FRAME_IN = 0x23c00, /* mirror_env_cube_frame: env_cube_frame_setup's inputs at its entry, every present it runs (struct ecf_header) */
    EB_DOF_IN = 0x23e00, /* mirror_dof_view: the depth of field's view update's inputs at its entry (struct dof_in) */
    EB_LOCAL_SHADOW_LISTS_IN = 0x23d00, /* mirror_lsl_*: the local shadows' lists at the present's first region F, the models' region F inputs, the occluder's answers (struct lsl_header) */
    EB_WATER_BODIES = 0x24900,     /* mirror_water_body: the bodies the water volumes took their boxes from (struct water_body) */
    EB_WORLD_ENV_IN = 0x24800,     /* mirror_world_env_*: scene_env_wm_update's inputs at its entry, its results and the palettes' values at scene_env_wm_apply's entry (struct we_header) */
};
static const struct eb_entry { uint32_t id, span; const char *name; } s_eb[] = {  /* (sorted by nothing; eb_find) */
    {3, 1, "c3: the main view's gsys_context copy"},
    {6, 1, "c6: the main view's environment item [scene+0x990]"},
    {0x20100, 1, "the screen-space shadow's settings ([scene+0xc08]+0x318)"},
    {0x20400, 0x100, "the cascade masks | view"},
    {0x20500, 0x100, "the sun shadow record | view"},
    {0x20600, 0x100, "the sun shadow's cascade ranges inputs at sun_shadow_view_update | view"},
    {0x20700, 0x100, "sun_shadow_split_update's inputs at its entry | view"},
    {0x20800, 0x100, "view_focus_smooth's inputs at scene_resolution_update's call | view"},
    {0x20900, 1, "the view records"},
    {0x20c00, 1, "the shape loop inputs (view 0)"},
    {0x20e00, 0x100, "the foliage manager's parameter blocks | k"},
    {0x20f00, 0x100, "the foliage UboCtx | object << 4 | copy"},
    {0x21000, 0x100, "the terrain record masks | camera << 4 | tera view"},
    {0x21100, 0x100, "draw_deformable_model's pass inputs | pass"},
    {0x21200, 0x10, "the terrain stage | tera view"},
    {0x21300, 1, "the instance cull inputs"},
    {0x21310, 1, "the instance check values"},
    {0x21400, 1, "the instanced drawer's index inputs"},
    {0x21500, 1, "the view loop's index inputs"},
    {0x21700, 1, "the local depth shadow inputs"},
    {0x21800, 1, "the effect state"},
    {EB_VIEW_C3, 0x100, "the other views' c3 | b[E+8]"},
    {EB_GRID_M23, 0x100, "the m23 staging grid at depth_grid_camera_write, tied to the occluder build | view"},
    {EB_FOLIAGE_CTX_IN, 0x10, "vegetation_ctx_update's inputs at its entry and its wind calls | view"},
    {EB_VIEW_SLOT_C3, 0x40, "the view slots' own context copies | k (the cascade cameras 5..7 among them)"},
    {EB_TERA_MASK_IN, 0x100, "tera_view_mask_build's inputs | camera << 4 | tera view"},
    {EB_TERA_SELECT_IN, 0x10, "tera_ground_select's inputs | stage slot"},
    {EB_FOLIAGE_STATE, 1, "the foliage placement's state (mode word, occlusion depth data, fluid velocity texture)"},
    {EB_FOLIAGE_DISPATCH, 1, "the foliage dispatches' state at cull_pass_calls_a"},
    {EB_WATER_BODIES, 1, "the physics bodies of the water volumes (their last SetFromBody)"},
    {EB_WATER_LIST_IN, 1, "water_volume_view_list_build's inputs and check values (view 0)"},
    {EB_MODEL_SETUP_IN, 1, "the model setup ports' inputs per live unit"},
    {EB_MODEL_CASCADE_SETUP, 1, "the cascade setup inputs per unit, at the setup"},
    {EB_MODEL_CASCADE_NOW, 1, "the cascade setup inputs per unit, re-read at the compared present"},
    {EB_GRID_DEPTH_OUT, 0x100, "O after cull_grid_occluder | view"},
    {EB_GRID_DEPTH_IN, 0x100, "cull_grid_occluder's inputs (the GridDepthBuffer, the occluder's state) | view"},
    {EB_GUEST_OBJECTS, 1, "the guest objects the ports read, at the compared present"},
    {EB_VIEW_CAMERA_IN, 1, "the main view's record at ubo_view_camera_write's entry (the c3 camera members' inputs)"},
    {EB_GUEST_DELTA, 1, "the registration objects changed since the last present, every present"},
    {EB_TERA_STAGES, 0x10, "the terrain stages | stage slot"},
    {EB_TERA_NORMALMAP, 1, "tera_normalmap_draw's inputs and its six uniform blocks' values"},
    {EB_TERA_MASKS, 0x800, "the terrain record masks | stage slot << 8 | camera << 4 | tera view"},
    {EB_TERA_CUBE_MASK_INS, 0x80, "pass 7's mask inputs | stage slot << 4 | tera view"},
    {EB_TERA_BINDS, 0x10, "the Ground drawer's texture slot inputs | pass"},
    {EB_TERA_CUBE_MASKS, 0x80, "pass 7's mask | stage slot << 4 | tera view"},
    {EB_TERA_MASK_INS, 0x800, "tera_view_mask_build's inputs | stage slot << 8 | camera << 4 | tera view"},
    {EB_SHADOW_VIEW_UPDATE, 0x100, "sun_shadow_view_update's inputs at its entry | view"},
    {EB_SHADOW_LIGHT, 0x100, "the sun light's directions in sun_shadow_view_update | view"},
    {EB_SHADOW_BIND, 0x100, "view_slots_shadow_bind's F words and cascade records at its entry | view"},
    {EB_SHADOW_WORDS, 0x100, "ubo_shadow_cascade_write's view 0 inverse view and texel default | view"},
    {EB_RENDERING_MODE, 1, "scene_rendering_mode_apply's regions at its entry and its tail call, and its calls' results"},
    {EB_RENDERING_MODE_NOW, 1, "the skies' +0xa48..+0xa57 and the cube cull far at the compared present"},
    {EB_ENV_UPDATE_IN, 1, "scene_env_procedural_update's inputs at its entry (phase 0, the main view) and its calls' results, every present"},
    {EB_ENV_CUBE_FRAME_IN, 1, "env_cube_frame_setup's inputs at its entry (the cube manager and what it follows, the frame constants)"},
    {EB_DOF_IN, 1, "the depth of field's settings, its view 0 and the stage's context, at the view update"},
    {EB_LOCAL_SHADOW_LISTS_IN, 1, "the local shadows' lists before the present's casters, the casters' region F inputs and the occluder's answers"},
    {EB_WORLD_ENV_IN, 1, "scene_env_wm_update's inputs at its entry, the palettes' values and its results (check values) at scene_env_wm_apply's entry"},
    {0x40000000u, 0x01000000u, "the render job records | pass << 16 | view << 8 | w21"},
};
/* (the entry holding id, or null) */
static inline const struct eb_entry *eb_find(uint32_t id) {
    for (size_t i = 0; i < sizeof s_eb / sizeof *s_eb; i++)
        if (id - s_eb[i].id < s_eb[i].span) return &s_eb[i];
    return NULL;
}

/* EB_GUEST_DELTA, sent at every present's fence (games/oot/patches/model_mirror.c fs_flush; hr/guest_objects.h
   GuestObjects::apply_delta keeps the copy): the head, then EB_GUEST_OBJECTS' entries {u64 address, u32 size, u16 tag,
   u16 ok} with their bytes, for the objects of the registration tags (fs_tag) the present's walk took whose bytes
   differ from the last sent present's (by hash), and every hook record of those tags. ok kGuestGone: the object was
   not taken this present (no bytes follow; the copy drops it). The records replace the last present's. first: the
   copy starts empty (the first present sent). objects / bytes: all the objects the present took (changed or not) */
enum { kGuestGone = 0xffff };
struct guest_delta_head {
    int64_t present;
    uint32_t first, objects;
    uint64_t bytes, changed_bytes;
    uint32_t changed, gone, records, dropped;
};

/* EB_VIEW_CAMERA_IN, every present: this head, then the main view's record [P+0x18] (0x480 bytes, agl::ViewCamera) as
   ubo_view_camera_write 0x806dc520 (P) reads it. pipeline_mask: w[P+0x5e0]; range_flag: w[g_84e9f6c0] (m1's range
   sign); a1: the call's flags (bit 0: a cut, m4 = this frame's m0) */
struct view_camera_in {
    uint32_t pipeline_mask, range_flag, a1, pad;
};

/* The record of EB_MODEL_CASCADE_SETUP / EB_MODEL_CASCADE_NOW, one per unit (games/oot/patches/model_mirror.c mc_read
   fills it; hrhost/mirror_draw.cpp reads it). The counts are the true ones; the arrays are cut at the caps (the host
   logs the units over each cap per present: materials up to 35 seen in Water Temple, 33 in Hyrule Field adult; shapes 76 in Fire Temple) */
enum { kMcMat = 64, kMcView = 8, kMcShape = 128, kMcItem = 128 };
struct mc_rec {
    uint64_t unit, env;
    uint8_t given, view_count, env_cascades, q_unk_20, q_flags_8a, set_flags, sphere_override, view_stride;
    uint32_t q_flags, info_flags;
    float q_min_extent[4], q_min_ratio[4], box[6], override_sphere[4];
    uint16_t n_mat, n_shape, n_item, pad0;
    uint32_t pad1;
    uint64_t vf0_seen, vp_seen;   /* (bit k: material k's +0x238 result came; bit k: a +0x190 result of material k came) */
    float shape_spheres[kMcShape][4];
    struct { uint32_t state, flags, pass_bits; uint16_t pass_flags; uint8_t state_class, cascade_mask; uint32_t view_flag0; uint8_t res_15b, pad[3]; } mat[kMcMat];
    struct { uint32_t flags, pass_bits; uint8_t draw_flags, cast_bits, pad[2]; } view[kMcMat][kMcView];
    float view_param[kMcMat][kMcView];
    uint16_t item_22[kMcItem];
    /* (the setup's own output: the view entries [E+0x10] + 12 (stride k + v) +4, +5, +8 per (material k, view v) at
       f_80513080's exit when model_instance_setup called it (mirror_setup_finish_exit); fin_seen 1 when taken) */
    uint32_t fin_seen;
    uint8_t set_30, pad2[3];   /* b[[unit+0x38]+0x30]: the material set's cascade_mask_any (mc_read) */
    struct { uint8_t e4, e5, pad[2]; uint32_t e8; } fin[kMcMat][kMcView];
};

/* The header of EB_FOLIAGE_CTX_IN | view (games/oot/patches/model_mirror.c mirror_foliage_ctx_inputs fills it; hr/foliage_ctx_port.cpp
   reads it); the bytes follow it (the layout in model_mirror.c) */
struct fol_ctx_in {
    uint64_t ctx, view, args, wind_source;
    uint32_t view_index, copies, size, seen;   /* (seen bit 0: the (W, 0) result, bit 1: the (W, 1) result) */
    uint8_t has_wind, wind_default, pad[6];
    uint64_t flags_2b0, flags_2b8;
    uint32_t w_2e00_20;
    float ef4;
    uint8_t bands[0x24];
    uint32_t wind[8], wind_stack[5], wind_call[2][4];
    /* (at 0x80588b98 (past the join 0x80588b94), the first pass of the copy loop (probe_seen bit 0): [sp+0xe8] the flags word (bit 17 clear: the
       gamedata flag 0xcea220d3 cleared it), [sp+0x108] the environment value, s12 the gamedata flag 0xebaec07f's value
       (when args +4 is unset)) */
    uint32_t probe_seen, flags_e8, env_108, s12;
    /* (taken at 0x80588b98 too, after the context objects' updates: scn = [C+0x338]: +0xc20..+0xc34, +0xd50 / +0xd54, +0xe88..+0xe94; the unit records scn+0x598 + set·0x90 + kind·0x48
       b[+8], w[+0x20]; the grid records scn+0x878 + u·0x130 b[+8], w[+0x14]) */
    uint32_t scn_c20[6], scn_d50[2], scn_e88[4];
    uint8_t unit_flags[4], grid_loaded[6], has_stage_node, pad2;   /* (has_stage_node: A = [[C+0x2a90]+0x150] != 0) */
    uint32_t unit_count[4], grid_cells[6];
    /* (the copies' block objects (k < copies) and UboBindless (index 16): the member table [[obj+0x10]] + 0xc m: +4 the offset,
       +0xa the type (m < 16), the alignment slot [[obj]+0x28], and [[[obj+0x38]+0x10]+0x100] (the CPU base)) */
    struct { uint32_t offset[16]; uint8_t type[16]; uint64_t align_slot, cpu_base; } blk[17];
    /* (the light lists: point C+0x3d0 + 0x800 k, line C+0x13f8 + 0xb20 k (k < 2), their nodes from the head's +8 in list
       order (at most 64): a point node's 0x18 bytes before its link, a line node's 0x28) */
    /* (the stage nodes' parent links (A, A+0x40's, A+0x48's): [[node+0x18]] the object, w[[node+0x18]+0xc] the generation) */
    uint64_t link_object[3];
    uint32_t link_gen[3], pad3;
    uint32_t point_count[2], line_count[2];
    uint8_t points[2][64][0x18], lines[2][64][0x28];
    /* (the `$parent` chains (N9): node_addr the three nodes' addresses (A, A+0x40's, A+0x48's; 0 absent); then the
       objects reached from them and from each other, in the order found, at most FCI_PARENTS: a live link's object
       (hasParent +0x10, link [+0x18], w[link+0xc] == w[+0x20], [link] set; the parent's kind the child's) and a stage
       parameter's +0x40 / +0x48 LodSettings (kind 1). Each: its address, kind (0 stage parameter, 1 LodSetting), its
       own link's object and generation; its 0x100 bytes follow the three nodes' in the block. parents_cut: one more was
       reached than fits */
    uint64_t node_addr[3];
    uint64_t parent_addr[8], parent_link_object[8];
    uint32_t parent_link_gen[8];
    uint8_t parent_kind[8];
    uint32_t parent_count, parents_cut;
};
enum { FCI_PARENTS = 8 };

/* EB_RENDERING_MODE (model_mirror.c mirror_rendering_mode_*; hr/rendering_mode_port.cpp): struct rm_header, then
   RM_MAX_CALLS struct rm_call (the first header.calls used), then header.regions regions as at the apply's entry, then
   the same regions as at its tail call's entry. A region is struct rm_region and its size bytes padded to 8; its bytes
   are [addr + off, addr + off + size). */
enum { RM_VERSION = 1, RM_MAX_REGIONS = 192, RM_MAX_CALLS = 48, RM_MAX_VIEWS = 16, RM_MAX_ITEMS = 32, RM_MAX_CASCADES = 16 };
enum rm_tag {                      /* (the object; index: which) */
    RM_SCENE = 1,                  /* S (x0), 0x15f8 */
    RM_L,                          /* L = [[[g_84eb50a8]+0x58]], 0x30f8 */
    RM_GATE_968,                   /* [S+0x968], 0xc */
    RM_L_2ED8, RM_L_19C0, RM_L_1A70, RM_SHADOW_PARAMS, RM_CUBE_CULL,   /* [L+0x2ed8] 9, +0x19c0 0x5cc, +0x1a70 0x1d4, +0x168 0x4e1, +0x30f0 0x18 */
    RM_VIEW_RECORD,                /* | i: [L+0x138] + 0x5548 i, +0x5f8 (8) */
    RM_VIEW_GROUPS,                /* | i: that record's [+0x5f8], +0x100 (8) */
    RM_VIEW_DEPTH_WORDS,           /* | i: its [+0x100], +0x40 (8) */
    RM_QUALITY,                    /* [S+0xb30], 0xe0 */
    RM_C00,                        /* [S+0xc00], 0x3a8 */
    RM_C00_ARRAY,                  /* | k: [c00+0x320 + 0x20 k], 4 x [c00+0x318 + 0x20 k] */
    RM_C60, RM_BF0, RM_BF0_INNER,  /* [S+0xc60] 0x294, [S+0xbf0] 0x44, [[S+0xbf0]] 0xc */
    RM_SKY,                        /* | 0: [S+0xc98], 1: [S+0xca0]; +0xa48 (0x10) */
    RM_CUBE_FAR,                   /* [S+0xb10], 0x30 */
    RM_CUBE_FAR_OWNER,             /* its [+0x28], +0x150 (8) */
    RM_ITEM,                       /* | i: [S+0x990] + 0x8d0 i, +0x190 (0x10) */
    RM_LOCAL_SHADOW, RM_C28, RM_B88,   /* [S+0xba8] 0xc30, [S+0xc28] 0x1e9, [S+0xb88] 0x12 */
    RM_CASCADE_OWNER,              /* [S+0xb28], 0x20 */
    RM_CASCADE_RECORD,             /* | i: its [+0x18] + 0x7408 i, +0x7364 (4) */
    RM_GSYS,                       /* [g_84e41668], +0xeea0 (4) */
};
enum rm_site {                     /* (the engine's result at the instruction after the call) */
    RM_SITE_FIND_EXPOSURE = 1,     /* exposure_env_set 0x803e1734 blr [[o]+0xe0]: w0 */
    RM_SITE_FIND_FLOAT,            /* scene_param_float_set 0x80ea2d14 */
    RM_SITE_FIND_DEPTH_OFF,        /* depth_shadow_words_set 0x803c8704 */
    RM_SITE_FIND_DEPTH_SCALE,      /* depth_shadow_words_set 0x803c8768 */
    RM_SITE_VIEWS_EXPOSURE,        /* exposure_env_set 0x803e1788 blr [[L]+0x228]: w0 */
    RM_SITE_VIEWS_DEPTH,           /* depth_shadow_words_set 0x803c87a4 */
    RM_SITE_VIEWS_DEPTH_LOOP,      /* depth_shadow_words_set 0x803c87ec */
    RM_SITE_VIEWS_APPLY,           /* scene_rendering_mode_apply 0x80ea2ab0 */
    RM_SITE_VIEWS_APPLY_LOOP,      /* scene_rendering_mode_apply 0x80ea2b0c */
    RM_SITE_CUBE_FAR_PARAM,        /* cube_far_fade_set 0x80ea2de4 bl f_80ea2e30: the float at x0 */
};
struct rm_header { uint32_t version, mode; uint64_t scene; uint32_t regions, calls; };
struct rm_call { uint32_t site, value; };
struct rm_region { uint32_t tag, index; uint64_t addr; uint32_t off, size; };
struct rm_now { uint8_t sky_have[2], cube_have, mode; float cube_far; uint8_t sky_ground[2][0x10]; };


/* EB_WORLD_ENV_IN (model_mirror.c mirror_world_env_*; hr/world_env_port.cpp): struct we_header, then header.records
   records: struct we_record and its bytes, padded to 8. The records of WE_* below are as at scene_env_wm_update
   0x803ce120's entry but for WE_WORLD_AFTER, WE_SETTINGS_* 2 and 3 and WE_SOURCE (scene_env_wm_apply 0x803da7d0's entry
   in the same frame). A chain's record index holds its depth (0 the object, 1 its $parent, ...). */
enum { WE_VERSION = 1, WE_VALUES = 0x82, WE_KINDS = 4, WE_WORLD_SIZE = 0xd38, WE_BASE_SIZE = 0x2ff8 };
enum we_tag {
    WE_WORLD = 1,        /* the WorldEnv W */
    WE_INPUT,            /* x1 */
    WE_OVERRIDE,         /* x2 */
    WE_EVENT,            /* [x1+8] */
    WE_RANDOM,           /* the manager's random source */
    WE_MANAGER_PALETTE,  /* the manager's palette name (+0x3778) */
    WE_WORLD_PARAM,      /* depth: the WorldParam chain */
    WE_GLOBAL_PARAM,     /* depth: the WmGlobalParam chain */
    WE_CURVE,            /* depth * 2 + (0 +0x818, 1 +0x838): a curve's values of the WmGlobalParam chain */
    WE_LENS_PARAM,       /* depth: the manager's [+0x588] lens parameter */
    WE_CLOUD_PARAM,      /* layer * 4 + depth */
    WE_DOF_VIEW,         /* the scene's DofSettings' view 0 */
    WE_ANALYZER,         /* the scene's shading analyzer */
    WE_RENDER_FLAGS,     /* q[scene+0xe20] */
    WE_SETTINGS_RESULT,  /* 0 next, 1 previous at the entry; 2, 3 the same after */
    WE_SETTINGS_PARAM,   /* (those) * 4 + depth */
    WE_WORLD_AFTER,      /* W: check values */
    WE_SOURCE,           /* 0 base, 1 next, 2 previous: struct we_source */
    WE_BASE,             /* the base source (0x2ff8): 0 at the entry, 1 after */
};
struct we_header { uint32_t version, records; uint64_t world; };
struct we_record { uint32_t tag, index, size, pad; };
/* a palette's values: by index and kind (kind 0: every index; kinds 1..3: WE_KIND_FIRST..) */
struct we_source {
    float value[WE_KINDS][WE_VALUES];
    float color[WE_KINDS][WE_VALUES][4];
    float vector[WE_VALUES][3];
    uint8_t flag[WE_KINDS][WE_VALUES];
};

/* EB_ENV_UPDATE_IN (model_mirror.c mirror_env_* / mirror_eu_*; hr/env_port.cpp builds hr::EnvHandover from it), every
   present beside block 6 (the item after the call), for the call of scene_env_procedural_update 0x80494700 at
   scene_env_state 0x8049438c with phase 0 and the main view (b[view+8] == 0): struct eu_header, then header.calls
   struct eu_call, then header.regions regions. A region is struct eu_region and its bytes [base + lo, base + hi) as at
   the call's entry, padded to 8; the object spans [base, base + end) (the bytes outside [lo, hi) are not read: zero on
   the host). Regions are disjoint (the patch merges overlapping spans); a pointer the update follows is relocated to
   the region that contains it. The calls: the engine's results of the virtual and image calls libs declares
   (gsys_Env.h), each (kind, key) once:
   - EU_CALL_CAST_*: a parameter object's cast (vfunc 0) that returned non-null, key the result (the casts return
     their object or null: f_805943e0 returns x0 unchanged or tail-calls the base class's cast), at the instruction
     after each cast call of the update and of its parameter getters (the env statics g_84ca99f0 / g_84ca99e0 /
     g_84ca99b8 and f_831c8a10 / f_831c8970: ENV; g_84c9e838 and f_80839480: STAGE; g_84c9fea0: CASTER);
   - EU_CALL_HASH_SEED: a GameBancParam's vfunc +0x60 (key the object, value x0);
   - EU_CALL_READY: a named flag object's vfunc +0x20 (key the object, value w0);
   - EU_CALL_RELEASE_FILTER: the release queue's filter vfunc +0x20 (key the resource, value w0);
   - EU_CALL_MURMUR: util_hash_murmur64a_cstr 0x80689bf0 (name the string, seed, value the hash).
   The feeds (header, read at the call's return: no other code of the update writes them): the fluid's +0x2860 (0x20,
   fluid_update 0x8048b8a0), the water surface's +0x1c0 (0x10, water_surface_sim_update 0x8048d9a0), the volume fog's
   +0x1160..+0x127f (volume_fog_update 0x80491580), the item's +0x1a0 (0x20, scene_env_height_map_params 0x8048ea60:
   used only when the update calls it). */
enum { EU_VERSION = 1, EU_MAX_REGIONS = 768, EU_MAX_CALLS = 256, EU_NAME_MAX = 64 };
enum eu_tag {                      /* (the object a region was taken for; a diagnostic: the host relocates by address) */
    EU_SCENE = 1, EU_ITEM, EU_LIGHT_ANCHOR, EU_LIGHT_STATE, EU_CASCADES, EU_CASCADE_RECORD, EU_QUALITY, EU_SUN_VIEW,
    EU_FLUID, EU_B78, EU_B78_RECORD, EU_B90, EU_BA0, EU_LOCAL_SHADOW, EU_C00, EU_C10, EU_VIEW_BLOCKS,
    EU_VIEW_BLOCK_LIST, EU_VIEW_BLOCK, EU_VOLUME_FOG, EU_VOLUME_FOG_CONTEXT, EU_WATER_SURFACE, EU_C60, EU_SKY,
    EU_SKY_FOG_SETTINGS, EU_CA8, EU_CA8_RECORD, EU_ENV_PARAM_RESOURCE, EU_ENV_PARAM, EU_WATER_FOG, EU_PARAM_LINK,
    EU_PARAM_GROUP, EU_PARAM_LIST, EU_MODEL_SCENE, EU_VIEW_RECORD, EU_CASTER_RECORD, EU_LIGHT_TRANSFORM, EU_CF8,
    EU_D60_RECORD, EU_D60_POSITION, EU_A58, EU_L1A70, EU_A70_RECORD, EU_B28, EU_CUBE_CULL, EU_VIEW, EU_CAMERAS,
    EU_PLAYER, EU_STAGE_OWNER, EU_STAGE_RESOURCE, EU_STAGE_NAME, EU_STAGE_PARAM, EU_FLAG_TABLE, EU_FLAG_VALUES,
    EU_FLAG_SLOTS, EU_FLAG_OBJECTS, EU_FLAG_OBJECT_SLOTS, EU_FLAG_OBJECT_VALUE, EU_E898, EU_RELEASE_QUEUE,
    EU_RELEASE_FILTER, EU_RELEASE_RING,
};
enum eu_call_kind {
    EU_CALL_CAST_ENV = 1, EU_CALL_CAST_STAGE, EU_CALL_CAST_CASTER, EU_CALL_HASH_SEED, EU_CALL_READY,
    EU_CALL_RELEASE_FILTER, EU_CALL_MURMUR,
};
struct eu_header {
    uint32_t version, regions, calls, pad;
    uint64_t scene, model_scene, view;   /* x0, [x1], [x1+8] */
    /* the globals' values: *[g_84c9e740] (the player), *[g_84c9e8a0] (the stage owner), *[g_84c9e180] (the named
       flag table), *[g_84c9e898], *[g_84ca0448] (the release queue) */
    uint64_t player, stage_owner, flag_table, e898, release_queue;
    uint8_t fluid_2860[0x20], water_1c0[0x10], item_1a0[0x20], volume_fog_1160[0x120];
};
struct eu_call { uint32_t kind, pad; uint64_t key, value, seed; char name[EU_NAME_MAX]; };
struct eu_region { uint64_t base; uint32_t lo, hi, end, tag; };

/* EB_DOF_IN (model_mirror.c mirror_dof_view; hr/dof_port.cpp): the main view's inputs of the depth of field's view update
   0x8034c1b0 at its entry. The bytes are libs' gsys::DofSettings (pointers unused), its view and its DofContext */
struct dof_in {
    float fovy;
    uint32_t stage_type, stage_on, depth_mode;   /* stage_on: bit 0, the stage is on for the view */
    uint8_t settings[0x28], view[0x2e0], context[0x588];
};

/* EB_ENV_CUBE_FRAME_IN (model_mirror.c mirror_env_cube_frame; hr/env_cube_port.cpp env_cube_frame_run rebuilds the
   objects and runs libs agl::env::CubeManager::SetupFrame on them), every present env_cube_frame_setup 0x8035d6a0 runs, at
   its call in scene_view_frame_reset 0x8035ca3c: struct ecf_header, then header.segments segments, each struct
   ecf_segment and its size bytes (as at the call's entry) padded to 8. A segment sits at the address the function reads
   it through (pointers as the game holds them); segments are disjoint. The frame constants are the globals the function
   reads: the device rotation w[[g_84cb4c38]], the depth scale and offset s[g_84d61fcc] / s[g_84e9f6bc], the depth mode
   w[[g_84ca5858]], the views' +0x470 source [g_84ca23c0] (view_camera_set copies its u64) and the face table g_84ea18c0
   (the six faces' rotations, three rows of three). */
enum { ECF_VERSION = 1 };
enum ecf_tag {                     /* (the object a segment was taken for; a diagnostic: the host relocates by address) */
    ECF_MANAGER = 1, ECF_ENTRIES, ECF_UNIT, ECF_UNIT_TEXTURE, ECF_POOL_TARGETS, ECF_TARGET_REF, ECF_TARGET, ECF_SURFACE,
    ECF_REQUEST_NODE, ECF_VIEWS, ECF_VIEW_LAYOUT, ECF_VIEW_MEMBERS, ECF_RECORDS,
};
struct ecf_header {
    uint32_t version, segments;
    uint64_t manager;              /* M (x0) */
    uint32_t rotation;
    float z_scale, z_offset;
    uint32_t depth_mode;
    uint64_t unk470_source, unk470_value;   /* [g_84ca23c0] and the u64 there */
    float face_table[6][9];
};
struct ecf_segment { uint64_t address; uint32_t size, tag; };
#ifdef __cplusplus
static_assert(sizeof(struct ecf_header) == 0x108 && offsetof(struct ecf_header, rotation) == 0x10 &&
              offsetof(struct ecf_header, unk470_source) == 0x20 && offsetof(struct ecf_header, face_table) == 0x30, "ecf_header");
static_assert(sizeof(struct ecf_segment) == 0x10, "ecf_segment");
#else
_Static_assert(sizeof(struct ecf_header) == 0x108 && offsetof(struct ecf_header, rotation) == 0x10 &&
               offsetof(struct ecf_header, unk470_source) == 0x20 && offsetof(struct ecf_header, face_table) == 0x30, "ecf_header");
_Static_assert(sizeof(struct ecf_segment) == 0x10, "ecf_segment");
#endif

/* EB_LOCAL_SHADOW_LISTS_IN (model_mirror.c mirror_lsl_*; hr/local_shadow_port.cpp local_shadow_lists_run rebuilds the
   objects and runs libs gsys::SubmitModelShadowLists per model on them), sent with 0x21700 (at pass_local_shadow's
   entry) for the presents 0x21700 is sent for. cull_cpu_shapes' region F (0x8009fa6c, hooked at 0x8009fa70, past its pass flags test) and
   model_mgr_shadow_lists_submit 0x8051a9a0 (its out-of-line copy) fill the local shadows' lists, several cull jobs at
   once; so the lists are taken at the present's first region F (before its code: the state before any caster of the
   present), and each model at its own region F. Layout: struct lsl_header; per shadow k < 2 with shadow[k] set
   ([S+0xba8], [S+0xcc0] of the scene S = [g_84e5e258+0x1e8]): struct lsl_shadow, M's 0xc70 bytes, the slots
   (0x20 x slot_count), struct lsl_light per slot (address 0: no light), the cull camera [M+0xb00] 0x268 bytes, the pass
   list [M+0xb18] (0x10 x pass_list_count) and the record counts (+0x2c) of its queues and of the casters' queue
   [M+0xb28] (s32 x (pass_list_count + 1)), padded to 8; then header.models x {struct lsl_model, the shape parameters
   [[m+0x78]+0x18] 0x90 bytes, struct lsl_shape x shape_count}; then header.answers x struct lsl_answer (each
   cull_occluder_aabb_test call of the present: the light and w0). */
enum { LSL_VERSION = 1, LSL_MAX_SLOTS = 1024, LSL_MAX_LISTS = 128, LSL_MAX_SHAPES = 256, LSL_MAX_ANSWERS = 256 };
enum lsl_flag {
    LSL_MODELS_DROPPED = 1,        /* a model's record did not fit (the buffer is full) */
    LSL_ANSWERS_DROPPED = 2,       /* more than LSL_MAX_ANSWERS occluder answers */
    LSL_SHADOW_CUT = 4,            /* a shadow's slots or pass list past LSL_MAX_SLOTS / LSL_MAX_LISTS */
};
struct lsl_header {
    uint32_t version, flags;       /* flags: enum lsl_flag */
    long long present;             /* the present of the lists' copy */
    uint64_t scene, shadow[2];     /* S, [S+0xba8], [S+0xcc0] */
    uint64_t sign_source;          /* [S+0xb90]: model_scene_b90_update's object */
    float sign_c, sign_10;         /* its +0xc and +0x10 (the sign value's sources) */
    uint32_t models, answers;
};
struct lsl_shadow {
    uint64_t address;              /* M */
    uint32_t slot_count, pass_list_count;   /* as sent (w[M+0xa88], w[M+0xb10], cut to the limits) */
    uint32_t pool_capacity;        /* w[[M+0xb40]+8] */
    uint32_t pad;
};
struct lsl_light {
    uint64_t address;              /* L = [slot+0x10] (0: none) */
    uint32_t flags;                /* L+0x5f8 */
    float box[6];                  /* L+0x680..+0x697 (the world box) */
    float intensity, distance_fade;   /* L+0x7c0, L+0x7c8 */
    uint32_t pad;
};
struct lsl_model {
    uint64_t model;                /* m */
    uint64_t shape_getter;         /* [[m]+0x1f0] (guest) */
    uint64_t submit;               /* [[m+0x80]]+0x10 (guest; 0 without [m+0x80]) */
    uint16_t pass_flags_any, shape_count;   /* h[[m+0x38]+0x2a], h[m+0x24] (cut to LSL_MAX_SHAPES) */
    uint8_t lod, has_params, out_of_line, pad[5];   /* b[[m+0x40]+0x64]; [[m+0x78]+0x18] set; from 0x8051a9a0 */
};
struct lsl_shape {
    uint64_t item;                 /* [[m+0x158] + 8 id] (model_shape_item_get's) */
    uint64_t owner;                /* [item+8]: the item's model */
    uint16_t id, material_index, flags, pass_flags;   /* [m+0x30][k], h[item+0x1a], h[item+0x1e], h[[[m+0x38]+8] + 0x14 index + 0xe] */
    uint8_t state_class, pad[7];   /* b[[[owner+0x38]+8] + 0x14 index + 0x10] */
};
struct lsl_answer { uint64_t light; uint32_t result, pad; };
#ifdef __cplusplus
static_assert(sizeof(struct lsl_header) == 0x40 && sizeof(struct lsl_shadow) == 0x18 && sizeof(struct lsl_light) == 0x30 &&
              sizeof(struct lsl_model) == 0x28 && sizeof(struct lsl_shape) == 0x20 && sizeof(struct lsl_answer) == 0x10, "lsl");
#else
_Static_assert(sizeof(struct lsl_header) == 0x40 && sizeof(struct lsl_shadow) == 0x18 && sizeof(struct lsl_light) == 0x30 &&
               sizeof(struct lsl_model) == 0x28 && sizeof(struct lsl_shape) == 0x20 && sizeof(struct lsl_answer) == 0x10, "lsl");
#endif
