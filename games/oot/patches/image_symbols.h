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
IMAGE_DATA(0x84e9eab0, uint64_t, g_oot_world);          /* the world manager: +0x510 its clock (oot_scenario.c; its GOT slot 0x84c9e898) */
IMAGE_DATA(0x84e98e28, uint64_t, g_oot_player_status);  /* the pouch and PlayerStatus manager (oot_scenario.c; its GOT slot 0x84c9e0d0) */
IMAGE_DATA(0x84ea2ea8, uint64_t, g_oot_vfx_mgr);        /* gsys's vfx manager: +0x1030 the vfx system (oot_scenario.c; its GOT slot 0x84ca2bc8) */
IMAGE_DATA(0x84c54f10, const uint64_t[], g_cct_vtbl);         /* a character controller's: +0xe8 phys_cct_change_position (oot_scenario.c) */
IMAGE_DATA(0x84994b20, const uint64_t[], g_event_link_vtbl);  /* an event request's actor link's, as SeqOneShotRequestEvent resets it (oot_scenario.c) */
IMAGE_DATA(0x84eb4b20, uint64_t, g_oot_ring_owner);     /* the object whose +0x20 holds the 7 task rings (oot_probes.c; its GOT slot 0x84c9e890) */
IMAGE_DATA(0x84e9cfa8, uint64_t, g_ui_singleton);       /* the UI singleton (option_rows.c, +0x500 the option table; GOT slot 0x84c9e2a8) */
IMAGE_DATA(0x84ea2780, uint64_t, g_render_job_lists);   /* the frame's render-job lists (diag_trace.c: +0x30 count, +0x38 the lists; GOT slot 0x84ca9cc0) */
IMAGE_DATA(0x84e9f7ac, uint32_t, g_worker_tls_slot);    /* the TLS slot of the engine's worker index (frame_spine.c) */
IMAGE_DATA(0x84ea17e8, uint8_t[], g_texture_data_mgr);  /* the agl::TextureDataMgr* (hooks.c: its +0x338 its Replace thread's work pending; GOT slot 0x84ca9bf0) */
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
IMAGE_FN(0x8025d0a0, f_cascade_camera_update);
IMAGE_FN(0x835c3bb0, f_not_bound_a);
IMAGE_FN(0x83604070, f_not_bound_b);
IMAGE_FN(0x835c3be0, f_not_bound_c);
IMAGE_FN(0x8008b3d0, f_stub_shape_count);
IMAGE_FN(0x802a3660, f_stub_blend_draw);
IMAGE_FN(0x831f1f00, f_stub_nothing_a);
IMAGE_FN(0x82c230e0, f_stub_nothing_b);
IMAGE_FN(0x83acbd40, f_stub_nothing_c);
IMAGE_FN(0x83acbdb0, f_stub_nothing_d);
IMAGE_FN(0x812c3d60, f_gfx_shader_binary_pool_init);
IMAGE_FN(0x812c42c0, f_gfx_shader_initialize);
IMAGE_FN(0x812c4f00, f_gfx_shader_finalize);
GAME_FN(0x80798920, none, f_gfx_texture_initialize, x0, x1, x2, x3, x4, w5);   /* (also agl_TextureData.cpp) */
IMAGE_FN(0x807988f0, f_texview_info_default);
GAME_FN(0x80798a20, none, f_gfx_texture_view_initialize, x0, x1, x2);   /* (also agl_TextureData.cpp) */
IMAGE_FN(0x8079c480, f_texdata_finalize_texture);
IMAGE_FN(0x8079c470, f_texdata_finalize_view);
IMAGE_FN(0x802dc200, f_event_copy_link);           /* game::ProcLink::CopyFrom */
IMAGE_FN(0x8022e220, f_event_acquire_link);        /* game::ProcLink::Acquire */
IMAGE_FN(0x8022b6f0, f_event_release_link);        /* game::ProcLink::Release */
IMAGE_FN(0x80f96870, f_vfx_blur_animation_name);   /* gsys' blur module */
/* gsys' EmissionSettings module: DisableIndoors' up-ray (a frame heap on the stack, the query's context, the cast, the
   context's end) and the XLink event at a ground contact (the proc's use: frame_spine.c) */
IMAGE_FN(0x803bc780, f_frame_heap_create);
IMAGE_FN(0x803bd550, f_shape_query_context_init);
IMAGE_FN(0x805efbc0, f_vfx_emission_ray_cast);
IMAGE_FN(0x803bd8d0, f_shape_query_context_end);
IMAGE_FN(0x8045fd50, f_xlink_emit_event);
/* gsys' model renderer (custom renderer 4): the model's resource, a model of the scene's pool made and given back */
IMAGE_FN(0x83b50540, f_res_effect_model_request);
IMAGE_FN(0x836d4de0, f_model_effect_model_create);
IMAGE_FN(0x836d50b0, f_model_effect_model_release);
IMAGE_FN(0x828a6360, f_math_matrix34_slerp);       /* gsys' blur module */

