/* The game's names for its image (runtime/patch.h; docs/patches.md, "Name the image"): data at fixed addresses
   (IMAGE_DATA), lifted functions (IMAGE_FN) and the vtables of the objects the patches call into (GUEST_VTABLE). The
   lift reads this file (game.toml image_symbols) and defines each name at its address; C and C++ include it. One
   declaration a name, at file scope: no include guard (#pragma once), no #if. */
#pragma once
#include <stdint.h>
#include "patch.h"

/* the object whose +0x1e8 is the scene (docs/graphics/fluid.md, sky.md: [[g_84c9e740]+0x1e8]; 0x84c9e740 is its GOT
   slot): a guest pointer */
IMAGE_DATA(0x84e5e258, uint64_t, g_scene_owner);

/* agl::UniformBlock's vtable +0x28 (the alignment, 0x100), as the blocks' vtables hold it */
IMAGE_FN(0x8002a580, f_ubo_alignment_get);

/* the layer phase's queue items (games/oot/patches/layer_ahead.c): the scheduler runs [[item] + 0x10](item) */
GUEST_VTABLE(JobItem, slot(0x10, none, run));
IMAGE_DATA(0x84c227d0, const JobItemVt, job_item_vtbl_scheduler);   /* job_scheduler_sibling at +0x10 */

/* ---- data */
IMAGE_DATA(0x84ea42a8, uint64_t, g_oot_gamedata);       /* GameData (games/oot/patches/oot_probes.c; its GOT slot 0x84c9e180) */
IMAGE_DATA(0x84eb4840, uint64_t, g_oot_event_mgr);      /* the event manager (oot_probes.c; its GOT slot 0x84c9e090) */
IMAGE_DATA(0x84eb4b20, uint64_t, g_oot_ring_owner);     /* the object whose +0x20 holds the 7 task rings (oot_probes.c; its GOT slot 0x84c9e890) */
IMAGE_DATA(0x84e9cfa8, uint64_t, g_ui_singleton);       /* the UI singleton (option_rows.c, +0x500 the option table; GOT slot 0x84c9e2a8) */
IMAGE_DATA(0x84ea2780, uint64_t, g_render_job_lists);   /* the frame's render-job lists (layer_ahead.c: +0x30 count, +0x38 the lists; GOT slot 0x84ca9cc0) */
IMAGE_DATA(0x84e9f7ac, uint32_t, g_worker_tls_slot);    /* the TLS slot of the engine's worker index (layer_ahead.c) */
IMAGE_DATA(0x84eb0f80, uint64_t, g_84eb0f80);           /* system slot 2's object (mesh_system.c, sysbind_slot; GOT slot 0x84ca0fa8) */
IMAGE_DATA(0x84e9fca8, uint64_t, g_84e9fca8);           /* the texture id manager rt_slots.c reads (desc ids; GOT slot 0x84ca2d60) */
IMAGE_DATA(0x84ea17e8, uint8_t[], g_texture_data_mgr);  /* agl::TextureDataMgr (hooks.c: +0x338 its Replace thread's work pending; GOT slot 0x84ca9bf0) */
IMAGE_DATA(0x83f4848c, const uint32_t[0x5f], g_agl_format_table);   /* the NVN format of each agl format (rt_slots.c) */
IMAGE_DATA(0x83e7fcd8, const uint32_t[3], g_ndsr_kinds);           /* a network's kind by its byte +0x997 >> 4 (ndsr.c) */
IMAGE_DATA(0x83e604ac, const float, g_83e604ac);         /* exposure_light_readback's sun direction: the smallest length */
IMAGE_DATA(0x83e60efc, const float, g_83e60efc);         /* the same: an infinite length's scale */
IMAGE_DATA(0x83dc7779, const char[12], g_str_t_option);   /* "T_Option_00" (option_rows.c) */
IMAGE_DATA(0x83de2306, const char[10], g_str_t_text);     /* "T_Text_00" */
IMAGE_DATA(0x83e3e351, const char[13], g_str_t_caption);  /* "T_Caption_00" */
IMAGE_DATA(0x83cd2497, const char[18], g_str_armor_adult_goron);   /* "Armor_Adult_Goron" (determinism.c) */
IMAGE_DATA(0x81222cd0, const uint32_t[], g_sys_nn_main_code);       /* nnMain's code: the address __nnmusl_init_dso checks (hooks.c) */

