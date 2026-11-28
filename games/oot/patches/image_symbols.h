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
