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

/* ---- data */
IMAGE_DATA(0x84ea42a8, uint64_t, g_oot_gamedata);       /* GameData (games/oot/patches/oot_probes.c; its GOT slot 0x84c9e180) */
IMAGE_DATA(0x84eb4840, uint64_t, g_oot_event_mgr);      /* the event manager (oot_probes.c; its GOT slot 0x84c9e090) */
IMAGE_DATA(0x84eb4b20, uint64_t, g_oot_ring_owner);     /* the object whose +0x20 holds the 7 task rings (oot_probes.c; its GOT slot 0x84c9e890) */
IMAGE_DATA(0x84e9cfa8, uint64_t, g_ui_singleton);       /* the UI singleton (option_rows.c, +0x500 the option table; GOT slot 0x84c9e2a8) */
IMAGE_DATA(0x84ea2780, uint64_t, g_render_job_lists);   /* the frame's render-job lists (diag_trace.c: +0x30 count, +0x38 the lists; GOT slot 0x84ca9cc0) */
IMAGE_DATA(0x84e9f7ac, uint32_t, g_worker_tls_slot);    /* the TLS slot of the engine's worker index (frame_spine.c) */
IMAGE_DATA(0x84eb0f80, uint64_t, g_84eb0f80);           /* system slot 2's object (mesh_system.c, sysbind_slot; GOT slot 0x84ca0fa8) */
IMAGE_DATA(0x84e9fca8, uint64_t, g_84e9fca8);           /* the texture id manager rt_slots.c reads (desc ids; GOT slot 0x84ca2d60) */
IMAGE_DATA(0x84ea17e8, uint8_t[], g_texture_data_mgr);  /* agl::TextureDataMgr (hooks.c: +0x338 its Replace thread's work pending; GOT slot 0x84ca9bf0) */
IMAGE_DATA(0x83f4848c, const uint32_t[0x5f], g_agl_format_table);   /* the NVN format of each agl format (rt_slots.c) */
IMAGE_DATA(0x83e7fcd8, const uint32_t[3], g_ndsr_kinds);           /* a network's kind by its byte +0x997 >> 4 (ndsr.c) */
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

/* ---- the game's globals */
IMAGE_DATA(0x84ea2cc8, uint64_t, g_84ea2cc8);     /* the occlusion query pool (cull_query_block_alloc) */
IMAGE_DATA(0x84eb3030, uint64_t, g_84eb3030);     /* the draw-method defaults */
IMAGE_FN(0x831e5d50, f_draw_bias_per_shape);             /* the same, taken at 0x80256610 */
IMAGE_FN(0x83613d40, f_debug_shape_draw);                /* the same, taken at 0x8027e50c */
IMAGE_FN(0x80664580, f_vfx_gsys_bind);                   /* the effects' bind function, compared with at 0x8027ca90 */
IMAGE_FN(0x806ae3a0, f_static_shadow_bias);              /* a pass key's delegate, taken at 0x80664000 */
IMAGE_FN(0x802910a0, f_pass_vegetation_compute);   /* members of the scene, registered with the pipeline's lists by gfx_module_init_register */
IMAGE_FN(0x802771e0, f_pass_water_depth_copy);
IMAGE_FN(0x806602e0, f_pass_scene_pipeline_entry);
IMAGE_FN(0x802740c0, f_pass_vrs_bilateral);
IMAGE_FN(0x80697370, f_pass_copy_color_buffer);
/* what libs compares function objects and virtual functions with (engine_Calls.h Addresses) */
IMAGE_FN(0x80668820, f_sun_shadow_cascade_job_call);
IMAGE_FN(0x831f4480, f_observer_nothing);
IMAGE_FN(0x836d30a0, f_vfx_nothing_a);
IMAGE_FN(0x80eba8e0, f_vfx_nothing_b);
IMAGE_FN(0x835c3bb0, f_not_bound_a);
IMAGE_FN(0x83604070, f_not_bound_b);
IMAGE_FN(0x835c3be0, f_not_bound_c);
IMAGE_FN(0x8008b3d0, f_stub_shape_count);
IMAGE_FN(0x802a3660, f_stub_blend_draw);
IMAGE_FN(0x831f1f00, f_stub_nothing_a);
IMAGE_FN(0x82c230e0, f_stub_nothing_b);
IMAGE_FN(0x83acbd40, f_stub_nothing_c);
IMAGE_FN(0x83acbdb0, f_stub_nothing_d);