/* ---- vtables compared by address (the objects' vt) */
IMAGE_DATA(0x84b45e18, const uint64_t[], g_player_actor_vtbl);   /* the player actor's (oot_probes.c) */
IMAGE_DATA(0x84b6c460, const uint64_t[], g_life_actor_vtbl);     /* Link's life actor's (oot_probes.c) */
IMAGE_DATA(0x84c0d098, const uint64_t[], g_84c0d098);            /* the UI screens kept whole (oot_probes.c hud_squeezed) */
IMAGE_DATA(0x84c04fb0, const uint64_t[], g_84c04fb0);
IMAGE_DATA(0x84c061c8, const uint64_t[], g_84c061c8);
IMAGE_DATA(0x84c07b30, const uint64_t[], g_84c07b30);

/* ---- functions compared as code pointers */
IMAGE_FN(0x80365940, f_ssb_alignment_get);          /* agl::ShaderStorageBlock's vtable +0x28 */
IMAGE_FN(0x834bc140, f_ssb_invalidate_none);        /* the blocks' vtable +0x40, empty */
IMAGE_FN(0x801e9390, f_shape_item_submesh_count);   /* diag_trace.c: a vtable +0x30 (GOT slot 0x84cb5d60) */
IMAGE_FN(0x83607670, f_shape_item_part_box_get);    /* diag_trace.c: vtable 0x84c29760's +0x38 */

/* ---- model_mirror.c's capture of draw_shape 0x8008f8e0 (hr/port/render/draw_shape.h): the item drawer, the delegate
   classes it tells apart, and the globals its two gates read (renderer agent's block) */
IMAGE_FN(0x8008f8e0, f_draw_shape);                     /* the item drawer [[SI]+0x58] of delegate-drawn shapes */
IMAGE_FN(0x82c015e0, f_draw_delegate_invoke_gated);      /* a delegate class's invoke draw_shape compares with */
IMAGE_FN(0x83ac90d0, f_draw_delegate_gate_slot30);       /* a member function draw_shape gates (its +0x30 slot drawn) */
IMAGE_FN(0x82c01120, f_draw_delegate_gate_slot58);       /* a member function draw_shape gates (its +0x58 slot drawn) */
IMAGE_FN(0x80435bc0, f_draw_deformable_model);            /* the Ground stage drawer: the +0x30 slot of the gated class (vtable 0x84bfbd20) */
IMAGE_FN(0x82c03980, f_foliage_gather_gate);              /* the foliage gather class's +0x20 slot (vtable 0x84b424b0) */
IMAGE_FN(0x82c039c0, f_mesh_drawer_gather_a);             /* its +0x58 slot: the mesh-task drawer */
IMAGE_DATA(0x84e9fcb8, const uint64_t, g_84e9fcb8);       /* the tiled cache object mesh_drawer_gather_a reads ([g_84ca3178]) */
IMAGE_DATA(0x84cd9190, const uint64_t, g_84cd9190);     /* the member delegate's invoke (a code pointer) */
IMAGE_DATA(0x84ca3020, const uint64_t, g_84ca3020);     /* the default of the gated class's +0x20 slot (a code pointer) */
IMAGE_DATA(0x84eb0cf8, const uint64_t, g_84eb0cf8);     /* the object f_83ac90d0's gate reads (+0x68, +0xaa8, +0x200) */
IMAGE_DATA(0x84e42540, const uint64_t, g_84e42540);     /* the object f_82c01120's gate reads (+0x141, +0x2b0, +0xf0) */

