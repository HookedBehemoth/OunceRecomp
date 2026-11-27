/* The engine blocks' ids: one registry, shared by the patch (games/oot/patches/model_mirror.c sends through it: an id
   no entry holds is dropped and named) and the host (hrhost/mirror_draw.cpp names every received id that no entry
   holds, and takes a block only by its registered id). Each hand-over owns [id, id + span). C and C++. */
#pragma once

#include <stddef.h>
#include <stdint.h>

enum {
    EB_WATER_PRIMITIVE = 0x21900,   /* | shape (0 the surface, 0xb, 0xd): water_primitive_handover */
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
    EB_TERA_NORMALMAP = 0x22300,    /* mirror_tera_normalmap: tera_normalmap_draw's inputs and block values (a check value) */
    EB_TERA_STAGES = 0x22200,       /* | stage slot: every stage of the present (0x21200's layout; tg_slot) */
    EB_TERA_MASKS = 0x22400,        /* | stage slot << 8 | camera << 4 | tera view: every stage's masks (0x21000's layout) */
    EB_TERA_MASK_INS = 0x22800,     /* | stage slot << 8 | camera << 4 | tera view: every stage's mask inputs (EB_TERA_MASK_IN's) */
    EB_TERA_CUBE_MASK_INS = 0x22c00, /* | stage slot << 4 | tera view: pass 7's (the env cube face's) mask inputs (EB_TERA_MASK_IN's) */
    EB_TERA_BINDS = 0x22e00,        /* | pass: the Ground drawer's texture slot inputs per shape (mirror_tera_binds) */
    EB_TERA_CUBE_MASKS = 0x22d00,   /* | stage slot << 4 | tera view: pass 7's mask (0x21000's layout; its camera and drawer view in it) */
    EB_TERA_MASK_IN = 0x21c00,      /* | camera << 4 | tera view: mirror_tera_mask_inputs */
    EB_TERA_SELECT_IN = 0x21d00,    /* | stage slot: mirror_tera_select_entry */
};
static const struct eb_entry { uint32_t id, span; const char *name; } s_eb[] = {  /* (sorted by nothing; eb_find) */
    {3, 1, "c3: the main view's gsys_context copy"},
    {6, 1, "c6: the main view's environment item [scene+0x990]"},
    {0x818, 1, "O = [V+0x818] and its depth cells"},
    {0x819, 1, "the guest address of 0x818's O (u64), the same present"},
    {0x20000, 0x100, "the water-volume list | view"},
    {0x20100, 1, "the screen-space shadow's settings ([scene+0xc08]+0x318)"},
    {0x20200, 0x100, "the cascade skip words | view"},
    {0x20300, 0x100, "the cascade cameras | k"},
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
    {EB_WATER_PRIMITIVE, 0x10, "the water primitives | shape"},
    {EB_VIEW_C3, 0x100, "the other views' c3 | b[E+8]"},
    {EB_GRID_M23, 0x100, "the m23 staging grid at depth_grid_camera_write, tied to the occluder build | view"},
    {EB_FOLIAGE_CTX_IN, 0x10, "vegetation_ctx_update's inputs at its entry and its wind calls | view"},
    {EB_VIEW_SLOT_C3, 0x40, "the view slots' own context copies | k (the cascade cameras 5..7 among them)"},
    {EB_TERA_MASK_IN, 0x100, "tera_view_mask_build's inputs | camera << 4 | tera view"},
    {EB_TERA_SELECT_IN, 0x10, "tera_ground_select's inputs | stage slot"},
    {EB_FOLIAGE_STATE, 1, "the foliage placement's state (mode word, occlusion depth data, fluid velocity texture)"},
    {EB_FOLIAGE_DISPATCH, 1, "the foliage dispatches' state at cull_pass_calls_a"},
    {EB_WATER_LIST_IN, 1, "water_volume_view_list_build's inputs and check values (view 0)"},
    {EB_MODEL_SETUP_IN, 1, "the model setup ports' inputs per live unit"},
    {EB_MODEL_CASCADE_SETUP, 1, "the cascade setup inputs per unit, at the setup"},
    {EB_MODEL_CASCADE_NOW, 1, "the cascade setup inputs per unit, re-read at the compared present"},
    {EB_GRID_DEPTH_OUT, 0x100, "O after cull_grid_occluder | view"},
    {EB_GRID_DEPTH_IN, 0x100, "cull_grid_occluder's inputs (the GridDepthBuffer, the occluder's state) | view"},
    {EB_GUEST_OBJECTS, 1, "the guest objects the ports read, at the compared present"},
    {EB_TERA_STAGES, 0x10, "the terrain stages | stage slot"},
    {EB_TERA_NORMALMAP, 1, "tera_normalmap_draw's inputs and its six uniform blocks' values"},
    {EB_TERA_MASKS, 0x400, "the terrain record masks | stage slot << 8 | camera << 4 | tera view"},
    {EB_TERA_CUBE_MASK_INS, 0x40, "pass 7's mask inputs | stage slot << 4 | tera view"},
    {EB_TERA_BINDS, 0x10, "the Ground drawer's texture slot inputs | pass"},
    {EB_TERA_CUBE_MASKS, 0x40, "pass 7's mask | stage slot << 4 | tera view"},
    {EB_TERA_MASK_INS, 0x400, "tera_view_mask_build's inputs | stage slot << 8 | camera << 4 | tera view"},
    {0x40000000u, 0x01000000u, "the render job records | pass << 16 | view << 8 | w21"},
};
/* (the entry holding id, or null) */
static inline const struct eb_entry *eb_find(uint32_t id) {
    for (size_t i = 0; i < sizeof s_eb / sizeof *s_eb; i++)
        if (id - s_eb[i].id < s_eb[i].span) return &s_eb[i];
    return NULL;
}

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