/* ---- functions that the module calls (hrhost/game_*.cpp) */
GAME_FN(0x815020a0, none, f_smaa_graphics, x0, x1, x2);
GAME_FN(0x81502210, none, f_ndsr_network_run_kind1, x0, x1, x2);
GAME_FN(0x815022c0, none, f_ndsr_network_run_kind2, x0, x1, x2);
GAME_FN(0x80271a60, none, f_ndsr_network_run_kind3, x0, x1, x2);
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
GAME_FN(0x835bc620, none, f_probe_objects_draw, x0, x1, w2, w3);
GAME_FN(0x801b1a30, x0, f_bake_light_lists, x0);
GAME_FN(0x834c2630, none, f_volume_mask_camera_set, s0, s1, x0, w1, x2, x3);
GAME_FN(0x834c1e80, none, f_volume_mask_models_draw, x0, x1, w2);
GAME_FN(0x834c47d0, none, f_volume_mask_draw, x0, x1, w2, x3);
GAME_FN(0x83af0640, x0, f_actor_model_list, x0);
GAME_FN(0x807e5bb0, none, f_model_list_point_calc, x0, x1);
GAME_FN(0x836cd3e0, none, f_snapshot_request_repeat, x0);
GAME_FN(0x836ccd80, none, f_snapshot_request_move, x0, x1);
GAME_FN(0x83613830, w0, f_vfx_view_has_method, x0, w1);
GAME_FN(0x835397a0, none, f_layer_list_submit, x0, w1, w2, w3);
GAME_FN(0x834bb8a0, none, f_draw_holder_wait, x0);
GAME_FN(0x834bb6b0, none, f_draw_holder_finish, x0);
GAME_FN(0x83563500, none, f_layer_display_restart, x0);
GAME_FN(0x835632e0, none, f_layer_display_draw, x0, x1);
GAME_FN(0x802abb40, none, f_layer_display_lists_end, x0);
GAME_FN(0x83562810, none, f_layer_debug_draw, x0, x1);
GAME_FN(0x835a2090, none, f_layer_dither_draw, x0, x1, w2, x3, x4);
GAME_FN(0x835a00b0, none, f_layer_capture_draw, x0, x1, x2, x3);
GAME_FN(0x8093aea0, none, f_layer_capture_begin, x0, x1, x2);
GAME_FN(0x8354c700, none, f_output_object_draw, x0, x1, w2, x3);
GAME_FN(0x83539e90, none, f_blit_overlay, x0, x1, x2);
GAME_FN(0x8353a610, none, f_program_shaders_select, x0);
GAME_FN(0x8093dc50, none, f_gpu_memory_release, x0);
GAME_FN(0x80c49380, none, f_dta_pool_record_create, x0, w1, w2, w3, w4, x5, w6, x7);
GAME_FN(0x83558ab0, none, f_dta_check_leaks, x0);
GAME_FN(0x8006e970, none, f_profiler_begin, x0, x1, w2);
GAME_FN(0x8351dda0, none, f_shadow_reduced_allocate, x0, x1, x2, w3);
GAME_FN(0x8351dd30, none, f_shadow_reduced_release, x0);
GAME_FN(0x835a5a20, none, f_object3100_view_end, x0, w1);
GAME_FN(0x8360c0a0, none, f_reflection_view_end, x0, w1);
GAME_FN(0x834c2000, none, f_view_item_object90_end, x0, w1);
GAME_FN(0x802731c0, none, f_view_targets_free, x0, w1, w2);
GAME_FN(0x80273120, none, f_view_targets_free_at_effects, x0, x1);
GAME_FN(0x83579320, none, f_view_helper_object78_draw, x0, x1, w2, x3, x4);
GAME_FN(0x836143e0, none, f_debug_values_make, x0, x1, x2);
GAME_FN(0x835725b0, none, f_debug_object_draw_a, x0, x1, w2, x3);
GAME_FN(0x80273630, none, f_post60_view_end, x0, w1, w2);
GAME_FN(0x8351d360, none, f_reduced_depth_draw, x0, x1, w2, w3);
GAME_FN(0x80a252c0, none, f_frame_filter_draw, x0, x1, w2, x3);
GAME_FN(0x8006ff50, none, f_view_turn_copy, x0, x1, w2, x3, x4);
GAME_FN(0x800700a0, none, f_debug_view_write, x0, x1, x2);
GAME_FN(0x806dc370, none, f_debug_view_flip, x0, x1);
GAME_FN(0x80084de0, none, f_render_job_record, x0, x1, x2, x3, x4, x5, x6);
GAME_FN(0x836273f0, none, f_render_job_report, x0, x1);
GAME_FN(0x834bd0e0, none, f_grid_occluder_draw, x0, x1, x2, x3);
GAME_FN(0x836189c0, none, f_pass_view_items, x0, x1, x2, x3, x4);
GAME_FN(0x83618cb0, none, f_pass_view_items_light, x0, x1, w2, x3, x4, x5);
GAME_FN(0x8360daf0, w0, f_pass_deferred_shading_begin, x0, x1, x2);
GAME_FN(0x8360dbe0, none, f_pass_deferred_shading_end, x0, x1, x2);
GAME_FN(0x836d39c0, none, f_vfx_compute_after, x0, x1, x2, x3, w4);
GAME_FN(0x80664210, none, f_gsys_vfx_compute, x0, x1, x2, x3, w4);
GAME_FN(0x8067d890, none, f_pass_occlusion_grid_gather, x0, x1);
GAME_FN(0x835b4280, none, f_gbuffer_depth_resolve, x0, x1, w2, w3);
GAME_FN(0x8067c9a0, none, f_linear_depth_steps, x0, x1, w2, x3);
GAME_FN(0x8360d6e0, w0, f_pass_pre_deferred_begin, x0, x1, x2, x3);
GAME_FN(0x8360d7b0, none, f_pass_pre_deferred_bind, x0, x1, x2, x3);
GAME_FN(0x836c3670, none, f_shading_set_bind, x0, x1, w2);
GAME_FN(0x836c36f0, none, f_shading_set_bind_cleared, x0, x1, w2);
GAME_FN(0x8360d820, none, f_pass_before_xlu, x0, x1, x2);
GAME_FN(0x835666b0, none, f_shadow_cascade_debug_draw, x0, x1, x2, x3, x4);
GAME_FN(0x835698a0, none, f_shadow_target_debug_draw, x0, x1, w2, x3, x4, x5);
GAME_FN(0x8086e790, none, f_pass_cubemap_filter_caller, x0, x1);
GAME_FN(0x808a9970, none, f_env_cube_entry_release, x0, w1);
GAME_FN(0x82e3e830, none, f_light_actor_restart, x0);
GAME_FN(0x831e9600, none, f_vfx_light_pools_report, x0);
GAME_FN(0x811417c0, none, f_fluid_area_calc, x0);
GAME_FN(0x80e0ed90, none, f_fluid_area_unregister, x0);
GAME_FN(0x80c4f3f0, none, f_local_shadow_memory_remake, x0, x1, x2, w3);
GAME_FN(0x831e6360, none, f_local_shadow_handle_write, x0);

