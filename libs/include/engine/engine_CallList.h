#pragma once

#include <stdint.h>

// What the translated code still runs in the game, one line each: ENGINE_CALL(result, name, parameters). The list shrinks
// as functions are translated. The game's executable fills the table (games/oot/patches/frame_spine.c). Read as C and C++

// Functions of the game not translated yet, named as in the game's labels
#define ENGINE_FUNCTION_LIST(ENGINE_CALL) \
    ENGINE_CALL(void, frame_list_end_submit, (void* pHolder)) \
    ENGINE_CALL(void, pass_job_caller, (void* pView, void* pHolder, int32_t pass)) \
    ENGINE_CALL(void, pass_static_shadow_end, (void* pShadow, void* pHolder)) \
    ENGINE_CALL(void, cull_geometry_draw_view, (void* pGeometry, void* pHolder, void* pView)) \
    ENGINE_CALL(void, pass_cubemap_filter_caller, (void* pEntry, void* pHolder)) \
    ENGINE_CALL(uint32_t, cube_filter_curve_is_on, (void* pCode, const void* pCurve)) \
    ENGINE_CALL(void, cube_filter_curve, (void* pCode, float value, const void* pCurve, float* pResult)) \
    ENGINE_CALL(void, env_cube_entry_release, (void* pEntry, uint32_t keeps)) \
    ENGINE_CALL(uint32_t, game_data_bool, (const void* pTable, uint8_t* pOut, uint32_t hash)) \
    ENGINE_CALL(const void*, wm_global_param, (void)) \
    ENGINE_CALL(void, grass_cut_owner_tell, (void* pOwner)) \
    ENGINE_CALL(int32_t, flag_object_count, (void* pCode, const void* pObject)) \
    ENGINE_CALL(void, foliage_object_update, (void* pCode, void* pObject, uint32_t view)) \
    ENGINE_CALL(const void*, wind_source_wind, (void* pCode, const void* pSource, int32_t index)) \
    ENGINE_CALL(uint32_t, depth_listener_is_set, (void* pCode, void* pListener)) \
    ENGINE_CALL(void, depth_listener_tell, (void* pCode, void* pListener, void* pEvent)) \
    ENGINE_CALL(void, cube_listener_call, (void* pCode, void* pListener, void* pHolder, void* pEvent)) \
    ENGINE_CALL(void, cube_target_set, (void* pCode, void* pTarget, const void* pTexture)) \
    ENGINE_CALL(void, camera_matrix_update, (void* pCode, void* pCamera, void* pMatrix)) \
    ENGINE_CALL(void, probe_objects_draw, (void* pObject, void* pHolder, uint32_t viewSlot, uint32_t isProbeView)) \
    ENGINE_CALL(void, holder_submit, (void* pJobs, void* pHolder, uint32_t flushes, uint32_t finishes)) \
    ENGINE_CALL(void, layer_list_submit, (void* pList, uint32_t kind, uint32_t isLast, uint32_t unk)) \
    ENGINE_CALL(void, layer_lists_submit, (uint32_t kind, void* pLists, int32_t count, uint32_t isSplit, uint32_t unk)) \
    ENGINE_CALL(void, draw_holder_wait, (void* pHolder)) \
    ENGINE_CALL(void, post_pass_at, (void* pDeferred, void* pHolder, void* pView, int32_t point)) \
    ENGINE_CALL(void, vfx_draw_scene_method, (void* pView, void* pHolder, void* pConfig, uint32_t method, uint32_t unk4, uint32_t unk5, void* pUnk6, uint32_t unk7)) \
    ENGINE_CALL(void, pass_extra_depth, (void* pDeferred, void* pHolder, void* pView, uint32_t unk)) \
    ENGINE_CALL(void, shadow_reduced_release, (void* pReduced)) \
    ENGINE_CALL(void, shadow_reduced_allocate, (void* pReduced, void* pHolder, void* pTexture, uint32_t unk)) \
    ENGINE_CALL(void, shadow_cascade_debug_draw, (void* pRecord, void* pHolder, void* pFit, const void* pCamera, const void* pProjection)) \
    ENGINE_CALL(void, shadow_target_debug_draw, (void* pTarget, void* pHolder, uint32_t cascade, const void* pMatrix, const void* pCamera, const void* pProjection)) \
    ENGINE_CALL(void, object3100_view_end, (void* pObject, uint32_t viewSlot)) \
    ENGINE_CALL(void, reflection_view_end, (void* pReflection, uint32_t viewSlot)) \
    ENGINE_CALL(void, view_item_object90_end, (void* pObject, int32_t view)) \
    ENGINE_CALL(void, view_targets_free_at_effects, (void* pDeferred, void* pView)) \
    ENGINE_CALL(void, view_helper_object78_draw, (void* pObject, void* pHolder, uint32_t viewSlot, void* pBuffer, void* pUnk)) \
    ENGINE_CALL(uint64_t, lens_flare_parameters, (const void* pFlare)) \
    ENGINE_CALL(void, lens_flare_draw, (void* pCode, void* pFlare, void* pHolder, uint32_t view, void* pBuffer, const void* pViewport, const void* pFlareView, void* pOcclusion)) \
    ENGINE_CALL(uint32_t, is_bloom_wanted, (void))          /* the player's settings */ \
    ENGINE_CALL(uint32_t, is_depth_of_field_wanted, (void)) \
    ENGINE_CALL(void, debug_values_make, (void* pValues, void* pView, void* pConfig)) \
    ENGINE_CALL(void, debug_object_draw_a, (void* pObject, void* pHolder, uint32_t viewSlot, void* pValues)) \
    ENGINE_CALL(void, output_object_begin, (void* pObject, void* pHolder)) \
    ENGINE_CALL(void, output_object_draw, (void* pObject, void* pHolder, uint32_t viewSlot, void* pBuffer)) \
    ENGINE_CALL(void, post60_view_end, (void* pObject, uint32_t viewSlot, uint32_t unk)) \
    ENGINE_CALL(void, volume_mask_camera_set, (float nearDistance, float farDistance, void* pMask, uint32_t viewSlot, const void* pProjection, const void* pViewMatrix)) \
    ENGINE_CALL(void, volume_mask_models_draw, (void* pMask, void* pHolder, uint32_t viewSlot)) \
    ENGINE_CALL(void, volume_mask_draw, (void* pMask, void* pHolder, uint32_t viewSlot, void* pDepth)) \
    ENGINE_CALL(void, star_context_make, (void* pContext, const void* pView, const void* pProjection)) \
    ENGINE_CALL(void, star_field_draw, (void* pUnused, void* pHolder, const void* pContext, const void* pData)) \
    ENGINE_CALL(void, vfx_star_ctx, (void* pStars, void* pHolder, const void* pContext, const void* pData)) \
    ENGINE_CALL(void, sky_model_draw, (void* pObject, void* pHolder, const void* pMatrix, void* pModel, uint32_t kind)) \
    ENGINE_CALL(void, volume_fog_draw, (void* pObject, void* pHolder, void* pView, uint32_t flag)) \
    ENGINE_CALL(void, pass_wet_mask, (void* pObject, void* pHolder, uint32_t viewSlot, const void* pInput)) \
    ENGINE_CALL(void, pass_skin_shading, (void* pObject, void* pHolder, void* pView, void* pConfig)) \
    ENGINE_CALL(void, shading_rate_finish, (void* pObject, void* pHolder, uint32_t viewSlot)) \
    ENGINE_CALL(void, shading_rate_set, (void* pObject, void* pHolder, uint32_t viewSlot, uint32_t flag)) \
    ENGINE_CALL(void, map_frame_hook, (void* pObject, void* pHolder)) \
    ENGINE_CALL(void, bloom_debug_draw, (const void* pBloom, void* pHolder, uint32_t view, uint32_t kind, const void* pBuffer)) \
    ENGINE_CALL(uint32_t, vfx_view_has_method, (const void* pView, uint32_t method)) \
    ENGINE_CALL(uint64_t, actor_model_list, (void* pActor)) \
    ENGINE_CALL(void, model_list_point_calc, (void* pList, void* pSphere)) \
    ENGINE_CALL(void, texture_copy_levels, (void* pFrom, void* pHolder, void* pTo)) \
    ENGINE_CALL(void, snapshot_request_repeat, (void* pRequest)) \
    ENGINE_CALL(void, snapshot_request_move, (void* pList, void* pNode)) \
    ENGINE_CALL(void, fluid_view_draw, (void* pObject, void* pHolder, void* pView)) \
    ENGINE_CALL(void, scene_cull_gate, (void* pObject, void* pHolder, void* pCompute, void* pView)) \
    ENGINE_CALL(const void*, projection_matrix, (void* pProjection)) \
    ENGINE_CALL(void, pass_key_draw, (void* pView, void* pHolder, void* pKey)) \
    ENGINE_CALL(void, prepare_requests, (void* pRequests, void* pHolder)) \
    ENGINE_CALL(void, pass_end_view_images, (void* pObject, void* pHolder, uint32_t viewSlot, void* pPipeline, void* pInputs, void* pUnk)) \
    ENGINE_CALL(void, sky_bake_on_demand_gate, (void* pSky, void* pHolder, uint32_t viewSlot)) \
    ENGINE_CALL(void, noise_gen_holder_render, (void* pObject, void* pHolder)) \
    ENGINE_CALL(void, color_copy_draw, (void* pObject, void* pHolder, uint32_t kind, const void* pTarget, const void* pViewport)) \
    ENGINE_CALL(void, color_copy_end_draw, (void* pObject, void* pHolder, uint32_t viewSlot, const void* pSize)) \
    ENGINE_CALL(void, color_copy_middle_draw, (void* pObject, void* pHolder, uint32_t viewSlot, void* pView)) \
    ENGINE_CALL(void, color_copy_texture_part_draw, (void* pObject, void* pHolder, uint32_t viewSlot, void* pView)) \
    ENGINE_CALL(void, color_copy_optional_draw, (void* pObject, void* pHolder, uint32_t viewSlot, void* pView)) \
    ENGINE_CALL(void, color_copy_first_draw, (void* pObject, void* pHolder, void* pView)) \
    ENGINE_CALL(void, color_copy_layers_draw, (void* pObject, void* pHolder, void* pView)) \
    ENGINE_CALL(void, color_copy_last_draw, (void* pObject, void* pHolder, void* pView)) \
    ENGINE_CALL(uint64_t, cull_gather_queue_pop, (void* pQueue)) \
    ENGINE_CALL(void, cull_gather_done_push, (void* pQueue, void* pQuery)) \
    ENGINE_CALL(uint64_t, bake_light_lists, (void* pManager)) \
    ENGINE_CALL(void, color_copy_textures_draw, (void* pObject, void* pHolder, uint32_t viewSlot, const void* pConfig)) \
    ENGINE_CALL(void, color_copy_result_draw, (void* pObject, void* pHolder, uint32_t viewSlot, const void* pInput)) \
    ENGINE_CALL(void, color_copy_second_draw, (void* pObject, void* pHolder, uint32_t kind, const void* pArgument, const void* pTarget, const void* pViewport)) \
    ENGINE_CALL(uint32_t, reduced_target_begin, (void* pConfig, void* pHolder, uint32_t viewSlot, uint32_t isQuat)) \
    ENGINE_CALL(void, reduced_target_end, (void* pConfig, void* pHolder, uint32_t viewSlot)) \
    ENGINE_CALL(void, reduced_depth_draw, (void* pDepthBuffer, void* pHolder, uint32_t flagsA, uint32_t flagsB)) \
    ENGINE_CALL(void, blit_overlay, (void* pOverlay, void* pHolder, void* pWindow)) \
    ENGINE_CALL(void, smaa_draw, (void* pSmaa, void* pHolder, uint32_t viewSlot, void* pBuffer, void* pViewport, void* pColor)) \
    ENGINE_CALL(void, light_actor_restart, (void* pActor)) \
    ENGINE_CALL(uint32_t, resource_handle_update, (void* pHandle, uint64_t unk)) \
    ENGINE_CALL(uint32_t, resource_handle_is_failed, (const void* pHandle)) \
    ENGINE_CALL(void, resource_handle_release, (void* pHandle)) \
    ENGINE_CALL(void, ndsr_stage_settings, (void* pScene)) \
    ENGINE_CALL(void, smaa_graphics, (void* pNetwork, void* pCommands, void* pArguments)) \
    ENGINE_CALL(void, ndsr_network_run_kind1, (void* pNetwork, void* pCommands, void* pArguments)) \
    ENGINE_CALL(void, ndsr_network_run_kind2, (void* pNetwork, void* pCommands, void* pArguments)) \
    ENGINE_CALL(void, layer_display_restart, (void* pDisplay)) \
    ENGINE_CALL(void, layer_display_draw, (void* pDisplay, void* pHolder)) \
    ENGINE_CALL(void, layer_display_lists_end, (void* pDisplay)) \
    ENGINE_CALL(void, layer3d_frame_output, (void* pDeferred, void* pHolder, void* pView, void* pHelper, uint32_t result)) \
    ENGINE_CALL(void, depth_buffer_last_end, (void* pDepthBuffer, void* pHolder)) \
    ENGINE_CALL(void, job_gpu_sync, (void* pJobs, void* pHolder, uint32_t kind, int32_t list, uint32_t isWaited)) \
    ENGINE_CALL(void, view_turn_copy, (void* pTurns, void* pHolder, uint32_t view, void* pBuffer, void* pViewport)) \
    ENGINE_CALL(void, debug_view_write, (void* pObject, void* pView, void* pConfig)) \
    ENGINE_CALL(void, debug_view_flip, (void* pObject, void* pView)) \
    ENGINE_CALL(void, draw_holder_finish, (void* pHolder)) \
    ENGINE_CALL(void, local_shadow_memory_remake, (void* pManager, void* pMap, void* pMemory, uint32_t size)) \
    ENGINE_CALL(void, local_shadow_handle_write, (void* pMap)) \
    ENGINE_CALL(uint64_t, desc_texture_slot_b, (void* pManager, const int32_t* pId)) \
    ENGINE_CALL(void, desc_texture_slot_c, (const void* pTextureData, void* pBuilder)) \
    ENGINE_CALL(uint32_t, desc_register_texture, (void* pManager, void* pTexture, const void* pOwner, const char* pName, uint32_t flags)) \
    ENGINE_CALL(uint64_t, util_hash_murmur64a_cstr, (const char* pName, uint64_t second)) \
    ENGINE_CALL(void, layer_debug_draw, (void* pLayer, void* pStep)) \
    ENGINE_CALL(void, layer_dither_draw, (void* pObject, void* pHolder, uint32_t unk, void* pBuffer, void* pViewport)) \
    ENGINE_CALL(void, layer_capture_draw, (void* pObject, void* pHolder, void* pBuffer, void* pViewport)) \
    ENGINE_CALL(void, layer_capture_begin, (void* pObject, void* pHolder, const void* pTexture)) \
    ENGINE_CALL(void, vfx_item_draw_3, (const void* pModel, void* pHolder, void* pViews, const void* pPass, uint32_t view, void* pContext)) \
    ENGINE_CALL(void, vfx_item_draw_6, (const void* pModel, void* pHolder, void* pViews, const void* pPass, uint32_t view, void* pContext)) \
    ENGINE_CALL(void, program_shaders_select, (void* pProgram)) \
    ENGINE_CALL(void, gpu_memory_release, (void* pAddress)) \
    ENGINE_CALL(void, dta_pool_record_create, (void* pRecord, uint32_t unk, uint32_t index, uint32_t arenas, uint32_t textures, uint64_t size, uint32_t flags, void* pHeap)) \
    ENGINE_CALL(void, dta_check_leaks, (void* pAllocator)) \
    ENGINE_CALL(void, render_job_record, (void* pQueue, void* pHolder, uint64_t pool, const void* pKey, const void* pPass, const void* pRange, void* pArg)) \
    ENGINE_CALL(void, render_job_report, (void* pObject, void* pArg)) \
    ENGINE_CALL(void, profiler_begin, (void* pProfiler, void* pName, uint32_t color)) \
    ENGINE_CALL(void, pass_sun_shadow, (void* pShadow, void* pHolder, void* pView)) \
    ENGINE_CALL(const uint8_t*, debug_clear_color, (void* pDebug)) \
    ENGINE_CALL(void, grid_occluder_draw, (void* pOccluder, void* pHolder, void* pBuffer, void* pViewport)) \
    ENGINE_CALL(uint32_t, pass_gbuffer_begin, (void* pFormat, void* pHolder, void* pViewport)) \
    ENGINE_CALL(void, probe_capture_step4, (void* pProbeCapture, void* pHolder, void* pView, void* pConfig, uint32_t noVolumeMask)) \
    ENGINE_CALL(void, view_targets_free, (void* pConfig, uint32_t viewSlot, uint32_t targets)) \
    ENGINE_CALL(void, pass_shadow_after_ao, (void* pShadow, void* pHolder, void* pView, void* pConfig)) \
    ENGINE_CALL(void, pass_view_items, (void* pItemRenderer, void* pHolder, void* pView, void* pConfig, void* pShadow)) \
    ENGINE_CALL(void, pass_view_items_light, (void* pItemRenderer, void* pHolder, int32_t view, void* pConfig, void* pReceiver, void* pLight)) \
    ENGINE_CALL(uint32_t, pass_deferred_shading_begin, (void* pDeferred, void* pHolder, void* pView)) \
    ENGINE_CALL(void, pass_deferred_shading_end, (void* pDeferred, void* pHolder, void* pView)) \
    ENGINE_CALL(uint32_t, pass_depth_copy_gate, (void* pDeferred, void* pHolder, void* pView)) \
    ENGINE_CALL(void, pass_silhouette, (void* pDeferred, void* pHolder, void* pView)) \
    ENGINE_CALL(void, pass_depth_grid_late, (void* pDeferred, void* pHolder, void* pView)) \
    ENGINE_CALL(void, depth_buffer_frame_end, (void* pDepthBuffer, void* pHolder)) \
    ENGINE_CALL(void, vfx_draw_list_add, (void* pList, const void* pEntry)) \
    ENGINE_CALL(void, gsys_vfx_compute, (void* pVfx, void* pHolder, void* pView, void* pConfig, uint32_t point)) \
    ENGINE_CALL(void, pass_occlusion_grid_gather, (void* pBuffer, void* pHolder)) \
    ENGINE_CALL(void, linear_depth_steps, (void* pDeferred, void* pHolder, int32_t point, void* pView)) \
    ENGINE_CALL(void, gbuffer_textures_set, (void* pDeferred, void* pView)) \
    ENGINE_CALL(void, gbuffer_bind, (void* pFormat, void* pHolder, int32_t set)) \
    ENGINE_CALL(void, pass_gbuffer_blend, (void* pDeferred, void* pHolder, void* pView)) \
    ENGINE_CALL(void, pass_gbuffer_vfx, (void* pDeferred, void* pHolder, void* pView)) \
    ENGINE_CALL(uint32_t, pass_pre_deferred_begin, (void* pDeferred, void* pHolder, void* pView, void* pProbeCapture)) \
    ENGINE_CALL(void, pass_pre_deferred_bind, (void* pDeferred, void* pHolder, void* pView, void* pProbeCapture)) \
    ENGINE_CALL(void, shading_set_bind, (void* pShading, void* pHolder, int32_t view)) \
    ENGINE_CALL(void, pass_pre_deferred_xlu, (void* pPipeline, void* pHolder, void* pView)) \
    ENGINE_CALL(void, pass_pre_deferred_depth, (void* pDeferred, void* pHolder, void* pView)) \
    ENGINE_CALL(void, shading_set_bind_cleared, (void* pShading, void* pHolder, int32_t view)) \
    ENGINE_CALL(void, pass_before_xlu, (void* pDeferred, void* pHolder, void* pView))

