#pragma once

#include <stdint.h>

// What the translated code still runs in the game, one line each: ENGINE_CALL(result, name, parameters). The list shrinks
// as functions are translated. The game's executable fills the table (games/oot/patches/frame_spine.c). Read as C and C++

// Functions of the game not translated yet, named as in the game's labels
#define ENGINE_FUNCTION_LIST(ENGINE_CALL) \
    ENGINE_CALL(void, pass_compute_242, (void* pPipeline, void* pHolder, int32_t view, uint32_t arg)) \
    ENGINE_CALL(void, pass_static_shadow_depth, (void* pShadow, void* pHolder)) \
    ENGINE_CALL(void, pass_job_caller, (void* pView, void* pHolder, int32_t pass)) \
    ENGINE_CALL(void, pass_static_shadow_end, (void* pShadow, void* pHolder)) \
    ENGINE_CALL(void, pass_decal_ao, (void* pDecals, void* pHolder)) \
    ENGINE_CALL(void, cull_geometry_draw_view, (void* pGeometry, void* pHolder, void* pView)) \
    ENGINE_CALL(void, pass_env_cube_capture_gate, (void* pProbes, void* pHolder, void* pView)) \
    ENGINE_CALL(void, probe_objects_draw, (void* pObject, void* pHolder, uint32_t viewSlot, uint32_t isProbeView)) \
    ENGINE_CALL(void, pass_opaque_xlu, (void* pPipeline, void* pStep, int32_t view)) \
    ENGINE_CALL(void, layer_scene_layers, (void* pPipeline, void* pStep, int32_t view)) \
    ENGINE_CALL(void, layer_post_effects, (void* pPipeline, void* pStep, int32_t view)) \
    ENGINE_CALL(void, layer_step_kind9, (void* pPipeline, void* pStep, int32_t view)) \
    ENGINE_CALL(void, pass_rt_setup, (void* pBuffer, void* pHolder, void* pViewport, uint32_t unk, uint32_t flags, void* pValues)) \
    ENGINE_CALL(void, job_gpu_sync, (void* pJobs, void* pHolder, uint32_t kind, int32_t list, uint32_t isWaited)) \
    ENGINE_CALL(void, dta_free, (void* pAllocator, void* pTexture)) \
    ENGINE_CALL(void, view_turn_copy, (void* pTurns, void* pHolder, uint32_t view, void* pBuffer, void* pViewport)) \
    ENGINE_CALL(void, debug_view_write, (void* pObject, void* pView, void* pConfig)) \
    ENGINE_CALL(void, debug_view_flip, (void* pObject, void* pView)) \
    ENGINE_CALL(void, draw_holder_finish, (void* pHolder)) \
    ENGINE_CALL(void, layer_debug_draw, (void* pLayer, void* pStep)) \
    ENGINE_CALL(void, layer_dither_draw, (void* pObject, void* pHolder, uint32_t unk, void* pBuffer, void* pViewport)) \
    ENGINE_CALL(void, layer_capture_draw, (void* pObject, void* pHolder, void* pBuffer, void* pViewport)) \
    ENGINE_CALL(void, program_resolve, (void* pProgram, uint32_t dirty)) \
    ENGINE_CALL(void, texture_sampler_update, (void* pSampler, uint32_t dirty)) \
    ENGINE_CALL(void, dta_check_leaks, (void* pAllocator)) \
    ENGINE_CALL(void, profiler_begin, (void* pProfiler, void* pName, uint32_t color))

// Virtual functions of the game's classes: the code pointer from the object's table first
#define ENGINE_VIRTUAL_LIST(ENGINE_CALL) \
    ENGINE_CALL(uint32_t, layer_step_count, (void* pCode, void* pLayer)) \
    ENGINE_CALL(uint64_t, layer_step_name, (void* pCode, void* pLayer, int32_t step)) \
    ENGINE_CALL(uint32_t, layer_step_test, (void* pCode, void* pLayer, int32_t step)) \
    ENGINE_CALL(uint32_t, layer_keeps_target, (void* pCode, void* pLayer)) \
    ENGINE_CALL(void, layer_step_event, (void* pCode, void* pLayer, void* pStep)) \
    ENGINE_CALL(void, layer_item_event, (void* pCode, void* pLayer, void* pStep, void* pItem)) \
    ENGINE_CALL(void, layer_item_draw, (void* pCode, void* pObject, void* pStep)) \
    ENGINE_CALL(void, block_bind_stage, (void* pCode, const void* pBlock, void* pCmd, uint32_t stage, int32_t slot, uint64_t address, uint64_t size)) \
    ENGINE_CALL(void, render_buffer_begin, (void* pCode, void* pBuffer, void* pHolder)) \
    ENGINE_CALL(void, render_buffer_end, (void* pCode, void* pBuffer, void* pHolder)) \
    ENGINE_CALL(void, profiler_end, (void* pCode, void* pProfiler, uint32_t core)) \
    ENGINE_CALL(void, work_item_camera, (void* pCode, void* pItem, void* pView)) \
    ENGINE_CALL(void, listener_view_event, (void* pCode, void* pListener, uint32_t event, void* pPipeline, void* pView)) \
    ENGINE_CALL(void, listener_step, (void* pCode, void* pListener, void* pHolder, uint32_t phase, void* pPipeline, void* pView)) \
    ENGINE_CALL(void, listener_camera_written, (void* pCode, void* pListener, void* pView, void* pPipeline)) \
    ENGINE_CALL(uint32_t, block_alignment, (void* pCode, const void* pBlock))