/* ---- engine slots and objects (libs/include/engine/engine_CallList.h) ---- */
IMAGE_ALIAS(0x84eb7dd8, gsys::s_pFoliageLodSwitch);
IMAGE_ALIAS(0x84e9eab0, gsys::s_pFoliageWindManager);
IMAGE_ALIAS(0x84e8c7a8, gsys::s_pFoliageEnvValues);
IMAGE_DATA(0x84eb19e0, void *, hr_pCameraManager);
IMAGE_ALIAS(0x84eb19e0, gsys::s_pCameraManager);
IMAGE_ALIAS(0x84e41658, engine::pHeightMapParamType);
IMAGE_ALIAS(0x84e5e1b0, engine::pWaterSurfaceParamType);
IMAGE_ALIAS(0x84994a68, engine::pParamTypeVtable);
IMAGE_DATA(0x84e9f788, void *, hr_pRandom);
IMAGE_DATA(0x84e41668, void *, hr_pVfxGsys);
IMAGE_ALIAS(0x84e41668, gsys::s_pVfxGsys);
IMAGE_ALIAS(0x84e41668, gsys::s_pWaterHeightSource);
IMAGE_DATA(0x84e9f6c8, void *, hr_pGraphicsDevice);
IMAGE_DATA(0x84e9fca8, void *, hr_pRenderManager);
IMAGE_ALIAS(0x84e9fca8, gsys::s_pTextureViewManager);
IMAGE_DATA(0x84e9fcb8, void *, hr_pRecordOptions);
IMAGE_DATA(0x84cb5688, void *, hr_pMemoryCallback);
IMAGE_DATA(0x85ff20a8, uint8_t[], hr_pInlineCommands);
IMAGE_ALIAS(0x84c1aa38, engine::pHolderVtable);
IMAGE_ALIAS(0x84c17248, engine::pHolderBaseVtable);
IMAGE_ALIAS(0x84baa208, engine::pViewportVtable);
IMAGE_ALIAS(0x84c1ff88, engine::pRenderBufferVtable);
IMAGE_ALIAS(0x84c1ffe0, engine::pColorTargetVtable);
IMAGE_DATA(0x84ea1dc0, void *, hr_pAglPrograms);
IMAGE_ALIAS(0x83f28798, engine::pClearColor);
IMAGE_DATA(0x84ea1b80, void *, hr_pDynamicTextures);
IMAGE_DATA(0x84e9fc78, void *, hr_pEventCounter);
IMAGE_ALIAS(0x84e9fc40, engine::pRenderBufferType);
IMAGE_ALIAS(0x84c170c0, engine::pRenderBufferTypeVtable);
IMAGE_DATA(0x84ea1cf0, void *, hr_pDisplayRenderer);
IMAGE_ALIAS(0x84e415c0, engine::pVfxPointLightType);
IMAGE_ALIAS(0x84e415e0, engine::pVfxNaviLightType);
IMAGE_ALIAS(0x84e1ee38, engine::pVfxSpotLightType);     /* g_84ca1218 */
IMAGE_ALIAS(0x84e415d0, engine::pVfxLineLightType);     /* g_84ca2cd0 */
IMAGE_ALIAS(0x84e0e1f8, engine::pVfxLightVolumeType);   /* g_84ca0de0 */
IMAGE_ALIAS(0x84a27ed8, engine::pVfxLightTypeVtable);
IMAGE_ALIAS(0x84e9f270, engine::pWindowOwnerType);
IMAGE_ALIAS(0x84c16990, engine::pWindowOwnerTypeVtable);
IMAGE_ALIAS(0x84e9f6b8, agl::s_ViewportMode);
IMAGE_DATA(0x84ea2d50, void *, hr_pProfiler);
IMAGE_DATA(0x84c77b08, void *, hr_pResidencyFill);
IMAGE_DATA(0x84eb0cf8, void *, hr_pDrawGlobals);
IMAGE_DATA(0x84eb0920, uint8_t[], hr_pTerrainDescriptor);
IMAGE_DATA(0x84e97e68, void *, hr_pTerrainManager);
IMAGE_DATA(0x84e5e258, void *, hr_pWorld);
IMAGE_ALIAS(0x84e5e258, gsys::s_pFoliageGameScene);
IMAGE_ALIAS(0x84e5e258, gsys::s_pEnvPlayer);
IMAGE_ALIAS(0x84e5e258, gsys::s_pRmGraphicsState);
IMAGE_DATA(0x84ea1b70, void *, hr_pLayerSystem);
IMAGE_DATA(0x84eb50a8, void *, hr_pPipelineList);
IMAGE_ALIAS(0x84eb50a8, gsys::s_pRmRoot);
IMAGE_DATA(0x84ea1bc8, void *, hr_pPrimitiveVertexArrays);
IMAGE_DATA(0x84ea1b98, void *, hr_pPrimitiveMeshes);
IMAGE_ALIAS(0x83f28f8c, engine::pBlitUnkA);
IMAGE_ALIAS(0x83f0e464, engine::pBlitUnkB);
IMAGE_ALIAS(0x83f47408, engine::pSkyTableFill);
IMAGE_ALIAS(0x83e480e0, engine::pCurlNoiseTable);
IMAGE_ALIAS(0x83e41ad8, engine::pDivide32Vertices);
IMAGE_ALIAS(0x83e41f6c, engine::pDivide64Vertices);
IMAGE_DATA(0x84ea1878, void *, hr_pBlitOverlay);
IMAGE_ALIAS(0x83f04f8c, engine::pEmptyString);
IMAGE_ALIAS(0x84ea1c80, engine::pDefaultCamera);
IMAGE_ALIAS(0x84ea1bd0, engine::pDefaultProjection);
IMAGE_DATA(0x84cb55b8, void *, hr_pLayerJobRun);
IMAGE_DATA(0x84cb5c60, void *, hr_pItemInvoke);
IMAGE_DATA(0x84cb5c28, void *, hr_pItemDrawLayer3d);
IMAGE_ALIAS(0x83cfc411, engine::pConstantsBlockName);
IMAGE_DATA(0x84ea1888, void *, hr_pSystemConstants);
IMAGE_DATA(0x84cb56e8, void *, hr_pUniformBlockBindStage);
IMAGE_DATA(0x84cb4fb8, void *, hr_pStorageBlockBindStage);
IMAGE_DATA(0x84cb56c0, void *, hr_pColorTargetUpdate);
IMAGE_DATA(0x84cb56b8, void *, hr_pColorTextureChanged);
IMAGE_DATA(0x84cb56c8, void *, hr_pDepthTextureChanged);
IMAGE_ALIAS(0x84c1ffe0, engine::pColorTargetVirtuals);
IMAGE_ALIAS(0x84c20010, engine::pDepthTargetVirtuals);
IMAGE_DATA(0x84ea1470, void *, hr_pUniformRing);
IMAGE_DATA(0x84cb56d0, void *, hr_pDepthTargetUpdate);
IMAGE_DATA(0x84e9fc78, void *, hr_pFrameCounter);
IMAGE_DATA(0x84ea17f0, uint8_t[], hr_pDefaultClearValues);
IMAGE_DATA(0x84e9fcb8, void *, hr_pTiledCache);
IMAGE_DATA(0x84cb5dc0, void *, hr_pDrawShapeItem);
IMAGE_DATA(0x84c32528, void *, hr_pDrawInstancedItem);
IMAGE_DATA(0x84c297b8, void *, hr_pDrawDelegateItem);
IMAGE_DATA(0x84cb5d50, void *, hr_pDrawOwnerItem);
IMAGE_DATA(0x84cb5e08, void *, hr_pDrawEffectItem);
IMAGE_DATA(0x84cb5dd0, void *, hr_pDrawPipelineItem);
IMAGE_DATA(0x84caa498, void *, hr_pEffectsNoCallback);
IMAGE_DATA(0x84caa4a0, void *, hr_pEffectsWait);
IMAGE_DATA(0x84ca30f8, void *, hr_pUnitShapeCount);
IMAGE_DATA(0x84ea2998, void *, hr_pArenaSlots);
IMAGE_DATA(0x84ca3008, void *, hr_pDrawFoliageShape);
IMAGE_DATA(0x84cb56e0, void *, hr_pBlockAlignment);
IMAGE_DATA(0x84cb4f98, void *, hr_pStorageBlockBarrier);
IMAGE_DATA(0x84cb4fa0, void *, hr_pStorageBlockFlush);
IMAGE_ALIAS(0x84c22bd8, engine::pCylinderQueryVtable);
IMAGE_ALIAS(0x84c22c58, engine::pBoxQueryVtable);
IMAGE_ALIAS(0x84c22cb8, engine::pSphereQueryVtable);
/* the effects' ground rays (gsys_VfxEmissionSettings.cpp): the ray query's vtable (GOT slot 0x84c9e370), its filter
   info's (GOT slot 0x84cd7580) and the physics system's pointer (GOT slot 0x84c9df00) */