// Virtual functions of the game's classes: the code pointer from the object's table first
#define ENGINE_VIRTUAL_LIST(ENGINE_CALL) \
    ENGINE_CALL(void, ui_pane_constants, (void* pCode, void* pContent, const void* pInfo)) \
    ENGINE_CALL(void*, font_sheet, (void* pCode, const void* pFont, int32_t index)) \
    ENGINE_CALL(int32_t, font_sheet_count, (void* pCode, const void* pFont)) \
    ENGINE_CALL(void*, font_sheet_block, (void* pCode, const void* pSheet, const void* pResource)) \
    ENGINE_CALL(int64_t, ui_memory_allocate, (void* pCode, void* pAllocator, void* pOutPool, int32_t kind, uint64_t size, uint64_t alignment, uint64_t argument0, uint64_t argument1)) \
    ENGINE_CALL(void, ui_memory_free, (void* pCode, void* pAllocator, void* pPool, int64_t offset, int32_t kind, uint64_t argument0, uint64_t argument1)) \
    ENGINE_CALL(void, ui_texture_register, (void* pCode, void* pRegistrar, void* pSlot, const void* pView)) \
    ENGINE_CALL(int32_t, font_sheet_unit, (void* pCode, const void* pSheet)) \
    ENGINE_CALL(uint32_t, vfx_object_call_command, (void* pCode, void* pObject, void* pCommand, void* pArgument, void* pInfo)) \
    ENGINE_CALL(void, vfx_object_find_float, (void* pCode, void* pObject, const float** ppOut, const char* pName, uint64_t length)) \
    ENGINE_CALL(void*, vfx_object_find, (void* pCode, void* pObject, void* pInfo)) \
    ENGINE_CALL(uint64_t, vfx_object_query, (void* pCode, const void* pObject, uint64_t a, uint64_t b, uint64_t c)) \
    ENGINE_CALL(int32_t, vfx_renderer_count, (void* pCode, void* pRenderer, int32_t count, void* pInfo)) \
    ENGINE_CALL(void, vfx_primitive_bind, (void* pCode, void* pPrimitive, void* pCommand, int32_t index, void* pInfo)) \
    ENGINE_CALL(void, vfx_primitive_draw, (void* pCode, void* pPrimitive, void* pCommand, int32_t instanceCount, int32_t baseInstance, void* pInfo)) \
    ENGINE_CALL(void, vfx_pass_draw, (void* pCode, void* pCommand, void* pArguments)) \
    ENGINE_CALL(void, vfx_particle_sort, (void* pCode, void* pEntries, int32_t* pCount, void* pArguments)) \
    ENGINE_CALL(float, vfx_draw_key, (void* pCode, void* pSet, const void* pArguments)) \
    ENGINE_CALL(void, vfx_bind, (void* pCode, void* pSystem, void* pCamera)) \
    ENGINE_CALL(void, layer_job_run, (void* pCode, void* pJob)) \
    ENGINE_CALL(uint32_t, demo_is_ending, (void* pCode, void* pSequence)) \
    ENGINE_CALL(uint32_t, smaa_output_is_ready, (void* pCode, void* pObject)) \
    ENGINE_CALL(void, smaa_output_draw, (void* pCode, void* pObject, void* pHolder, void* pInput)) \
    ENGINE_CALL(uint32_t, layer_step_count, (void* pCode, void* pLayer)) \
    ENGINE_CALL(uint64_t, layer_step_name, (void* pCode, void* pLayer, int32_t step)) \
    ENGINE_CALL(uint32_t, layer_step_test, (void* pCode, void* pLayer, int32_t step)) \
    ENGINE_CALL(uint32_t, layer_keeps_target, (void* pCode, void* pLayer)) \
    ENGINE_CALL(void, layer_step_event, (void* pCode, void* pLayer, void* pStep)) \
    ENGINE_CALL(void, layer_item_event, (void* pCode, void* pLayer, void* pStep, void* pItem)) \
    ENGINE_CALL(void, layer_item_draw, (void* pCode, void* pObject, void* pStep)) \
    ENGINE_CALL(void, block_bind_stage, (void* pCode, const void* pBlock, void* pCmd, uint32_t stage, int32_t slot, uint64_t address, uint64_t size)) \
    ENGINE_CALL(void, render_target_update, (void* pCode, void* pTarget)) \
    ENGINE_CALL(void, render_buffer_begin, (void* pCode, void* pBuffer, void* pHolder)) \
    ENGINE_CALL(void, render_buffer_end, (void* pCode, void* pBuffer, void* pHolder)) \
    ENGINE_CALL(uint64_t, runtime_cast, (void* pCode, void* pObject, const void* pType)) \
    ENGINE_CALL(void, profiler_end, (void* pCode, void* pProfiler, uint32_t core)) \
    ENGINE_CALL(void, work_item_camera, (void* pCode, void* pItem, void* pView)) \
    ENGINE_CALL(void, listener_view_event, (void* pCode, void* pListener, uint32_t event, void* pPipeline, void* pView)) \
    ENGINE_CALL(void, listener_step, (void* pCode, void* pListener, void* pHolder, uint32_t phase, void* pPipeline, void* pView)) \
    ENGINE_CALL(void, listener_draw, (void* pCode, void* pListener, void* pHolder, uint32_t point, void* pPipeline, void* pView)) \
    ENGINE_CALL(void, listener_draw_end, (void* pCode, void* pListener, void* pHolder, uint32_t point, void* pPipeline, void* pView)) \
    ENGINE_CALL(void, listener_camera_written, (void* pCode, void* pListener, void* pView, void* pPipeline)) \
    ENGINE_CALL(uint64_t, heap_allocate, (void* pCode, void* pHeap, uint64_t size, int32_t alignment)) \
    ENGINE_CALL(void, shape_item_draw, (void* pCode, const void* pItem, void* pContext, uint32_t lod, uint32_t flags)) \
    ENGINE_CALL(void, depth_target_changed, (void* pCode, void* pTarget)) \
    ENGINE_CALL(uint32_t, shadow_entry_kind, (void* pCode, const void* pObject)) \
    ENGINE_CALL(void, shape_item_prepare, (void* pCode, const void* pItem)) \
    ENGINE_CALL(void, model_item_draw, (void* pCode, void* pModel, uint32_t kind, void* pContext)) \
    ENGINE_CALL(void, vfx_item_before, (void* pCode, void* pHolder, void* pViews, const void* pPass, uint32_t view, void* pContext)) \
    ENGINE_CALL(void*, env_object_cast, (void* pCode, const void* pObject, const void* pType)) \
    ENGINE_CALL(uint32_t, unit_shape_count, (void* pCode, const void* pUnit)) \
    ENGINE_CALL(float, projection_value, (void* pCode, const void* pProjection)) \
    ENGINE_CALL(void, delegate_invoke, (void* pCode, const void* pCallback, const void* pArgument)) \
    ENGINE_CALL(uint32_t, delegate_is_bound, (void* pCode, const void* pCallback)) \
    ENGINE_CALL(uint32_t, query_test, (void* pCode, const void* pQuery, const void* pViewArg)) \
    ENGINE_CALL(const void*, query_program, (void* pCode, const void* pQuery)) \
    ENGINE_CALL(void, query_bind, (void* pCode, const void* pQuery, void* pHolder, const void* pViewBlock)) \
    ENGINE_CALL(void, query_draw, (void* pCode, const void* pQuery, void* pHolder, const void* pObjects, int32_t index)) \
    ENGINE_CALL(void, decal_item_begin, (void* pCode, void* pItem)) \
    ENGINE_CALL(void, decal_item_draw, (void* pCode, void* pItem, void* pHolder, void* pBuffer, const void* pViewport)) \
    ENGINE_CALL(int32_t, env_object_block_data, (void* pCode, void* pObject, void* pData)) \
    ENGINE_CALL(uint32_t, release_filter_accepts, (void* pCode, const void* pFilter, const void* pResource)) \
    ENGINE_CALL(uint64_t, stage_name_seed, (void* pCode, const void* pParam)) \
    ENGINE_CALL(void, block_shape_write, (void* pCode, const void* pShape, const void* pBlock, uint32_t element)) \
    ENGINE_CALL(void, water_model_world_matrix, (void* pCode, const void* pModel, void* pMatrix, const void* pPost)) \
    ENGINE_CALL(uint32_t, foliage_object_is_ready, (void* pCode, const void* pObject)) \
    ENGINE_CALL(void, foliage_object_dispatch, (void* pCode, void* pObject, void* pHolder, void* pView)) \
    ENGINE_CALL(void, storage_block_flush, (void* pCode, const void* pBlock, void* pHolder, uint32_t unk)) \
    ENGINE_CALL(void, storage_block_barrier, (void* pCode, void* pBlock, void* pHolder, const void* pOption)) \
    ENGINE_CALL(void*, settings_cast, (void* pCode, void* pTarget, const void* pType)) \
    ENGINE_CALL(uint32_t, block_alignment, (void* pCode, const void* pBlock))