/* ---- model_mirror.c's reads of the game's globals (the GOT slot each was read through, when it was, in brackets) */
IMAGE_DATA(0x84ea1cf0, uint64_t, g_84ea1cf0);     /* the layer table camera_layer_bind reads (+0x20 count, +0x28 layers) */
IMAGE_DATA(0x84eb50a8, uint64_t, g_84eb50a8);     /* the object whose [+0x58] entry 0 is the Main scene [0x84c9e880] */
IMAGE_DATA(0x84ea1bc8, uint64_t, g_84ea1bc8);     /* the water primitive's view object [0x84ca9c38] */
IMAGE_DATA(0x84ea1b98, uint64_t, g_84ea1b98);     /* the water primitive's object X [0x84ca9c30] */
IMAGE_DATA(0x84ea2cc8, uint64_t, g_84ea2cc8);     /* the occlusion query pool (cull_query_block_alloc) */
IMAGE_DATA(0x84e41668, uint64_t, g_84e41668);     /* the gsys object (vfx_gsys_blend_override's +0xef18..) */
IMAGE_DATA(0x84ea1ba8, uint64_t, g_84ea1ba8);     /* [0x84ca2d50] */
IMAGE_DATA(0x84ea2ea8, uint64_t, g_84ea2ea8);     /* the vfx manager (vfx_manager_init) */
IMAGE_DATA(0x84eb3030, uint64_t, g_84eb3030);     /* the draw-method defaults */
IMAGE_DATA(0x84eb7dd8, uint64_t, g_84eb7dd8);     /* [0x84ca2e00]: +0x20 the foliage word */
IMAGE_DATA(0x84e8c7a8, uint64_t, g_84e8c7a8);     /* the world manager's parameter set (WmParamSet) */
IMAGE_DATA(0x84e9eab0, uint64_t, g_84e9eab0);     /* the env holder whose +0x578 is the wind object [0x84c9e898] */
IMAGE_DATA(0x84eb19d0, uint64_t, g_84eb19d0);     /* the stage parameter owner (+0x38 its GameBancParam resource) [0x84c9e8a0] */
IMAGE_DATA(0x84e9f7c8, uint64_t, g_84e9f7c8);     /* the resource release queue [0x84ca0448] */
IMAGE_DATA(0x84e97e68, uint64_t, g_84e97e68);     /* the terrain object (+0x1e8 cascades disabled, +0x1b0 the alternate meshes) [0x84ca7c50] */
IMAGE_DATA(0x84e41c70, uint64_t, g_84e41c70);     /* the ModelUnit cast's static [0x84ca3050] */
IMAGE_DATA(0x84e41c78, uint8_t, g_84e41c78);      /* its guard [0x84ca3058] */
IMAGE_DATA(0x84e9f6b8, uint32_t, g_84e9f6b8);     /* the viewport mode (pass_viewport_block_init) [0x84cb4c38] */
IMAGE_DATA(0x84e9f6c0, uint32_t, g_84e9f6c0);     /* [0x84ca5858] */
IMAGE_DATA(0x84d61f80, uint8_t, g_84d61f80);      /* [0x84ca7c40] */
IMAGE_DATA(0x84d61f81, uint8_t, g_84d61f81);      /* [0x84ca7c48] */
IMAGE_DATA(0x84d61f82, uint8_t, g_84d61f82);      /* [0x84ca7c38] */
IMAGE_DATA(0x84eb1950, uint8_t[], g_84eb1950);    /* the bake object (+0x110 the resource list, +0x120 the bake words' member) [0x84ca75f0] */
IMAGE_DATA(0x84ea1c80, uint8_t[], g_84ea1c80);    /* the default camera (layer_camera_get) */
IMAGE_DATA(0x84d65840, uint8_t[0x40], g_84d65840);
IMAGE_DATA(0x84d611dc, uint8_t[], g_84d611dc);    /* the foliage's bands */
IMAGE_DATA(0x84ea1888, uint8_t[], g_84ea1888);    /* +0x78 the tera select's uniform buffer [0x84cb4fd0] */
IMAGE_DATA(0x84eb0920, uint8_t[], g_84eb0920);    /* the tera select's default entry [0x84cac5c8] */
IMAGE_DATA(0x83f0e464, const uint8_t[], g_83f0e464);    /* [0x84ca23c0] (its address handed over) */
IMAGE_DATA(0x83f1ba58, const uint8_t[0x40], g_83f1ba58);   /* [0x84ca7930] */
IMAGE_DATA(0x83f28e30, const uint8_t[0x10], g_83f28e30);   /* [0x84caa408] */
IMAGE_DATA(0x83f0ffb0, const uint8_t[0x10], g_83f0ffb0);   /* [0x84ca3490] */
IMAGE_DATA(0x83e400e0, const uint8_t[0x100], g_83e400e0);
IMAGE_DATA(0x83f47b44, const uint8_t[], g_83f47b44);    /* a 0x15-byte record a format (+0xa read) */
IMAGE_FN(0x831e5d50, f_draw_bias_per_shape);             /* the same, taken at 0x80256610 */
IMAGE_FN(0x83613d40, f_debug_shape_draw);                /* the same, taken at 0x8027e50c */
IMAGE_FN(0x806ae3a0, f_static_shadow_bias);              /* a pass key's delegate, taken at 0x80664000 */
IMAGE_FN(0x80513400, f_model_unit_material_param_set);  /* ModelUnit's vtable +0x128 */
IMAGE_FN(0x83444850, f_wind_entry_get);                 /* the wind object's default vtable +0x148 [0x84cad020] */
IMAGE_FN(0x809022f0, f_tera_grid_cells_x);              /* the grid mesh's default vtable +0x60 [0x84cd9120] */