IMAGE_ALIAS(0x8499fb90, engine::pRayQueryVtable);
IMAGE_ALIAS(0x84c51460, engine::pCollisionFilterVtable);
IMAGE_ALIAS(0x84ea7ff0, engine::pPhysicsSystem);
/* DisableIndoors' up-ray: the query's vtables (its base, itself, its part at +0x170) and the 0x24 bytes it starts with
   (GOT slot 0x84c9de00); the contact's XLink: the procs by name (GOT slot 0x84ca29b8) and the XLink slots' tables
   (GOT slots 0x84c9e260 / 0x84c9e268) */
IMAGE_ALIAS(0x84b3b348, engine::pUpRayQueryBaseVtable);
IMAGE_ALIAS(0x84b3b2c0, engine::pUpRayQueryVtable);
IMAGE_ALIAS(0x84b3b3d0, engine::pUpRayQueryPartVtable);
IMAGE_ALIAS(0x83f04f9c, engine::pUpRayQueryDefaults);
IMAGE_ALIAS(0x84eb62b8, engine::pNamedProcs);
IMAGE_ALIAS(0x84ea41b0, engine::pXLinkSlotBases);
IMAGE_ALIAS(0x84ea41c0, engine::pXLinkSlotStrides);
IMAGE_DATA(0x84ca3030, void *, hr_pFoliageObjectDispatch);
IMAGE_ALIAS(0x84e42540, gsys::s_pFoliageSystem);
IMAGE_ALIAS(0x84e41e60, engine::pFoliageStageType);
IMAGE_DATA(0x84cb4fa8, void *, hr_pStorageBlockAlignment);
IMAGE_DATA(0x84cb56e8, void *, hr_pBlockBindUniform);
IMAGE_DATA(0x84cb4fb8, void *, hr_pBlockBindStorage);
IMAGE_DATA(0x84ea2758, uint8_t[], hr_pNoBindingEntry);
IMAGE_ALIAS(0x84df43d0, engine::pCubeQueryType);
IMAGE_ALIAS(0x849a5638, engine::pCubeQueryTypeVtable);
IMAGE_ALIAS(0x84d61fcc, engine::pDeviceDepthScale);
IMAGE_ALIAS(0x84e9f6bc, engine::pDeviceDepthOffset);
IMAGE_ALIAS(0x84e5dcf0, engine::pLightExposureType);
IMAGE_ALIAS(0x84e5da08, engine::pSettingsType);
IMAGE_ALIAS(0x84994a68, engine::pSettingsTypeVtable);
IMAGE_ALIAS(0x84e5d030, engine::pBakeLightParamType);
IMAGE_ALIAS(0x84e5e1b0, engine::pWaterSurfaceType);
IMAGE_ALIAS(0x84e4ca70, engine::pLayer3DType);
IMAGE_ALIAS(0x84b682a0, engine::pLayer3DTypeVtable);
IMAGE_ALIAS(0x84dffa70, engine::pPerspectiveType);
IMAGE_ALIAS(0x849df440, engine::pPerspectiveTypeVtable);
IMAGE_DATA(0x84eb7dd8, void *, hr_pConsoleMode);
IMAGE_DATA(0x84eb7e38, void *, hr_pGameFlags);
IMAGE_DATA(0x84eb4840, void *, hr_pStageHolder);
IMAGE_ALIAS(0x84eb4840, gsys::s_pEnvEvent);
IMAGE_DATA(0x84ea2a68, void *, hr_pPictureSettings);
IMAGE_ALIAS(0x84df44c0, engine::pStageParamType);
IMAGE_ALIAS(0x849a5ba0, engine::pStageParamTypeVtable);
IMAGE_DATA(0x84eb19d0, void *, hr_pStageOwner);
IMAGE_ALIAS(0x84eb19d0, gsys::s_pStageOwner);
IMAGE_ALIAS(0x84ea42a8, gsys::s_pNamedFlags);
IMAGE_ALIAS(0x84e9ee58, gsys::s_pWaterObject878);
IMAGE_DATA(0x84e9f7c8, void *, hr_pReleaseQueue);
IMAGE_ALIAS(0x84e9f7c8, gsys::s_pReleaseQueue);
IMAGE_ALIAS(0x84e4d2c0, engine::pRenderSizeType);
IMAGE_ALIAS(0x84e5db08, engine::pBaseResolutionType);
IMAGE_ALIAS(0x84e5d1b8, engine::pResolutionModesType);
IMAGE_ALIAS(0x84e5d160, engine::pResolutionSetType);
IMAGE_ALIAS(0x84e5d108, engine::pResolutionLevelType);
IMAGE_ALIAS(0x84e5d9b0, engine::pLodParamType);
IMAGE_DATA(0x84eb4b20, void *, hr_pFrameTimer);
IMAGE_ALIAS(0x84eb4b20, gsys::s_pFrameTimer);
IMAGE_ALIAS(0x84eb0d90, gsys::s_pThreadSystem);
IMAGE_ALIAS(0x84e9f668, gsys::s_pThreadRegistry);
IMAGE_ALIAS(0x84e9f498, sead::s_pHeapMgr);            /* sead::HeapMgr's instance (GOT slot 0x84c9dff0) */
IMAGE_ALIAS(0x84e9f248, sead::s_pFileDeviceMgr);      /* sead::FileDeviceMgr's instance (GOT slot 0x84ca3188) */
IMAGE_ALIAS(0x84b3fda8, sead::pFileHandleVtable);     /* sead::FileHandle's table (GOT slot 0x84ca2d18) */
IMAGE_DATA(0x84eb0f80, void *, hr_pSceneStorage);
IMAGE_ALIAS(0x83f1edd8, engine::pFirstLevelBorder);
IMAGE_DATA(0x84ea2840, void *, hr_pSystemPrograms);
IMAGE_DATA(0x84ea1ba8, void *, hr_pSystemTextures);
IMAGE_DATA(0x84e9f2b0, void *, hr_pDrawTreeTag);
IMAGE_DATA(0x84e9f338, void *, hr_ppFrameRing);
IMAGE_ALIAS(0x84eb50a8, engine::pCameraNameOwner);
IMAGE_ALIAS(0x84baab18, engine::pLightSelectCopy);
IMAGE_ALIAS(0x84baaa70, engine::pLightUpdateView);
IMAGE_ALIAS(0x84baaaa8, engine::pLightGather);
IMAGE_DATA(0x84e5eb70, uint8_t[], hr_pEmptyViewCamera);
IMAGE_ALIAS(0x84e5eab0, engine::pEmptyViewProjection);
IMAGE_DATA(0x84eb52e8, uint8_t[], hr_pPipelineListeners);
IMAGE_ALIAS(0x84c2a0c8, engine::pEmptyShapeDraw);
IMAGE_ALIAS(0x84c297f8, engine::pEmptyViewObserver);
IMAGE_ALIAS(0x84c2a828, engine::pEmptyReflectionModels);
IMAGE_ALIAS(0x84babe38, engine::pEmptyDepthListener);
IMAGE_ALIAS(0x84baa3b0, engine::pEmptySmaaOutput);
IMAGE_ALIAS(0x84babcf8, engine::pMemberCallbackVirtuals);
IMAGE_ALIAS(0x84d611dc, gsys::s_FoliageLodBands);
IMAGE_ALIAS(0x84ea1dd0, engine::pGpuTimeSource);
IMAGE_ALIAS(0x84c2bb68, engine::pDebugMemberShapeDraw);
IMAGE_ALIAS(0x84baa450, engine::pMemberShapeDraw);
IMAGE_ALIAS(0x84c1b298, engine::pCubeFilterVirtuals);
IMAGE_ALIAS(0x84c419f8, engine::pCaptureAllocatorVirtuals);
IMAGE_ALIAS(0x84c41b18, engine::pCaptureFormatsVirtuals);
IMAGE_ALIAS(0x83f4848c, engine::pNvnFormats);
IMAGE_DATA(0x83f47b44, uint8_t[], hr_pFormatInfos);
IMAGE_ALIAS(0x83f49570, engine::pSampleClassOffsets);
IMAGE_DATA(0x83f47554, uint8_t[], hr_pFormatSwizzles);
IMAGE_ALIAS(0x84e9f6c0, agl::s_GraphicsDepthMode);
IMAGE_ALIAS(0x84e9f7ac, gsys::s_CoreIndexSlot);
IMAGE_ALIAS(0x84eb7648, gsys::s_pVolumeFogHistorySource);
IMAGE_ALIAS(0x84eb7dd8, gsys::s_pVolumeFogModeSource);
IMAGE_ALIAS(0x84c2b9f0, engine::pLayer3DVirtuals);
IMAGE_ALIAS(0x84c17078, engine::pWindowBufferVirtuals);
IMAGE_ALIAS(0x84c18c70, engine::pPerspectiveVirtuals);
IMAGE_ALIAS(0x84c18d70, engine::pFrustumProjectionVirtuals);
IMAGE_ALIAS(0x84c18df0, engine::pDirectProjectionVirtuals);
IMAGE_ALIAS(0x84c20f90, engine::pEnvDirectionalLightVtable);
IMAGE_ALIAS(0x84c20d20, engine::pEnvAmbientLightVtable);
IMAGE_ALIAS(0x84c20e58, engine::pEnvHemisphereLightVtable);
IMAGE_ALIAS(0x84c20b48, engine::pEnvFogVtable);
IMAGE_ALIAS(0x84ea1ad0, engine::pEnvIndexDirectionalLight);
IMAGE_ALIAS(0x84ea1ac0, engine::pEnvIndexAmbientLight);
IMAGE_ALIAS(0x84ea1ac8, engine::pEnvIndexHemisphereLight);
IMAGE_ALIAS(0x84ea1ab8, engine::pEnvIndexFog);
IMAGE_ALIAS(0x84ea2678, engine::pShadowEntryKind);
IMAGE_DATA(0x84ea2848, uint8_t[], hr_pSharedLocations);
IMAGE_DATA(0x84ea2780, void *, hr_pPipelineManager);
IMAGE_ALIAS(0x84ea1cf0, engine::pCameraLayers);
IMAGE_DATA(0x84eb0f80, void *, hr_pProbeAddresses);
IMAGE_DATA(0x84ea2de0, void *, hr_pLayerRenderer);
IMAGE_DATA(0x84ea2ea8, void *, hr_pVfxManager);
IMAGE_ALIAS(0x84ea2ea8, gsys::s_pVfxManager);
IMAGE_ALIAS(0x84eb3030, gsys::s_pVfxGsysDefaults);
IMAGE_ALIAS(0x84994a90, game::s_ProcLinkVtable);       /* the links' vtable 0x84994a80, its address point */
IMAGE_ALIAS(0x84994b20, game::s_ProcLinkBaseVtable);   /* the base link's address point */
IMAGE_ALIAS(0x84c1b000, engine::pComputeListNames);
IMAGE_DATA(0x84ea1dc0, void *, hr_pScaledDrawPrograms);
IMAGE_ALIAS(0x84ea18c0, engine::pCubeFaceBasis);
IMAGE_DATA(0x84ea1ba8, void *, hr_pPrimitiveTextures);
IMAGE_ALIAS(0x84c16a00, engine::pDrawTreeTagValue);
IMAGE_FN(0x80a475c0, f_phys_box_shape_default_radius);
GAME_FN(0x806d1e30, x0, f_phys_collider_group_find, x0, x1);
GAME_FN(0x82dc8d90, x0, f_player_atk_ripple_velocity_scale, x0);