// The operating system's calls, and what the renderer wants to be told
#define ENGINE_SYSTEM_LIST(ENGINE_CALL) \
    ENGINE_CALL(float, fixed_render_scale, (void))          /* the player's setting, 0: the game still chooses */ \
    ENGINE_CALL(void, dynamic_resolution_ran, (void)) \
    ENGINE_CALL(uint64_t, picture_size, (void))             /* the settings' picture: the width, and the height above it */ \
    ENGINE_CALL(uint32_t, display_refresh_wanted, (void* pSettings))   /* the mode counts as changed (and what the HUD needs is done) */ \
    ENGINE_CALL(uint64_t, window_frame_size, (void))        /* the same of the frame that follows the window, 0: it does not */ \
    ENGINE_CALL(float, sun_shadow_scale, (void))            /* the player's setting */ \
    ENGINE_CALL(uint32_t, is_checking, (void))   /* 1: the pass is called in the game, which compares it with the one here */ \
    ENGINE_CALL(void, lock_mutex, (void* pMutex)) \
    ENGINE_CALL(void, unlock_mutex, (void* pMutex)) \
    ENGINE_CALL(void, yield_thread, (void)) \
    ENGINE_CALL(uint64_t, atomic_monitor, (const void* pValue))   /* a wait's state, read before the value */ \
    ENGINE_CALL(void, atomic_wait, (const void* pValue, uint64_t monitor)) \
    ENGINE_CALL(void, atomic_notify_all, (const void* pValue)) \
    ENGINE_CALL(uint32_t, worker_index, (void)) \
    ENGINE_CALL(uint64_t, system_tick, (void)) \
    ENGINE_CALL(void*, thread_value, (uint32_t slot))   /* what the calling thread keeps in the slot */ \
    ENGINE_CALL(uint32_t, whole_frames, (const void* pCounter, float frames))   /* whole ones; a counter keeps what is left over */ \
    ENGINE_CALL(void, name_layer_list, (void)) \
    ENGINE_CALL(void, name_compute_list, (void)) \
    ENGINE_CALL(void, upscale, (void* pNetwork, void* pCommands, const void* pArguments)) \
    ENGINE_CALL(void, adjust_viewport, (int32_t* pX, int32_t* pY, uint32_t* pWidth, uint32_t* pHeight)) \
    ENGINE_CALL(uint32_t, is_mutex_held, (void* pMutex))   /* by the calling thread */ \
    ENGINE_CALL(uint32_t, park_frames, (void))             /* the settings of the transient textures' places */ \
    ENGINE_CALL(uint32_t, park_fill, (void))               /* in percent */ \
    ENGINE_CALL(uint64_t, transient_range_size, (uint64_t poolSize)) \
    ENGINE_CALL(uint64_t, virtual_pool_range, (const void* pNvnPool, uint64_t* pSize))   /* its GPU address, 0: not a virtual pool */ \
    ENGINE_CALL(uint32_t, transient_pool, (uint64_t begin, uint64_t end))                /* the renderer's (vk_list_api.h); 0: not made */ \
    ENGINE_CALL(uint64_t, transient_image_need, (uint32_t target, uint32_t format, uint32_t samples, uint32_t width, uint32_t height, uint32_t depth, uint32_t levels, uint64_t* pAlignment)) \
    ENGINE_CALL(void, transient_slot, (uint64_t address, uint64_t size))                 /* size 0: no slot any more */ \
    ENGINE_CALL(void, transient_outside, (const char* pName, uint32_t width, uint32_t height, uint64_t size)) \
    ENGINE_CALL(void, target_given, (const void* pNvnTexture, uint64_t address))         /* nothing when the texture is elsewhere */ \
    ENGINE_CALL(void*, dta_alloc_at, (uint32_t place, void* pAllocator, void* pHolder, const void* pDesc, uint32_t flags)) \
    ENGINE_CALL(uint32_t, local_shadow_rounding, (void))    /* 0: the maps' own sizes, 1: the size classes, more: multiples of it */ \
    ENGINE_CALL(float, local_shadow_scale, (void))          /* the player's setting */ \
    ENGINE_CALL(void, dta_free, (void* pAllocator, void* pTexture)) \
    ENGINE_CALL(void, count_step, (int32_t step)) \
    ENGINE_CALL(void, check_shape, (const char* pName)) \
    ENGINE_CALL(void, name_job_list, (const void* pKeyRecord)) \
    ENGINE_CALL(void, job_work_place, (const void* pKeyRecord, void* pHolder))   /* what the key's jobs left for the list that calls them */ \
    ENGINE_CALL(void, inline_pass_note, (const void* pKey, void* pHolder, uint32_t isViewPass)) \
    ENGINE_CALL(void, fatal, (const char* pMessage))