/* ---- functions that the module calls (hrhost/game_*.cpp) */
GAME_FN(0x815020a0, none, f_smaa_graphics, x0, x1, x2);
GAME_FN(0x81502210, none, f_ndsr_network_run_kind1, x0, x1, x2);
GAME_FN(0x815022c0, none, f_ndsr_network_run_kind2, x0, x1, x2);
GAME_FN(0x83621ef0, none, f_smaa_draw, x0, x1, w2, x3, x4, x5);
GAME_FN(0x8356dd10, x0, f_lens_flare_parameters, x0);
GAME_FN(0x802b9490, none, f_sky_model_draw, x0, x1, x2, x3, w4);
GAME_FN(0x80291850, none, f_sky_bake_on_demand_gate, x0, x1, w2);
GAME_FN(0x831fa8f0, none, f_volume_fog_draw, x0, x1, x2, w3);
GAME_FN(0x80ea3470, none, f_ndsr_stage_settings, x0);
GAME_FN(0x80697e10, none, f_color_copy_first_draw, x0, x1, x2);
GAME_FN(0x80698290, none, f_color_copy_layers_draw, x0, x1, x2);
GAME_FN(0x80697ce0, none, f_color_copy_last_draw, x0, x1, x2);
GAME_FN(0x831fb660, none, f_color_copy_textures_draw, x0, x1, w2, x3);
GAME_FN(0x831e4fe0, none, f_color_copy_result_draw, x0, x1, w2, x3);
GAME_FN(0x80697fd0, none, f_color_copy_middle_draw, x0, x1, w2, x3);
GAME_FN(0x80697170, none, f_color_copy_texture_part_draw, x0, x1, w2, x3);
GAME_FN(0x831f7f00, none, f_color_copy_optional_draw, x0, x1, w2, x3);
GAME_FN(0x80696dd0, none, f_color_copy_end_draw, x0, x1, w2, x3);
GAME_FN(0x806986e0, none, f_color_copy_draw, x0, x1, w2, x3, x4);
GAME_FN(0x80696910, none, f_color_copy_second_draw, x0, x1, w2, x3, x4, x5);
GAME_FN(0x80290cc0, none, f_prepare_requests, x0, x1);
GAME_FN(0x80291950, none, f_pass_end_view_images, x0, x1, w2, x3, x4, x5);
GAME_FN(0x80291c60, none, f_noise_gen_holder_render, x0, x1);
GAME_FN(0x80653910, none, f_noise_gradient_render, x0, x1);
GAME_FN(0x8048d2f0, none, f_map_frame_hook, x0, x1);
GAME_FN(0x835bc620, none, f_probe_objects_draw, x0, x1, w2, w3);
GAME_FN(0x801b1a30, x0, f_bake_light_lists, x0);
GAME_FN(0x834c2630, none, f_volume_mask_camera_set, s0, s1, x0, w1, x2, x3);
GAME_FN(0x834c1e80, none, f_volume_mask_models_draw, x0, x1, w2);
GAME_FN(0x834c47d0, none, f_volume_mask_draw, x0, x1, w2, x3);
GAME_FN(0x83af0640, x0, f_actor_model_list, x0);
GAME_FN(0x807e5bb0, none, f_model_list_point_calc, x0, x1);
GAME_FN(0x80939bd0, none, f_texture_copy_levels, x0, x1, x2);
GAME_FN(0x836cd3e0, none, f_snapshot_request_repeat, x0);
GAME_FN(0x836ccd80, none, f_snapshot_request_move, x0, x1);
GAME_FN(0x83613830, w0, f_vfx_view_has_method, x0, w1);