/* the texture manager (hrhost/game_texture.cpp, libs/src/agl/agl_TextureRequest.cpp; work/handover/texture-manager.md) */
GAME_FN(0x80dbd050, x0, f_thread_context_make, x0, x1, w2);
IMAGE_DATA(0x84ea2fc0, uint64_t, g_pool_job_class);            /* a pool job's class description (GOT slot 0x84cb6038) */
IMAGE_DATA(0x84ea2fc8, uint64_t, g_pool_job_class_guard);      /* its guard (GOT slot 0x84cb6040) */
IMAGE_DATA(0x84c37698, const uint8_t[], g_pool_job_class_virtuals);   /* its table, + 0x10 (GOT slot 0x84cb6048) */
IMAGE_ALIAS(0x84c37d90, engine::s_JobRunMessageVirtuals);   /* a job's run listener's message's table */
IMAGE_ALIAS(0x84c37ab0, engine::s_JobDoneMessageVirtuals);  /* a job's done listener's message's table (GOT slot 0x84cb60d0, + 0x10) */
IMAGE_ALIAS(0x84c37c88, engine::s_JobDoneResultVirtuals);   /* its answer's table (GOT slot 0x84cb6110, + 0x10) */
IMAGE_ALIAS(0x84ea7ff0, engine::s_pPhysicsSystem);          /* the physics system* (GOT slot 0x84c9df00) */
IMAGE_ALIAS(0x84c37660, engine::res::s_LoadJobArgVirtuals);   /* the manager's load job description's table */
IMAGE_ALIAS(0x84ea2fe0, engine::res::s_pResourceMgr);         /* the resource system's manager* (GOT slot 0x84ca34c0) */
IMAGE_ALIAS(0x84ea2f18, engine::res::s_pResourceListener);    /* its listener* (also the manager's +0x40; GOT slot 0x84cb5fa8) */
GAME_FN(0x811552e0, none, f_texres_note_requested_path, x0);
IMAGE_ALIAS(0x84ea17e8, agl::s_pTextureDataMgr);              /* the TextureDataMgr* (GOT slot 0x84ca9bf0) */
IMAGE_ALIAS(0x84b38d20, engine::res::s_FileLoadArgVirtuals);  /* a file load argument's table (GOT slot 0x84ca2af8, + 0x10) */
IMAGE_ALIAS(0x84eb0dd0, agl::s_TextureLoadTarget);            /* its +0x30 */
IMAGE_DATA(0x84e41170, uint64_t, g_binary_resource_class);       /* the binary file resource class's description (GOT slot 0x84ca2ac8) */
IMAGE_DATA(0x84e41178, uint64_t, g_binary_resource_class_guard); /* its guard (GOT slot 0x84ca2ad0) */
IMAGE_DATA(0x84b38c58, const uint8_t[], g_binary_resource_class_virtuals);   /* its table, + 0x10 (GOT slot 0x84ca2ad8) */
IMAGE_DATA(0x84e9f4a0, uint64_t, g_paged_heap_class);            /* the paged heap class's description (GOT slot 0x84cb4940) */
IMAGE_DATA(0x84e9f4a8, uint64_t, g_paged_heap_class_guard);      /* its guard (GOT slot 0x84cb4948) */
IMAGE_DATA(0x84bf8668, const uint8_t[], g_paged_heap_class_virtuals);   /* its table, + 0x10 (GOT slot 0x84cac150) */
IMAGE_DATA(0x84e9f3a8, uint64_t, g_source_paged_heap_class);     /* the paged heap class's description as a source's cache clear and allocator release cast to it (GOT slot 0x84cb4700) */
IMAGE_DATA(0x84e9f3b0, uint64_t, g_source_paged_heap_class_guard);   /* its guard (GOT slot 0x84cb4708); its table is the paged heap class's */
IMAGE_DATA(0x84e9f4b0, uint64_t, g_source_heap_class);           /* the class a source's cache clear casts its heap to (GOT slot 0x84cb49e0) */
IMAGE_DATA(0x84e9f4b8, uint64_t, g_source_heap_class_guard);     /* its guard (GOT slot 0x84cb49e8) */
IMAGE_DATA(0x84c178b8, const uint8_t[], g_source_heap_class_virtuals);  /* its table, + 0x10 (GOT slot 0x84cb49f0) */
/* the units (libs/src/engine/engine_ResourceUnit.cpp) */
/* the defaults the engine's code compares an object's table's function with and runs inline (hrhost/game_resource.cpp) */
IMAGE_FN(0x8071e270, f_job_queue_lock_own);
IMAGE_FN(0x8071e260, f_job_queue_unlock_own);
IMAGE_FN(0x801c5ea0, f_sead_thread_send_message);
IMAGE_FN(0x801b80a0, f_job_pool_run);
IMAGE_FN(0x836e9e40, f_job_tell_group);
IMAGE_FN(0x801b52d0, f_job_release_handle);
IMAGE_FN(0x83bb4540, f_job_on_run_none);
IMAGE_FN(0x836e9890, f_job_settle_ticket);
IMAGE_FN(0x836ea180, f_job_finish_none);
IMAGE_FN(0x801b6ed0, f_job_function_group_tell);
IMAGE_FN(0x83bb8da0, f_job_member_group_tell);
IMAGE_FN(0x81144d30, f_resource_count_ring_drain);
IMAGE_FN(0x80d5ba70, f_resource_unit_load_of_tag);
IMAGE_FN(0x836db430, f_resource_second_job_of_tag);
IMAGE_FN(0x801b9180, f_resource_load_group_tell);      /* the manager's member groups' virtual 0 */
IMAGE_FN(0x836db800, f_resource_mgr_run_load_job);     /* its members (group +0x360, +0x320, +0x478, +0x380) */
IMAGE_FN(0x836db580, f_resource_mgr_clear_caches);
IMAGE_FN(0x801adae0, f_resource_mgr_count_queued);
GAME_FN(0x801bfc10, w0, f_resource_mgr_update, x0);
IMAGE_FN(0x801b6840, f_resource_mgr_prepare_unit_load);   /* the units' load jobs' group function (libs' PrepareUnitLoad) */
GAME_FN(0x809df710, x0, f_sead_exp_heap_create_b, x0, x1, x2, w3, w4, w5);
GAME_FN(0x809e00b0, x0, f_sead_frame_heap_create_b, x0, x1, x2, w3, w4, w5);
IMAGE_FN(0x83badcb0, f_resource_listener_find_source);   /* the listener's own FindSource (its virtual +0x70) */
IMAGE_ALIAS(0x84c37a08, engine::res::s_UnitFileSizeCallVirtuals);   /* the units' path calls' tables (UnitPathCall) */
IMAGE_ALIAS(0x84c37a40, engine::res::s_UnitLoadCallVirtuals);
IMAGE_ALIAS(0x84c37a78, engine::res::s_UnitFindCallVirtuals);
IMAGE_DATA(0x84e41150, uint64_t, g_unit_resource_class);         /* the class the units' make and read cast their resource to (GOT slot 0x84ca2ab0) */
IMAGE_DATA(0x84e41158, uint64_t, g_unit_resource_class_guard);   /* its guard (GOT slot 0x84ca2ab8); its table (GOT slot 0x84ca2ac0) the pack resource class's */
GAME_FN(0x801b2a00, w0, f_resource_unit_release_run, x0, x1);
GAME_FN(0x80b24b10, w0, f_job_queue_cancel, x0, x1, w2);
GAME_FN(0x836decd0, none, f_res_pack_skip_check, x0, x1, x2);
/* sead's files, heaps and zstd as the zstd decompressor's load calls them (libs/src/sead/sead_ZstdDecompressor.cpp) */
GAME_FN(0x80108c90, w0, f_sead_file_device_try_close, x0, x1);
GAME_FN(0x8005eca0, x0, f_heap_aligned_alloc, x0, x1);
GAME_FN(0x8021f7c0, none, f_heap_operator_delete_array, x0);
GAME_FN(0x83488d20, x0, f_heap_operator_new_array_heap_nothrow, x0, x1, w2);
GAME_FN(0x80109790, x0, f_zstd_get_frame_header, x0, x1, x2, w3);
GAME_FN(0x834ac540, x0, f_zstd_ddict_lookup, x0, w1);
GAME_FN(0x8010b380, x0, f_zstd_decompress_multi_frame, x0, x1, x2, x3, x4, x5, x6, x7);
GAME_FN(0x80d5ba00, w0, f_zstd_get_error_code, x0);
GAME_FN(0x836d7e80, w0, f_res_pack_name_get, x0, x1);
GAME_FN(0x836dcb50, none, f_res_pack_path_make, x0, x1, x2);
GAME_FN(0x8071de80, none, f_job_queue_move_job, x0, x1, w2);
IMAGE_DATA(0x84e41110, uint64_t, g_resource_factory_class);        /* the resource factory class's description (GOT slot 0x84ca2a40) */
IMAGE_DATA(0x84e41118, uint64_t, g_resource_factory_class_guard);  /* its guard (GOT slot 0x84ca2a48) */
IMAGE_DATA(0x84b38b78, const uint8_t[], g_resource_factory_class_virtuals);   /* its table, + 0x10 (GOT slot 0x84ca2a50) */
IMAGE_DATA(0x84e42578, uint64_t, g_pack_resource_class);           /* a pack's resource class's description (GOT slot 0x84ca34b0) */
IMAGE_DATA(0x84e42580, uint64_t, g_pack_resource_class_guard);     /* its guard (GOT slot 0x84ca34b8) */
IMAGE_DATA(0x84b38c40, const uint8_t[], g_pack_resource_class_virtuals);   /* its table, + 0x10 (GOT slot 0x84ca2ac0) */
IMAGE_DATA(0x84ea1d98, uint64_t, g_unit_mark_class);               /* the class of a request's unk38 that marks flags0c bit 5 (GOT slot 0x84cb47a0) */
IMAGE_DATA(0x84ea1da0, uint64_t, g_unit_mark_class_guard);         /* its guard (GOT slot 0x84cb47a8) */
IMAGE_DATA(0x84c16208, const uint8_t[], g_unit_mark_class_virtuals);   /* its table, + 0x10 (GOT slot 0x84cb4750) */
IMAGE_ALIAS(0x84c37630, engine::s_JobArgVirtuals);                 /* a job description's table (GOT slot 0x84cb5ff0, + 0x10) */
IMAGE_ALIAS(0x84c376c0, engine::res::s_SharedLoadArgVirtuals);     /* a shared load argument's table (GOT slot 0x84cb6028, + 0x10) */
IMAGE_ALIAS(0x84c373d8, engine::res::s_ClearCachesTagVirtuals);    /* the cache clear's tag's table */
IMAGE_ALIAS(0x83cfdd43, engine::res::s_EmptyPath);                 /* an empty string */
IMAGE_ALIAS(0x84ea3028, engine::res::s_UnitTreeMutex);             /* the units' trees' lock (recursive) */
IMAGE_ALIAS(0x84ea3048, engine::res::s_UnitHeapMutex);             /* the lock of the units' kinds and heaps */
GAME_FN(0x809df700, x0, f_sead_exp_heap_create, x0, x1, x2, w3, w4, w5);
GAME_FN(0x8005ebe0, x0, f_heap_alloc_ptr, x0, x1, w2);
GAME_FN(0x8069dbe0, none, f_thread_sead_construct, x0, x1, x2, w3, w4, x5, w6, w7);
GAME_FN(0x80ed84a0, none, f_sead_thread_set_affinity, x0, x1);
IMAGE_ALIAS(0x84c797e0, agl::s_RetryThreadCallVirtuals);   /* texres_init's +0x258 member call table */
IMAGE_ALIAS(0x83ad18e0, agl::s_RetryThreadMain);           /* the retry thread's member function */
IMAGE_ALIAS(0x84c188d0, agl::s_DelegateThreadVirtuals);    /* sead::DelegateThread's table (f_8069db80) */
IMAGE_ALIAS(0x84c79830, agl::s_TexResOwnerVirtuals);       /* the manager's owner (+0x288) */
/* agl::TextureDataMgr (libs/src/agl/agl_TextureData.cpp, agl_TextureDataMgrInit.cpp, agl_TextureReplace.cpp) */
IMAGE_ALIAS(0x84ea17d8, agl::s_pTextureDataMgrHolder);        /* the manager's holder (a sead::IDisposer at its +0x430) */
IMAGE_ALIAS(0x84c1fc48, agl::s_TextureDataMgrHolderVirtuals); /* its table (f_80d322a0, f_83536e30) */
IMAGE_ALIAS(0x84c1fc68, agl::s_ThreadCallVirtuals);           /* sead's member call table of the Replace thread's call (+0x310) */
IMAGE_FN(0x83537580, f_texdata_replace_thread);               /* the Replace thread's call (+0x310): frame_spine_textures.c, libs' OnReplaceMessage */
IMAGE_FN(0x807da3f0, f_texheap_compaction_thread);            /* the Compaction thread's call (+0x2e0) */
/* aglTextureDataMgr::CompactibleHeap (libs/src/agl/agl_CompactibleHeap.cpp) */
IMAGE_ALIAS(0x84c1fcb8, agl::s_CompactibleHeapVirtuals);      /* its table (texheap_compactible_create) */
IMAGE_ALIAS(0x84c17bd0, agl::s_HeapBaseVirtuals);             /* its base's table (texheap_construct, texheap_destroy) */
IMAGE_DATA(0x84ea14a4, uint32_t, g_texture_pool_page);        /* the memory pools' page (agl_texture_heap_create, texdata_replace_start) */
GAME_FN(0x80c4bd70, none, f_agl_memory_pool_construct, x0);
GAME_FN(0x80b5b7a0, none, f_agl_memory_pool_destruct, x0);
GAME_FN(0x80f6c9d0, none, f_agl_memory_pool_create, x0, x1, x2, x3, w4);
GAME_FN(0x80f6cf10, none, f_agl_memory_pool_bind_context, x0, x1);
GAME_FN(0x80941b20, none, f_gfx_memory_pool_finalize_b, x0);
GAME_FN(0x80fb4290, none, f_sead_disposer_construct, x0, x1, w2);
GAME_FN(0x80ed9bf0, none, f_sead_disposer_destruct, x0);
GAME_FN(0x80f6cc40, none, f_texheap_mover_construct, x0, x1, w2);
GAME_FN(0x80f6d4f0, none, f_texheap_mover_set_work, x0, x1, x2);
GAME_FN(0x80941b40, none, f_texheap_mover_destruct, x0);
GAME_FN(0x807da480, w0, f_texheap_compaction_worker, x0, w1, w2, w3, w4, w5);
GAME_FN(0x8021dea0, none, f_heap_operator_delete_size, x0, x1);