// The places where the game's code and the translated code allocate the same dynamic textures
#define ENGINE_TEXTURE_PLACE_LIST(ENGINE_PLACE) \
    ENGINE_PLACE(RawDepthFull) \
    ENGINE_PLACE(RawDepthHalf) \
    ENGINE_PLACE(RawDepthQuarter) \
    ENGINE_PLACE(LinearDepthFull) \
    ENGINE_PLACE(LinearDepthHalf) \
    ENGINE_PLACE(LinearDepthQuarter) \
    ENGINE_PLACE(EdgeAdjust) \
    ENGINE_PLACE(BlurAdjust) \
    ENGINE_PLACE(DepthRange) \
    ENGINE_PLACE(LightingBlur0) \
    ENGINE_PLACE(LightingBlur1) \
    ENGINE_PLACE(LightingReduce) \
    ENGINE_PLACE(SkinShadingLevels) \
    ENGINE_PLACE(SkinBlur0) \
    ENGINE_PLACE(SkinBlur1) \
    ENGINE_PLACE(SkinReduce) \
    ENGINE_PLACE(SkinShading) \
    ENGINE_PLACE(GBufferAlbedo) \
    ENGINE_PLACE(GBufferNormal) \
    ENGINE_PLACE(GBufferMaterialId) \
    ENGINE_PLACE(GBufferEmission) \
    ENGINE_PLACE(GBufferShadow) \
    ENGINE_PLACE(WetMask) \
    ENGINE_PLACE(SnapshotColor) \
    ENGINE_PLACE(SnapshotDepth) \
    ENGINE_PLACE(SnapshotAlpha) \
    ENGINE_PLACE(SnapshotStrokes) \
    ENGINE_PLACE(SnapshotBackground) \
    ENGINE_PLACE(PictureColor) \
    ENGINE_PLACE(PictureDepth) \
    ENGINE_PLACE(PictureSpread) \
    ENGINE_PLACE(PictureCopy) \
    ENGINE_PLACE(ReflectionColor) \
    ENGINE_PLACE(ReflectionDepth) \
    ENGINE_PLACE(ReflectionBuffer) \
    ENGINE_PLACE(ReflectionReduce) \
    ENGINE_PLACE(ReflectionBlur) \
    ENGINE_PLACE(SoftEdgeDepth) \
    ENGINE_PLACE(SceneColor) \
    ENGINE_PLACE(MotionBuffer) \
    ENGINE_PLACE(DofBlur) \
    ENGINE_PLACE(DofWeight) \
    ENGINE_PLACE(DofDepth) \
    ENGINE_PLACE(RadialBlur) \
    ENGINE_PLACE(RadialBlurHalf) \
    ENGINE_PLACE(MotionBlur) \
    ENGINE_PLACE(Reprojection) \
    ENGINE_PLACE(ReprojectionDepth) \
    ENGINE_PLACE(BloomLevel0) \
    ENGINE_PLACE(BloomLevel1) \
    ENGINE_PLACE(BloomLevel2) \
    ENGINE_PLACE(BloomLevel3) \
    ENGINE_PLACE(BloomLevel4) \
    ENGINE_PLACE(BloomStreakLevel0) \
    ENGINE_PLACE(BloomStreakLevel1) \
    ENGINE_PLACE(BloomStreakLevel2) \
    ENGINE_PLACE(BloomStreakLevel3) \
    ENGINE_PLACE(BloomStreakLevel4) \
    ENGINE_PLACE(DofNearCoc0) \
    ENGINE_PLACE(DofFarCoc0) \
    ENGINE_PLACE(DofCocMap0) \
    ENGINE_PLACE(DofNearCoc1) \
    ENGINE_PLACE(DofFarCoc1) \
    ENGINE_PLACE(DofCocMap1) \
    ENGINE_PLACE(DofTiles) \
    ENGINE_PLACE(DofTilesVertical) \
    ENGINE_PLACE(DofTilesHorizontal) \
    ENGINE_PLACE(PickColor) \
    ENGINE_PLACE(ProbeInnerDepth) \
    ENGINE_PLACE(ProbeOuterDepth) \
    ENGINE_PLACE(ProbeInner) \
    ENGINE_PLACE(ProbeOuter) \
    ENGINE_PLACE(ProbeMask) \
    ENGINE_PLACE(BloomReduce) \
    ENGINE_PLACE(BloomBlur) \
    ENGINE_PLACE(CubeFaceColor) \
    ENGINE_PLACE(CubeFaceDepth) \
    ENGINE_PLACE(CubeFaces0) \
    ENGINE_PLACE(CubeFaces1) \
    ENGINE_PLACE(CubeFaces2) \
    ENGINE_PLACE(CubeFaces3) \
    ENGINE_PLACE(CubeBlur) \
    ENGINE_PLACE(CubeBlurAgain) \
    ENGINE_PLACE(CubeFilter) \
    ENGINE_PLACE(CubeReduceLayers) \
    ENGINE_PLACE(CubeReduceFaces) \
    ENGINE_PLACE(CubeReduce) \
    ENGINE_PLACE(CubeCopyLevel) \
    ENGINE_PLACE(FogWaterDepth) \
    ENGINE_PLACE(FogHalfDepth) \
    ENGINE_PLACE(FluidDepth) \
    ENGINE_PLACE(FogAfterWater) \
    ENGINE_PLACE(FogBeforeWater) \
    ENGINE_PLACE(LocalShadowDepth) \
    ENGINE_PLACE(BloomStreakTarget) \
    ENGINE_PLACE(BloomStreak) \
    ENGINE_PLACE(HalfColor) \
    ENGINE_PLACE(AntiAliasingColor) \
    ENGINE_PLACE(SunShadow) \
    ENGINE_PLACE(SmaaComputeEdge) \
    ENGINE_PLACE(SmaaComputeWeights) \
    ENGINE_PLACE(SmaaComputeList) \
    ENGINE_PLACE(SmaaEdge) \
    ENGINE_PLACE(SmaaWeights) \
    ENGINE_PLACE(SmaaStencil) \
    ENGINE_PLACE(OcclusionDepth) \
    ENGINE_PLACE(OcclusionColor) \
    ENGINE_PLACE(CameraAlphaColor) \
    ENGINE_PLACE(CameraAlphaDepth) \
    ENGINE_PLACE(DecalDepth) \
    ENGINE_PLACE(DecalTemporaryA) \
    ENGINE_PLACE(DecalTemporaryB) \
    ENGINE_PLACE(ScreenSpaceShadow) \
    ENGINE_PLACE(Ssao) \
    ENGINE_PLACE(SsaoWorkA) \
    ENGINE_PLACE(SsaoWorkB) \
    ENGINE_PLACE(SsaoWorkDepth) \
    ENGINE_PLACE(ShadingRateImage) \
    ENGINE_PLACE(LightPrepass) \
    ENGINE_PLACE(LightPrepassTemporary) \
    ENGINE_PLACE(LightPrepassHalfA) \
    ENGINE_PLACE(LightPrepassHalfB) \
    ENGINE_PLACE(ReducePrepass) \
    ENGINE_PLACE(BeforeWaterDepth) \
    ENGINE_PLACE(NavigationColor) \
    ENGINE_PLACE(NavigationDepth) \
    ENGINE_PLACE(WaterVolumeMerge) \
    ENGINE_PLACE(WaterVolumeDepth) \
    ENGINE_PLACE(WaterVolumeSurfaceDepth) \
    ENGINE_PLACE(WaterVolumeFrontInfo) \
    ENGINE_PLACE(WaterVolumeFrontDepth) \
    ENGINE_PLACE(WaterVolumeAddition) \
    ENGINE_PLACE(RadialBlurPicture) \
    ENGINE_PLACE(BilateralGrid) \
    ENGINE_PLACE(BilateralGridTemporary) \
    ENGINE_PLACE(SunShadowReduce) \
    ENGINE_PLACE(ShadowMask) \
    ENGINE_PLACE(StaticShadow) \
    ENGINE_PLACE(DebugColorCopy) \
    ENGINE_PLACE(SunShadowVariance) \
    ENGINE_PLACE(SunShadowVarianceBlur) \
    ENGINE_PLACE(SsOcclusion) \
    ENGINE_PLACE(SsOcclusionSearched) \
    ENGINE_PLACE(SsOcclusionDepth) \
    ENGINE_PLACE(SsOcclusionReducedDepth) \
    ENGINE_PLACE(SsOcclusionMask) \
    ENGINE_PLACE(SsOcclusionBell) \
    ENGINE_PLACE(SsOcclusionBlur) \
    ENGINE_PLACE(PauseTexture) \
    ENGINE_PLACE(SmaaOutput)

