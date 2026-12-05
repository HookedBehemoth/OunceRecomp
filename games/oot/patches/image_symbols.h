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
GAME_FN(0x81002bd0, none, f_pass_static_shadow_end, x0, x1);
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
GAME_FN(0x80383bc0, w0, f_resource_handle_update, x0, x1);
GAME_FN(0x80717dd0, w0, f_resource_handle_is_failed, x0);
GAME_FN(0x801b4090, none, f_resource_handle_release, x0);
GAME_FN(0x80c4f3f0, none, f_local_shadow_memory_remake, x0, x1, x2, w3);
GAME_FN(0x831e6360, none, f_local_shadow_handle_write, x0);

/* ---- engine slots and objects (libs/include/engine/engine_CallList.h) ---- */
IMAGE_DATA(0x84ea42a8, void *, hr_pNamedFlagTable);
IMAGE_DATA(0x84eb7dd8, void *, hr_pFoliageLodSwitch);
IMAGE_DATA(0x84e9eab0, void *, hr_pWindManager);
IMAGE_DATA(0x84e8c7a8, void *, hr_pEnvValues);
IMAGE_DATA(0x84eb19e0, void *, hr_pCameraManager);
IMAGE_DATA(0x84e41658, uint8_t[], hr_pHeightMapParamType);
IMAGE_DATA(0x84e5e1b0, uint8_t[], hr_pWaterSurfaceParamType);
IMAGE_DATA(0x84994a68, uint8_t[], hr_pParamTypeVtable);
IMAGE_DATA(0x84e9f788, void *, hr_pRandom);
IMAGE_DATA(0x84e41668, void *, hr_pVfxGsys);
IMAGE_DATA(0x84e9f6c8, void *, hr_pGraphicsDevice);
IMAGE_DATA(0x84e9fca8, void *, hr_pRenderManager);
IMAGE_DATA(0x84e9fcb8, void *, hr_pRecordOptions);
IMAGE_DATA(0x84cb5688, void *, hr_pMemoryCallback);
IMAGE_DATA(0x85ff20a8, uint8_t[], hr_pInlineCommands);
IMAGE_DATA(0x84c1aa38, uint8_t[], hr_pHolderVtable);
IMAGE_DATA(0x84c17248, uint8_t[], hr_pHolderBaseVtable);
IMAGE_DATA(0x84baa208, uint8_t[], hr_pViewportVtable);
IMAGE_DATA(0x84c1ff88, uint8_t[], hr_pRenderBufferVtable);
IMAGE_DATA(0x84c1ffe0, uint8_t[], hr_pColorTargetVtable);
IMAGE_DATA(0x84ea1dc0, void *, hr_pAglPrograms);
IMAGE_DATA(0x83f28798, const float[], hr_pClearColor);
IMAGE_DATA(0x84ea1b80, void *, hr_pDynamicTextures);
IMAGE_DATA(0x84e9fc78, void *, hr_pEventCounter);
IMAGE_DATA(0x84e9fc40, uint8_t[], hr_pRenderBufferType);
IMAGE_DATA(0x84c170c0, uint8_t[], hr_pRenderBufferTypeVtable);
IMAGE_DATA(0x84ea1cf0, void *, hr_pDisplayRenderer);
IMAGE_DATA(0x84e9f270, uint8_t[], hr_pWindowOwnerType);
IMAGE_DATA(0x84c16990, uint8_t[], hr_pWindowOwnerTypeVtable);
IMAGE_DATA(0x84e9f6b8, const int32_t, hr_pViewportMode);
IMAGE_DATA(0x84ea2d50, void *, hr_pProfiler);
IMAGE_DATA(0x84c77b08, void *, hr_pResidencyFill);
IMAGE_DATA(0x84eb0cf8, void *, hr_pDrawGlobals);
IMAGE_DATA(0x84eb0920, uint8_t[], hr_pTerrainDescriptor);
IMAGE_DATA(0x84e97e68, void *, hr_pTerrainManager);
IMAGE_DATA(0x84e5e258, void *, hr_pWorld);
IMAGE_DATA(0x84ea1b70, void *, hr_pLayerSystem);
IMAGE_DATA(0x84eb50a8, void *, hr_pPipelineList);
IMAGE_DATA(0x84ea1bc8, void *, hr_pPrimitiveVertexArrays);
IMAGE_DATA(0x84ea1b98, void *, hr_pPrimitiveMeshes);
IMAGE_DATA(0x83f28f8c, const float[], hr_pBlitUnkA);
IMAGE_DATA(0x83f0e464, const float[], hr_pBlitUnkB);
IMAGE_DATA(0x83f47408, const float[], hr_pSkyTableFill);
IMAGE_DATA(0x84ea1878, void *, hr_pBlitOverlay);
IMAGE_DATA(0x83f04f8c, const char[], hr_pEmptyString);
IMAGE_DATA(0x84ea1c80, uint8_t[], hr_pDefaultCamera);
IMAGE_DATA(0x84ea1bd0, uint8_t[], hr_pDefaultProjection);
IMAGE_DATA(0x84cb55b8, void *, hr_pLayerJobRun);
IMAGE_DATA(0x84cb5c60, void *, hr_pItemInvoke);
IMAGE_DATA(0x84cb5c28, void *, hr_pItemDrawLayer3d);
IMAGE_DATA(0x83cfc411, const char[], hr_pConstantsBlockName);
IMAGE_DATA(0x84ea1888, void *, hr_pSystemConstants);
IMAGE_DATA(0x84cb56e8, void *, hr_pUniformBlockBindStage);
IMAGE_DATA(0x84cb4fb8, void *, hr_pStorageBlockBindStage);
IMAGE_DATA(0x84cb56c0, void *, hr_pColorTargetUpdate);
IMAGE_DATA(0x84cb56b8, void *, hr_pColorTextureChanged);
IMAGE_DATA(0x84cb56c8, void *, hr_pDepthTextureChanged);
IMAGE_DATA(0x84c1ffe0, uint8_t[], hr_pColorTargetVirtuals);
IMAGE_DATA(0x84c20010, uint8_t[], hr_pDepthTargetVirtuals);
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
IMAGE_DATA(0x84c22bd8, uint8_t[], hr_pCylinderQueryVtable);
IMAGE_DATA(0x84c22c58, uint8_t[], hr_pBoxQueryVtable);
IMAGE_DATA(0x84c22cb8, uint8_t[], hr_pSphereQueryVtable);
IMAGE_DATA(0x84ca3030, void *, hr_pFoliageObjectDispatch);
IMAGE_DATA(0x84e42540, void *, hr_pFoliageSystem);
IMAGE_DATA(0x84e41e60, uint8_t[], hr_pFoliageStageType);
IMAGE_DATA(0x84cb4fa8, void *, hr_pStorageBlockAlignment);
IMAGE_DATA(0x84cb56e8, void *, hr_pBlockBindUniform);
IMAGE_DATA(0x84cb4fb8, void *, hr_pBlockBindStorage);
IMAGE_DATA(0x84ea2758, uint8_t[], hr_pNoBindingEntry);
IMAGE_DATA(0x84df43d0, uint8_t[], hr_pCubeQueryType);
IMAGE_DATA(0x849a5638, uint8_t[], hr_pCubeQueryTypeVtable);
IMAGE_DATA(0x84d61fcc, uint8_t[], hr_pDeviceDepthScale);
IMAGE_DATA(0x84e9f6bc, uint8_t[], hr_pDeviceDepthOffset);
IMAGE_DATA(0x84e5dcf0, uint8_t[], hr_pLightExposureType);
IMAGE_DATA(0x84e5da08, uint8_t[], hr_pSettingsType);
IMAGE_DATA(0x84994a68, uint8_t[], hr_pSettingsTypeVtable);
IMAGE_DATA(0x84e5d030, uint8_t[], hr_pBakeLightParamType);
IMAGE_DATA(0x84e5e1b0, uint8_t[], hr_pWaterSurfaceType);
IMAGE_DATA(0x84e4ca70, uint8_t[], hr_pLayer3DType);
IMAGE_DATA(0x84b682a0, uint8_t[], hr_pLayer3DTypeVtable);
IMAGE_DATA(0x84dffa70, uint8_t[], hr_pPerspectiveType);
IMAGE_DATA(0x849df440, uint8_t[], hr_pPerspectiveTypeVtable);
IMAGE_DATA(0x84eb7dd8, void *, hr_pConsoleMode);
IMAGE_DATA(0x84eb7e38, void *, hr_pGameFlags);
IMAGE_DATA(0x84eb4840, void *, hr_pStageHolder);
IMAGE_DATA(0x84ea2a68, void *, hr_pPictureSettings);
IMAGE_DATA(0x84df44c0, uint8_t[], hr_pStageParamType);
IMAGE_DATA(0x849a5ba0, uint8_t[], hr_pStageParamTypeVtable);
IMAGE_DATA(0x84eb19d0, void *, hr_pStageOwner);
IMAGE_DATA(0x84ea42a8, void *, hr_pNamedFlags);
IMAGE_DATA(0x84e9ee58, void *, hr_pHeightMapFlags);
IMAGE_DATA(0x84e9f7c8, void *, hr_pReleaseQueue);
IMAGE_DATA(0x84e4d2c0, uint8_t[], hr_pRenderSizeType);
IMAGE_DATA(0x84e5db08, uint8_t[], hr_pBaseResolutionType);
IMAGE_DATA(0x84e5d1b8, uint8_t[], hr_pResolutionModesType);
IMAGE_DATA(0x84e5d160, uint8_t[], hr_pResolutionSetType);
IMAGE_DATA(0x84e5d108, uint8_t[], hr_pResolutionLevelType);
IMAGE_DATA(0x84e5d9b0, uint8_t[], hr_pLodParamType);
IMAGE_DATA(0x84eb4b20, void *, hr_pFrameTimer);
IMAGE_DATA(0x84eb0d90, void *, hr_pThreadSystem);
IMAGE_DATA(0x84e9f668, void *, hr_pThreadRegistry);
IMAGE_DATA(0x84eb0f80, void *, hr_pSceneStorage);
IMAGE_DATA(0x83f1edd8, const float[], hr_pFirstLevelBorder);
IMAGE_DATA(0x84ea2840, void *, hr_pSystemPrograms);
IMAGE_DATA(0x84ea1ba8, void *, hr_pSystemTextures);
IMAGE_DATA(0x84e9f2b0, void *, hr_pDrawTreeTag);
IMAGE_DATA(0x84e9f338, void *, hr_ppFrameRing);
IMAGE_DATA(0x84eb50a8, const uint8_t* const, hr_pCameraNameOwner);
IMAGE_DATA(0x84baab18, uint8_t[], hr_pLightSelectCopy);
IMAGE_DATA(0x84baaa70, uint8_t[], hr_pLightUpdateView);
IMAGE_DATA(0x84baaaa8, uint8_t[], hr_pLightGather);
IMAGE_DATA(0x84e5eb70, uint8_t[], hr_pEmptyViewCamera);
IMAGE_DATA(0x84e5eab0, uint8_t[], hr_pEmptyViewProjection);
IMAGE_DATA(0x84eb52e8, uint8_t[], hr_pPipelineListeners);
IMAGE_DATA(0x84c2a0c8, uint8_t[], hr_pEmptyShapeDraw);
IMAGE_DATA(0x84c297f8, uint8_t[], hr_pEmptyViewObserver);
IMAGE_DATA(0x84c2a828, uint8_t[], hr_pEmptyReflectionModels);
IMAGE_DATA(0x84babe38, uint8_t[], hr_pEmptyDepthListener);
IMAGE_DATA(0x84baa3b0, uint8_t[], hr_pEmptySmaaOutput);
IMAGE_DATA(0x84babcf8, uint8_t[], hr_pMemberCallbackVirtuals);
IMAGE_DATA(0x84d611dc, uint8_t[], hr_pFoliageLodBands);
IMAGE_DATA(0x84ea1dd0, uint8_t[], hr_pGpuTimeSource);
IMAGE_DATA(0x84c2bb68, uint8_t[], hr_pDebugMemberShapeDraw);
IMAGE_DATA(0x84baa450, uint8_t[], hr_pMemberShapeDraw);
IMAGE_DATA(0x84c1b298, uint8_t[], hr_pCubeFilterVirtuals);
IMAGE_DATA(0x84c419f8, uint8_t[], hr_pCaptureAllocatorVirtuals);
IMAGE_DATA(0x84c41b18, uint8_t[], hr_pCaptureFormatsVirtuals);
IMAGE_DATA(0x83f4848c, const uint32_t[], hr_pNvnFormats);
IMAGE_DATA(0x83f47b44, uint8_t[], hr_pFormatInfos);
IMAGE_DATA(0x83f49570, const int32_t[], hr_pSampleClassOffsets);
IMAGE_DATA(0x83f47554, uint8_t[], hr_pFormatSwizzles);
IMAGE_DATA(0x84e9f6c0, const int32_t, hr_pGraphicsDepthMode);
IMAGE_DATA(0x84e9f7ac, const uint32_t, hr_pCoreSlot);
IMAGE_DATA(0x84eb7648, uint8_t[], hr_pFogHistorySource);
IMAGE_DATA(0x84eb7dd8, uint8_t[], hr_pFogModeSource);
IMAGE_DATA(0x84c2b9f0, uint8_t[], hr_pLayer3DVirtuals);
IMAGE_DATA(0x84c17078, uint8_t[], hr_pWindowBufferVirtuals);
IMAGE_DATA(0x84c18c70, uint8_t[], hr_pPerspectiveVirtuals);
IMAGE_DATA(0x84c18d70, uint8_t[], hr_pFrustumProjectionVirtuals);
IMAGE_DATA(0x84c18df0, uint8_t[], hr_pDirectProjectionVirtuals);
IMAGE_DATA(0x84c20f90, uint8_t[], hr_pEnvDirectionalLightVtable);
IMAGE_DATA(0x84c20d20, uint8_t[], hr_pEnvAmbientLightVtable);
IMAGE_DATA(0x84c20e58, uint8_t[], hr_pEnvHemisphereLightVtable);
IMAGE_DATA(0x84c20b48, uint8_t[], hr_pEnvFogVtable);
IMAGE_DATA(0x84ea1ad0, uint8_t[], hr_pEnvIndexDirectionalLight);
IMAGE_DATA(0x84ea1ac0, uint8_t[], hr_pEnvIndexAmbientLight);
IMAGE_DATA(0x84ea1ac8, uint8_t[], hr_pEnvIndexHemisphereLight);
IMAGE_DATA(0x84ea1ab8, uint8_t[], hr_pEnvIndexFog);
IMAGE_DATA(0x84ea2678, const int16_t* const, hr_pShadowEntryKind);
IMAGE_DATA(0x84ea2848, uint8_t[], hr_pSharedLocations);
IMAGE_DATA(0x84ea2780, void *, hr_pPipelineManager);
IMAGE_DATA(0x84ea1cf0, uint8_t[], hr_pCameraLayers);
IMAGE_DATA(0x84eb0f80, void *, hr_pProbeAddresses);
IMAGE_DATA(0x84ea2de0, void *, hr_pLayerRenderer);
IMAGE_DATA(0x84ea2ea8, void *, hr_pVfxManager);
IMAGE_DATA(0x84eb3030, uint8_t[], hr_pVfxDefaults);
IMAGE_DATA(0x8489a260, uint8_t[], hr_pVfxAllocatorVirtuals);
IMAGE_DATA(0x84c1b000, const void* const[], hr_pComputeListNames);
IMAGE_DATA(0x84ea1dc0, void *, hr_pScaledDrawPrograms);
IMAGE_DATA(0x84ea18c0, const float[][9], hr_pCubeFaceBasis);
IMAGE_DATA(0x84ea1ba8, void *, hr_pPrimitiveTextures);
IMAGE_DATA(0x84c16a00, uint8_t[], hr_pDrawTreeTagValue);