// The operating system's calls, and what the renderer wants to be told
#define ENGINE_SYSTEM_LIST(ENGINE_CALL) \
    ENGINE_CALL(void, lock_mutex, (void* pMutex)) \
    ENGINE_CALL(void, unlock_mutex, (void* pMutex)) \
    ENGINE_CALL(void, yield_thread, (void)) \
    ENGINE_CALL(uint32_t, worker_index, (void)) \
    ENGINE_CALL(void, name_layer_list, (void)) \
    ENGINE_CALL(void, adjust_viewport, (int32_t* pX, int32_t* pY, uint32_t* pWidth, uint32_t* pHeight)) \
    ENGINE_CALL(void, count_step, (int32_t step)) \
    ENGINE_CALL(void, fatal, (const char* pMessage))

// Addresses in the game's image that its global offset table holds, one a line (games/oot/patches/spine_addresses.h: where)
#define ENGINE_ADDRESS_LIST(ENGINE_ADDRESS) \
    ENGINE_ADDRESS(pGraphicsDevice)         /* -> the graphics device */ \
    ENGINE_ADDRESS(pRenderManager)          /* -> the manager of the recorders and fences */ \
    ENGINE_ADDRESS(pRecordOptions)          /* -> an object whose +0x8 bit 5 sets the memory callback */ \
    ENGINE_ADDRESS(pMemoryCallback)         /* the callback itself */ \
    ENGINE_ADDRESS(pInlineCommands)         /* a word: not 0: the engine's inlined NVN code runs */ \
    ENGINE_ADDRESS(pHolderVtable)           /* the draw holder's */ \
    ENGINE_ADDRESS(pHolderBaseVtable) \
    ENGINE_ADDRESS(pViewportVtable) \
    ENGINE_ADDRESS(pDynamicTextures)        /* -> the dynamic texture allocator */ \
    ENGINE_ADDRESS(pViewportMode)           /* a word */ \
    ENGINE_ADDRESS(pProfiler)               /* -> the profiler, null: none */ \
    ENGINE_ADDRESS(pEmptyString) \
    ENGINE_ADDRESS(pDefaultCamera) \
    ENGINE_ADDRESS(pDefaultProjection) \
    ENGINE_ADDRESS(pLayerBeginStep)         /* agl::lyr::Layer's own virtual functions, translated here */ \
    ENGINE_ADDRESS(pLayerBeginItem) \
    ENGINE_ADDRESS(pLayerEndItem) \
    ENGINE_ADDRESS(pLayerEndStep) \
    ENGINE_ADDRESS(pLayerPostDraw) \
    ENGINE_ADDRESS(pItemInvoke)             /* the 3D layer's draw item: its call, and the method it calls */ \
    ENGINE_ADDRESS(pItemDrawLayer3d) \
    ENGINE_ADDRESS(pSystemConstants)        /* -> the constants a program may ask for */ \
    ENGINE_ADDRESS(pUniformBlockBindStage)  /* agl::UniformBlock's and agl::ShaderStorageBlock's */ \
    ENGINE_ADDRESS(pStorageBlockBindStage) \
    ENGINE_ADDRESS(pRenderBufferEnd)        /* agl::RenderBuffer's */ \
    ENGINE_ADDRESS(pBlockAlignment)         /* agl::UniformBlock's */

// The same for data at an address of its own
#define ENGINE_OBJECT_LIST(ENGINE_ADDRESS) \
    ENGINE_ADDRESS(pGraphicsDepthMode)   /* a word */