// Addresses in the game's image that its global offset table holds, one a line (games/oot/patches/spine_addresses.h: where)
#define ENGINE_ADDRESS_LIST(ENGINE_ADDRESS) \
    ENGINE_ADDRESS(pNamedFlagTable)      /* -> the game data's flags */ \
    ENGINE_ADDRESS(pFoliageLodSwitch)    /* -> the switch between the LOD settings */ \
    ENGINE_ADDRESS(pWindManager)         /* -> the wind's manager */ \
    ENGINE_ADDRESS(pEnvValues)           /* -> the environment's values, or null */ \
    ENGINE_ADDRESS(pRandom)              /* -> the random numbers */ \
    ENGINE_ADDRESS(pVfxGsys)             /* -> the effects' state of the scene */ \
    ENGINE_ADDRESS(pGraphicsDevice)         /* -> the graphics device */ \
    ENGINE_ADDRESS(pRenderManager)          /* -> the manager of the recorders and fences */ \
    ENGINE_ADDRESS(pRecordOptions)          /* -> an object whose +0x8 bit 5 sets the memory callback */ \
    ENGINE_ADDRESS(pMemoryCallback)         /* the callback itself */ \
    ENGINE_ADDRESS(pInlineCommands)         /* a word: not 0: the engine's inlined NVN code runs */ \
    ENGINE_ADDRESS(pHolderVtable)           /* the draw holder's */ \
    ENGINE_ADDRESS(pHolderBaseVtable) \
    ENGINE_ADDRESS(pViewportVtable) \
    ENGINE_ADDRESS(pEmptyShapeDelegateVtable) \
    ENGINE_ADDRESS(pRenderBufferVtable) \
    ENGINE_ADDRESS(pColorTargetVtable) \
    ENGINE_ADDRESS(pAglPrograms)            /* -> agl's own programs */ \
    ENGINE_ADDRESS(pClearColor)             /* four floats */ \
    ENGINE_ADDRESS(pDynamicTextures)        /* -> the dynamic texture allocator */ \
    ENGINE_ADDRESS(pEventCounter)           /* -> an object whose +0x10 counts the events' values */ \
    ENGINE_ADDRESS(pRenderBufferType)       /* a class, for runtime_cast */ \
    ENGINE_ADDRESS(pRenderBufferTypeVtable) /* its table of functions */ \
    ENGINE_ADDRESS(pDisplayRenderer)        /* -> the one that draws the layers */ \
    ENGINE_ADDRESS(pWindowOwnerType)        /* a class, for runtime_cast */ \
    ENGINE_ADDRESS(pWindowOwnerTypeVtable)  /* its table of functions */ \
    ENGINE_ADDRESS(pViewportMode)           /* a word */ \
    ENGINE_ADDRESS(pProfiler)               /* -> the profiler, null: none */ \
    ENGINE_ADDRESS(pWorld)  /* -> the world: the environment, the sun */ \
    ENGINE_ADDRESS(pLayerSystem)  /* null: no layers yet */ \
    ENGINE_ADDRESS(pPipelineList)  /* -> the pipelines by their index */ \
    ENGINE_ADDRESS(pPrimitiveVertexArrays)  /* -> the primitive shapes' vertex arrays, and their meshes */ \
    ENGINE_ADDRESS(pPrimitiveMeshes) \
    ENGINE_ADDRESS(pBlitUnkA)  /* two objects the window copy is given */ \
    ENGINE_ADDRESS(pBlitUnkB) \
    ENGINE_ADDRESS(pSkyTableFill)   /* three floats */ \
    ENGINE_ADDRESS(pBlitOverlay)  /* -> what draws over the window copy, null: none */ \
    ENGINE_ADDRESS(pEmptyString) \
    ENGINE_ADDRESS(pDefaultCamera) \
    ENGINE_ADDRESS(pDefaultProjection) \
    ENGINE_ADDRESS(pLayerJobRun)            /* a layer job's own run, translated here */ \
    ENGINE_ADDRESS(pLayerBeginStep)         /* agl::lyr::Layer's own virtual functions, translated here */ \
    ENGINE_ADDRESS(pLayerBeginItem) \
    ENGINE_ADDRESS(pLayerEndItem) \
    ENGINE_ADDRESS(pLayerEndStep) \
    ENGINE_ADDRESS(pLayerPostDraw) \
    ENGINE_ADDRESS(pItemInvoke)             /* the 3D layer's draw item: its call, and the method it calls */ \
    ENGINE_ADDRESS(pItemDrawLayer3d) \
    ENGINE_ADDRESS(pConstantsBlockName)     /* the name of the block of those in the shaders */    \
    ENGINE_ADDRESS(pSystemConstants)        /* -> the constants a program may ask for */ \
    ENGINE_ADDRESS(pUniformBlockBindStage)  /* agl::UniformBlock's and agl::ShaderStorageBlock's */ \
    ENGINE_ADDRESS(pStorageBlockBindStage) \
    ENGINE_ADDRESS(pColorTargetUpdate)      /* agl::RenderTargetColor's view update, and the depth target's */ \
    ENGINE_ADDRESS(pColorTextureChanged)    /* their functions for another texture */ \
    ENGINE_ADDRESS(pDepthTextureChanged) \
    ENGINE_ADDRESS(pColorTargetVirtuals) \
    ENGINE_ADDRESS(pDepthTargetVirtuals) \
    ENGINE_ADDRESS(pUniformRing)            /* -> the ring of uniform memory */ \
    ENGINE_ADDRESS(pDepthTargetUpdate) \
    ENGINE_ADDRESS(pFrameCounter)           /* -> the engine's count of frames */ \
    ENGINE_ADDRESS(pDefaultClearValues) \
    ENGINE_ADDRESS(pTiledCache)             /* -> the tiled cache's settings */ \
    ENGINE_ADDRESS(pRenderBufferEnd)        /* agl::RenderBuffer's */ \
    ENGINE_ADDRESS(pDrawShapeItem)          /* a shape item's own draw, translated here */ \
    ENGINE_ADDRESS(pDrawInstancedItem)      /* the other shape items' draws, translated here, and the effects' */ \
    ENGINE_ADDRESS(pDrawDelegateItem) \
    ENGINE_ADDRESS(pDrawOwnerItem) \
    ENGINE_ADDRESS(pDrawEffectItem) \
    ENGINE_ADDRESS(pUnitShapeCount)         /* a unit's count of shapes */ \
    ENGINE_ADDRESS(pArenaSlots)             /* -> the threads' scratch memory */ \
    ENGINE_ADDRESS(pBlockAlignment)         /* agl::UniformBlock's */ \
    ENGINE_ADDRESS(pStorageBlockBarrier)    /* ... its barrier, and its barrier before it is read as arguments */ \
    ENGINE_ADDRESS(pStorageBlockFlush) \
    ENGINE_ADDRESS(pQueryTest)              /* an occlusion query's own functions, translated here */ \
    ENGINE_ADDRESS(pQueryProgram) \
    ENGINE_ADDRESS(pQueryDraw) \
    ENGINE_ADDRESS(pQueryBind) \
    ENGINE_ADDRESS(pFoliageObjectIsReady)   /* an object of the foliage's own functions: always, and nothing */ \
    ENGINE_ADDRESS(pFoliageObjectDispatch) \
    ENGINE_ADDRESS(pFoliageSystem) \
    ENGINE_ADDRESS(pFoliageStageType)       /* the type object of a stage's parameters (its class is the settings') */ \
    ENGINE_ADDRESS(pStorageBlockAlignment)  /* agl::ShaderStorageBlock's */ \
    ENGINE_ADDRESS(pBlockBindUniform)       /* ... and its bind of a stage, and the storage block's */ \
    ENGINE_ADDRESS(pBlockBindStorage) \
    ENGINE_ADDRESS(pNoBindingEntry)         /* the binding entry of a slot without a program */ \
    ENGINE_ADDRESS(pNoShapeDraw)        /* the class of a pass key's empty delegate */ \
    ENGINE_ADDRESS(pCubeQueryType)          /* the type object of what the cubes' capture asks the camera for */ \
    ENGINE_ADDRESS(pCubeQueryTypeVtable) \
    ENGINE_ADDRESS(pDeviceDepthScale)       /* of the projections */ \
    ENGINE_ADDRESS(pDeviceDepthOffset) \
    ENGINE_ADDRESS(pLightExposureType)      /* the type object of the light sums' settings */ \
    ENGINE_ADDRESS(pSettingsType)           /* the type object of the settings' class, and its class */ \
    ENGINE_ADDRESS(pSettingsTypeVtable) \
    ENGINE_ADDRESS(pBakeLightParamType)     /* the type object of the bake lights' settings */ \
    ENGINE_ADDRESS(pWaterSurfaceType)       /* the type object of the water surface's parameters */ \
    ENGINE_ADDRESS(pLayer3DType)            /* the type object of a display layer with a 3D view, and its class */ \
    ENGINE_ADDRESS(pLayer3DTypeVtable) \
    ENGINE_ADDRESS(pPerspectiveType)        /* and of a perspective projection */ \
    ENGINE_ADDRESS(pPerspectiveTypeVtable) \
    ENGINE_ADDRESS(pConsoleMode)            /* -> the mode the console runs in */ \
    ENGINE_ADDRESS(pGameFlags)              /* -> the game's named flags */ \
    ENGINE_ADDRESS(pStageHolder)            /* -> the object with the stage's demos */ \
    ENGINE_ADDRESS(pPictureSettings) \
    ENGINE_ADDRESS(pStageParamType)         /* the type object of a stage's parameters, and its class */ \
    ENGINE_ADDRESS(pStageParamTypeVtable) \
    ENGINE_ADDRESS(pStageOwner)             /* -> the object with the stage's parameters */ \
    ENGINE_ADDRESS(pNamedFlags)             /* -> the flags by name */ \
    ENGINE_ADDRESS(pHeightMapFlags)         /* -> the object whose flags take the upper height map layer */ \
    ENGINE_ADDRESS(pReleaseQueue)           /* -> the queue of resources to release */ \
    ENGINE_ADDRESS(pRenderSizeType)         /* the type objects of the resolution's parameters */ \
    ENGINE_ADDRESS(pBaseResolutionType) \
    ENGINE_ADDRESS(pResolutionModesType) \
    ENGINE_ADDRESS(pResolutionSetType) \
    ENGINE_ADDRESS(pResolutionLevelType) \
    ENGINE_ADDRESS(pLodParamType)           /* and of the level of detail's */ \
    ENGINE_ADDRESS(pFrameTimer)             /* -> the frame's time steps */ \
    ENGINE_ADDRESS(pThreadSystem)           /* -> the job threads */ \
    ENGINE_ADDRESS(pThreadRegistry)         /* -> an object with the slot of a thread's object */ \
    ENGINE_ADDRESS(pSceneStorage)           /* -> a storage block the culling reads */ \
    ENGINE_ADDRESS(pEmptyDelegateVirtuals)  /* of a delegate that does nothing */ \
    ENGINE_ADDRESS(pFirstLevelBorder)       /* a color */ \
    ENGINE_ADDRESS(pSystemPrograms)         /* -> the system's own programs */ \
    ENGINE_ADDRESS(pSystemTextures)         /* -> the system's own textures */

// The same for data at an address of its own
#define ENGINE_OBJECT_LIST(ENGINE_ADDRESS) \
    ENGINE_ADDRESS(pEmptyViewCamera)     /* a camera and a projection for views without their own */ \
    ENGINE_ADDRESS(pEmptyViewProjection) \
    ENGINE_ADDRESS(pPipelineListeners)  /* the lists of who listens to the pipeline's calls, five */ \
    ENGINE_ADDRESS(pFoliageLodBands)     /* the three LOD bands */ \
    ENGINE_ADDRESS(pGpuTimeSource)       /* -> the object with the GPU's time */ \
    ENGINE_ADDRESS(pDebugMemberShapeDraw)   /* the same, of the debug passes */ \
    ENGINE_ADDRESS(pMemberShapeDraw)     /* the functions of a pass key's delegate that calls a member */ \
    ENGINE_ADDRESS(pCubeFilterVirtuals)  /* the cube filter's functions, translated here */ \
    ENGINE_ADDRESS(pCaptureAllocatorVirtuals)   /* the functions of the object that makes a UI capture's texture */ \
    ENGINE_ADDRESS(pCaptureFormatsVirtuals)     /* the same of the one that gives its format */ \
    ENGINE_ADDRESS(pNvnFormats)          /* NVN's number of agl's formats */ \
    ENGINE_ADDRESS(pFormatInfos) \
    ENGINE_ADDRESS(pSampleClassOffsets)  /* by the samples, from 2 on */ \
    ENGINE_ADDRESS(pFormatSwizzles)      /* the components of agl's texture formats */ \
    ENGINE_ADDRESS(pGraphicsDepthMode)   /* a word */ \
    ENGINE_ADDRESS(pCoreSlot)            /* a word: the slot of a thread's core */ \
    ENGINE_ADDRESS(pFogHistorySource)    /* -> the object that can switch the fog's history off */ \
    ENGINE_ADDRESS(pFogModeSource)       /* -> the object with the fog's mode */ \
    ENGINE_ADDRESS(pLayerVirtuals)       /* agl::lyr::Layer's virtual functions */ \
    ENGINE_ADDRESS(pLayer3DVirtuals)     /* the 3D layer's */ \
    ENGINE_ADDRESS(pEnvTypeDirectionalLight)    /* the classes of environment objects, and their indices in an object set */ \
    ENGINE_ADDRESS(pEnvTypeAmbientLight) \
    ENGINE_ADDRESS(pEnvTypeHemisphereLight) \
    ENGINE_ADDRESS(pEnvTypeFog) \
    ENGINE_ADDRESS(pEnvIndexDirectionalLight) \
    ENGINE_ADDRESS(pEnvIndexAmbientLight) \
    ENGINE_ADDRESS(pEnvIndexHemisphereLight) \
    ENGINE_ADDRESS(pEnvIndexFog) \
    ENGINE_ADDRESS(pShadowEntryKind)     /* -> the kind of shadow whose maps the views take */ \
    ENGINE_ADDRESS(pSharedLocations)     /* five words: the locations programs share */ \
    ENGINE_ADDRESS(pPipelineManager)     /* -> the render pipelines' manager */ \
    ENGINE_ADDRESS(pCameraLayers)        /* -> the table of the cameras' layers */ \
    ENGINE_ADDRESS(pProbeAddresses)      /* -> a storage block: where the baked probes' buffers are */ \
    ENGINE_ADDRESS(pLayerRenderer)       /* -> the object with the frame's layer jobs */ \
    ENGINE_ADDRESS(pVfxManager)          /* -> the effects' manager */ \
    ENGINE_ADDRESS(pVfxDefaults)         /* gsys' numbers for effects */ \
    ENGINE_ADDRESS(pVfxParticleResource) /* the functions of the effects' resources, by their kind */ \
    ENGINE_ADDRESS(pVfxStripeAResource) \
    ENGINE_ADDRESS(pVfxAllocatorVirtuals) /* a LinearAllocator's functions */ \
    ENGINE_ADDRESS(pVfxStripeBResource) \
    ENGINE_ADDRESS(pVfxStripeCResource) \
    ENGINE_ADDRESS(pVfxSceneColorResource) \
    ENGINE_ADDRESS(pVfxVolumeResource) \
    ENGINE_ADDRESS(pComputeListNames)    /* by the kind of job */ \
    ENGINE_ADDRESS(pScaledDrawPrograms)  /* -> the object with the programs of DrawScaledTexture */ \
    ENGINE_ADDRESS(pCubeFaceBasis)       /* three rows of three, for each face */ \
    ENGINE_ADDRESS(pPrimitiveTextures)   /* -> the primitive textures */
