/* The game's names for its image (runtime/patch.h; docs/patches.md, "Name the image"): data at fixed addresses
   (IMAGE_DATA) and lifted functions (IMAGE_FN). The
   lift reads this file (game.toml image_symbols) and defines each name at its address; C and C++ include it. One
   declaration a name, at file scope: no include guard (#pragma once), no #if. */
#pragma once
#include <stdint.h>
#include "patch.h"

/* agl::UniformBlock's vtable +0x28 (the alignment, 0x100), as the blocks' vtables hold it */
IMAGE_FN(0x8002a580, f_ubo_alignment_get);

/* ---- data */
IMAGE_DATA(0x84ea42a8, uint64_t, g_oot_gamedata);       /* GameData (games/oot/patches/oot_probes.c; its GOT slot 0x84c9e180) */
IMAGE_DATA(0x84e9eab0, uint64_t, g_oot_world);          /* the world manager: +0x510 its clock (oot_scenario.c; its GOT slot 0x84c9e898) */
IMAGE_DATA(0x84e98e28, uint64_t, g_oot_player_status);  /* the pouch and PlayerStatus manager (oot_scenario.c; its GOT slot 0x84c9e0d0) */
IMAGE_DATA(0x84c54f10, const uint64_t[], g_cct_vtbl);         /* a character controller's: +0xe8 phys_cct_change_position (oot_scenario.c) */
IMAGE_DATA(0x84994b20, const uint64_t[], g_event_link_vtbl);  /* an event request's actor link's, as SeqOneShotRequestEvent resets it (oot_scenario.c) */
IMAGE_DATA(0x84e9cfa8, struct GameUiSingleton *, g_ui_singleton);   /* the UI singleton (hrhost/game_options.h, +0x500 the option table; GOT slot 0x84c9e2a8) */
IMAGE_DATA(0x84ea2780, uint64_t, g_render_job_lists);   /* the frame's render-job lists (diag_trace.c: +0x30 count, +0x38 the lists; GOT slot 0x84ca9cc0) */
IMAGE_DATA(0x84e9f7ac, uint32_t, g_worker_tls_slot);    /* the TLS slot of the engine's worker index (frame_spine.c) */
IMAGE_DATA(0x84ea17e8, uint8_t[], g_texture_data_mgr);  /* the agl::TextureDataMgr* (hooks.c: its +0x338 its Replace thread's work pending; GOT slot 0x84ca9bf0) */
IMAGE_DATA(0x83f0ffb0, const float[4], hr_pTeraBakeZeros);     /* (0, 0, 0, 0): tera_programs_bake_c's first layer's constant (tera_DrawTargets.cpp) */
IMAGE_DATA(0x83f28e30, const float[4], hr_pTeraBakeOnes);      /* (1, 1, 1, 1): its second layer's */
IMAGE_FN(0x81502390, f_ndsr_texture_register_cb);   /* an NDSR network's texture callbacks, held in its programs (gsys_SmaaSetup.cpp) */
IMAGE_FN(0x815023b0, f_ndsr_texture_release_cb);
IMAGE_DATA(0x83e7fcd8, const uint32_t[3], g_ndsr_kinds);           /* a network's kind by its byte +0x997 >> 4 (ndsr.c) */
IMAGE_DATA(0x83dc7779, const char[12], g_str_t_option);   /* "T_Option_00" (hrhost/game_options.cpp) */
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
IMAGE_FN(0x801e9390, f_shape_item_submesh_count);   /* diag_trace.c: a vtable +0x30 (GOT slot 0x84cb5d60) */
IMAGE_FN(0x83607670, f_shape_item_part_box_get);    /* diag_trace.c: vtable 0x84c29760's +0x38 */

/* ---- the game's globals */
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

/* ---- functions that hrhost calls (hrhost/game_*.cpp) */

/* ---- engine slots and objects (libs/include/engine/engine_CallList.h) ---- */
IMAGE_ALIAS(0x84eb7dd8, gsys::s_pFoliageLodSwitch);
IMAGE_ALIAS(0x84e9eab0, gsys::s_pFoliageWindManager);
IMAGE_ALIAS(0x84e8c7a8, gsys::s_pFoliageEnvValues);
IMAGE_DATA(0x84eb19e0, void *, hr_pCameraManager);
IMAGE_ALIAS(0x84eb19e0, gsys::s_pCameraManager);
IMAGE_ALIAS(0x84e9f778, agl::record::s_pDebugFont);   /* the font set in place of the default (GOT slot 0x84cb4d30) */
IMAGE_ALIAS(0x84e9f338, agl::record::s_pDefaultDebugFont);   /* the default debug font (GOT slot 0x84cb4848) */
IMAGE_ALIAS(0x84eb1888, game::s_pActorJudgeHolder);   /* the holder of the placements' judge (GOT slot 0x84c9f3e0) */
IMAGE_ALIAS(0x84eb1940, game::s_pPlacementManager);   /* the placements' manager, PlacementMgr (GOT slot 0x84c9e238) */
IMAGE_ALIAS(0x84eb8490, game::s_pPreActorEffectLinks);   /* the effect link manager: the pre-actor update's observer at +0x160 */
IMAGE_ALIAS(0x84c28828, engine::pSetupAllocContextVtable);   /* gsys::SetupAllocContext's (GOT slot 0x84ca15a8 holds 0x84c28818) */
IMAGE_ALIAS(0x84eb1950, game::s_pBakeSystem);   /* the bake system: +0x120 the instances' bake row (GOT slot 0x84ca75f0) */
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
IMAGE_ALIAS(0x84e9fc58, agl::detail::s_pMemoryPoolHeapMgr);   /* the gsys GPU heap's pools' owner* (GOT slot 0x84cb4f90): the pools' serial at +0x48 */
IMAGE_ALIAS(0x84c17248, engine::pHolderBaseVtable);
IMAGE_ALIAS(0x84c17108, engine::pGraphicsDeviceVtable);
IMAGE_ALIAS(0x84c171f8, engine::pGraphicsDelegateVtable);
IMAGE_FN(0x834905e0, f_gfx_device_delegate_nothing);   /* engine::addresses.pGraphicsDeviceNoOp */
IMAGE_FN(0x834907f0, f_primary_memory_callback);   /* engine::addresses.pPrimaryMemoryCallback */
IMAGE_ALIAS(0x84e9f380, agl::s_pFrameworkName);   /* the framework's name sead_device_queue_pools keeps */
IMAGE_ALIAS(0x84c17068, engine::pWindowFrameBufferVtable);
IMAGE_ALIAS(0x84d66f00, engine::pNvnProcSlots);   /* pfn_nvnDeviceBuilderSetDefaults, the first of 735 */
IMAGE_FN(0x80058cd0, f_nv_graphics_allocate);   /* engine::addresses.pGraphicsAllocate */
IMAGE_FN(0x80709560, f_nv_graphics_free);   /* engine::addresses.pGraphicsFree */
IMAGE_FN(0x8348c540, f_nv_graphics_reallocate);   /* engine::addresses.pGraphicsReallocate */
IMAGE_FN(0x8348c570, f_nv_devtools_allocate);   /* engine::addresses.pDevtoolsAllocate */
IMAGE_FN(0x8348c590, f_nv_devtools_free);   /* engine::addresses.pDevtoolsFree */
IMAGE_FN(0x8348c5a0, f_nv_devtools_reallocate);   /* engine::addresses.pDevtoolsReallocate */
IMAGE_FN(0x800ae150, f_frame_present_thread_proc);   /* engine::addresses.pPresentThreadMethod */
IMAGE_ALIAS(0x84c16950, engine::pPresentDelegateVtable);
IMAGE_FN(0x83490600, f_nvn_debug_callback);   /* engine::addresses.pNvnDebugCallback */
IMAGE_ALIAS(0x84c1afe0, engine::pDriverQueuesVtable);   /* slot 0 driver_queues_destruct */
IMAGE_ALIAS(0x84c1ae88, engine::pCopyListVtable);   /* the render manager's copy list */
IMAGE_ALIAS(0x84c1ae50, engine::pOwnControlListVtable);   /* a command list with its own control memory (GOT slot 0x84cb4fe8) */
IMAGE_ALIAS(0x83de2628, engine::pUntitledName);           /* "untitled": that list's name */
IMAGE_ALIAS(0x84baa208, engine::pViewportVtable);
IMAGE_ALIAS(0x84c1ff88, engine::pRenderBufferVtable);
IMAGE_ALIAS(0x84c1ffe0, engine::pColorTargetVtable);
IMAGE_DATA(0x84ea1dc0, void *, hr_pAglPrograms);
IMAGE_ALIAS(0x83f28798, engine::pClearColor);
IMAGE_DATA(0x84ea1b80, void *, hr_pDynamicTextures);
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
IMAGE_DATA(0x84eb0cf8, void *, hr_pDrawGlobals);
IMAGE_DATA(0x84eb0920, uint8_t[], hr_pTerrainDescriptor);
IMAGE_DATA(0x84e97e68, void *, hr_pTerrainManager);
IMAGE_DATA(0x84e5e258, void *, hr_pWorld);    /* +0x1e8 the scene (docs/graphics/fluid.md, sky.md: [[g_84c9e740]+0x1e8]; 0x84c9e740 is its GOT slot) */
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
IMAGE_ALIAS(0x83dfcc22, engine::pUnloadJobName);          /* "Unload" (resource_mgr_submit_unloads) */
IMAGE_ALIAS(0x83d88ff5, engine::pUnloadForSyncJobName);   /* "Unload(ForSync)" (job_release_handle) */
IMAGE_ALIAS(0x83cfc9e5, engine::pLoadForSyncJobName);     /* "Load(ForSync)" (resource_mgr_request) */
IMAGE_ALIAS(0x83defa53, engine::pClearCacheJobName);      /* "ClearCache" (resource_unit_queue_release) */
IMAGE_ALIAS(0x83e09a72, engine::pClearCachesJobName);     /* "ClearCaches" (resource_mgr_allocate_unit) */
IMAGE_ALIAS(0x84ea1c80, engine::pDefaultCamera);
IMAGE_ALIAS(0x84ea1bd0, engine::pDefaultProjection);
IMAGE_DATA(0x84cb5c28, void *, hr_pItemDrawLayer3d);
IMAGE_ALIAS(0x83cfc411, engine::pConstantsBlockName);
IMAGE_DATA(0x84ea1888, void *, hr_pSystemConstants);
IMAGE_ALIAS(0x84c1ffe0, engine::pColorTargetVirtuals);
IMAGE_ALIAS(0x84c20010, engine::pDepthTargetVirtuals);
IMAGE_DATA(0x84ea1470, void *, hr_pUniformRing);
IMAGE_DATA(0x84e9fc78, void *, hr_pFrameCounter);
IMAGE_DATA(0x84ea17f0, uint8_t[], hr_pDefaultClearValues);
IMAGE_DATA(0x84caa498, void *, hr_pEffectsNoCallback);
IMAGE_DATA(0x84caa4a0, void *, hr_pEffectsWait);
IMAGE_DATA(0x84ca3008, void *, hr_pDrawFoliageShape);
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
IMAGE_ALIAS(0x84e42540, gsys::s_pFoliageSystem);
IMAGE_ALIAS(0x84e42310, gsys::s_pFoliageUndergrowthListType);   /* the foliage's ResShootLeafUndergrowthList type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e423a0, gsys::s_pFoliageStoneListType);   /* the foliage's ResStoneList type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e42068, gsys::s_pFoliageMossListType);   /* the foliage's ResMossList type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e424f0, gsys::s_pFoliageTurfListType);   /* the foliage's ResTurfList type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e41f20, gsys::s_pFoliageForestListType);   /* the foliage's ResForestList type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e422c8, gsys::s_pFoliageDefaultLeafType);   /* the foliage's a ResShootLeafUndergrowth type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e42358, gsys::s_pFoliageStoneType);   /* the foliage's a ResStone type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e42020, gsys::s_pFoliageMossType);   /* the foliage's a ResMoss type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e42498, gsys::s_pFoliageTurfType);   /* the foliage's a ResTurf type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e41ec8, gsys::s_pFoliageTexSetType);   /* the foliage's a ResForest type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e420b0, gsys::s_pFoliageBranchNodeTreeType);   /* the foliage's ResNodeTreeShootBranch type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e420f8, gsys::s_pFoliageLeafNodeTreeType);   /* the foliage's ResNodeTreeShootLeaf type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e42218, gsys::s_pFoliageShootBranchType);   /* the foliage's ResShootBranch type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e42270, gsys::s_pFoliageShootLeafType);   /* the foliage's ResShootLeaf type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e41e08, gsys::s_pFoliageFlowerType);   /* the foliage's ResFlower type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e421d0, gsys::s_pFoliageLeafShapeType);   /* the foliage's ResShootLeafShape type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e42188, gsys::s_pFoliageBranchShapeType);   /* the foliage's ResShootBranchShape type object (vegetation_res_lists_load) */
IMAGE_ALIAS(0x84e42140, gsys::s_pFoliageShapeParamType);   /* the foliage's ShapeParamEx type object (its parent getter f_82c108c0; GOT slot 0x84ca3338) */
IMAGE_ALIAS(0x84e41fd8, gsys::s_pFoliageModColorType);   /* the foliage's ResModColor type object (vegetation_shoot_param_register; GOT slot 0x84ca32e8) */
IMAGE_ALIAS(0x84e41ed8, gsys::s_pFoliageTextureType);   /* the foliage's texture set texture type object (its parent getter f_82c0d1a0; GOT slot 0x84ca32a8) */
IMAGE_ALIAS(0x84e41ca0, gsys::s_pFoliageTexArrayType);   /* the foliage's ResTexArray type object (its parent getter f_82c04f10; GOT slot 0x84ca31a0) */
IMAGE_ALIAS(0x84e41e60, engine::pFoliageStageType);
IMAGE_DATA(0x84ea2758, uint8_t[], hr_pNoBindingEntry);
IMAGE_ALIAS(0x84df43d0, engine::pCubeQueryType);
/* the terrain drawer unit's type object and its vtable (tera_scene_view_refresh's cast; GOT slots 0x84cac558, 0x84cac568) */
IMAGE_ALIAS(0x84e97e90, engine::pTeraDrawerUnitType);
/* the model unit's type object (model_unit_type_cast, cull_cpu_shapes) and its base's, each with the vtable it is made of */
IMAGE_ALIAS(0x84e41c70, engine::pModelUnitType);
IMAGE_ALIAS(0x84b41d80, engine::pModelUnitTypeVtable);
IMAGE_ALIAS(0x84e41c80, engine::pModelUnitBaseType);
IMAGE_ALIAS(0x849946e0, engine::pModelUnitBaseTypeVtable);
/* nn::g3d's play policies, an animation frame's curves (g3d_play_policy_onetime, g3d_play_policy_loop) */
IMAGE_ALIAS(0x814fb980, nn::g3d::s_PlayPolicyOnetime);
IMAGE_ALIAS(0x814fb9a0, nn::g3d::s_PlayPolicyLoop);
IMAGE_ALIAS(0x84bfbe30, engine::pTeraDrawerUnitTypeVtable);
IMAGE_ALIAS(0x849a5638, engine::pCubeQueryTypeVtable);
IMAGE_ALIAS(0x84ea1d38, engine::pViewBlockOwnerType);         /* the type object shape_item_view_blocks_write casts its owner to (GOT slot 0x84cb5990) */
IMAGE_ALIAS(0x84c234f0, engine::pViewBlockOwnerTypeVtable);   /* its table (the static holds 0x84c23500) */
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
IMAGE_DATA(0x84eb4840, void *, hr_pEventManager);    /* the event manager: +0x68 the demos (oot_probes.c; its GOT slot 0x84c9e090) */
IMAGE_ALIAS(0x84eb4840, gsys::s_pEnvEvent);
IMAGE_DATA(0x84ea2a68, void *, hr_pPictureSettings);
IMAGE_ALIAS(0x84df44c0, engine::pStageParamType);
IMAGE_ALIAS(0x849a5ba0, engine::pStageParamTypeVtable);
IMAGE_ALIAS(0x84e49d50, engine::pActorModelParamType);
IMAGE_ALIAS(0x84e4b0b0, engine::pActorAppearanceParamType);   /* GOT slot 0x84ca6270 (actor_model_calc) */
IMAGE_ALIAS(0x84eb1920, game::s_pGameFrame);   /* the game's frame counter's object (GOT slot 0x84ca40d0) */
IMAGE_ALIAS(0x84994a68, engine::pActorModelParamTypeVtable);
IMAGE_ALIAS(0x84e40c08, game::s_pActorFadeGameState);
IMAGE_ALIAS(0x84e3f7a8, game::pActorModelLinkType);   /* the model units' step: the cast of the unit's model link */
IMAGE_ALIAS(0x84b301a0, game::pActorModelLinkTypeVtable);
IMAGE_ALIAS(0x84e293b8, game::pActorQueryBoundsType);   /* the model units' step: the cast of the query block */
IMAGE_ALIAS(0x84aaae20, game::pActorQueryBoundsTypeVtable);
IMAGE_ALIAS(0x84eb4840, game::s_pEventManager);
IMAGE_ALIAS(0x84e5e258, game::s_pActorFadeWorld);
IMAGE_ALIAS(0x84eb2d00, engine::pActorModelGroupParamType);
IMAGE_ALIAS(0x84e41cc0, engine::pActorModelResourceType);
IMAGE_ALIAS(0x84b38c28, engine::pActorModelResourceTypeVtable);
IMAGE_ALIAS(0x84eb1888, game::s_pActorModelGpuHeapHolder);
IMAGE_ALIAS(0x84c823c8, game::pActorModelBoneRecordVtable);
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
IMAGE_DATA(0x84eb4b20, void *, hr_pFrameTimer);    /* the frame timer; +0x20 holds the 7 task rings (oot_probes.c; its GOT slot 0x84c9e890) */
IMAGE_ALIAS(0x84eb4b20, gsys::s_pFrameTimer);
IMAGE_ALIAS(0x84eb0d90, gsys::s_pThreadSystem);
IMAGE_ALIAS(0x84e9f668, gsys::s_pThreadRegistry);
IMAGE_ALIAS(0x84e9f498, sead::s_pHeapMgr);            /* sead::HeapMgr's instance (GOT slot 0x84c9dff0) */
IMAGE_ALIAS(0x84e9f400, sead::s_TaskHeapCount);       /* how many heaps a task has (sead's HeapArray's) */
IMAGE_ALIAS(0x84e9f248, sead::s_pFileDeviceMgr);      /* sead::FileDeviceMgr's instance (GOT slot 0x84ca3188) */
IMAGE_ALIAS(0x84b3fda8, sead::pFileHandleVtable);     /* sead::FileHandle's table (GOT slot 0x84ca2d18) */
IMAGE_ALIAS(0x83f39014, sead::cSinCosTable);          /* sead::Mathf's sine table (GOT slot 0x84c9efd8) */
IMAGE_DATA(0x84eb0f80, void *, hr_pSceneStorage);
IMAGE_ALIAS(0x84eb0f80, gsys::s_pProbeManager);       /* the probes' module (GOT slot 0x84ca0fa8) */
IMAGE_ALIAS(0x84eb0f20, gsys::s_pLightProbeStorage);  /* the scene's probe storage, f_80c5c450's (GOT slot 0x84cd92d8) */
IMAGE_ALIAS(0x83f1edd8, engine::pFirstLevelBorder);
IMAGE_DATA(0x84ea2840, void *, hr_pSystemPrograms);
IMAGE_DATA(0x84ea1ba8, void *, hr_pSystemTextures);
IMAGE_DATA(0x84e9f2b0, void *, hr_pDrawTreeTag);
IMAGE_ALIAS(0x84e9f320, agl::s_FrameMeter);           /* a sead singleton the frame body reads (GOT slot 0x84cb4840) */
IMAGE_ALIAS(0x84e415f0, agl::s_TickFrequency);        /* the tick frequency's static, and its guard */
IMAGE_ALIAS(0x84e415f8, agl::s_TickFrequencyGuard);
IMAGE_ALIAS(0x84d61fc8, agl::s_GlobalStep);           /* the global step frame_global_step stores */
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
IMAGE_ALIAS(0x84ea1dd0, engine::pGpuTimes);
IMAGE_FN(0x836cf230, f_perf_item_draw);   /* engine::addresses.pGpuTimesItemDraw: the "Perf" layer item's method */
IMAGE_FN(0x80527e90, f_submit_waiting_and_handle);   /* engine::addresses.pFrameSubmit: the frame's submit delegate's function */
IMAGE_ALIAS(0x84c36b98, engine::pPerfItemDelegateVtable);   /* the "Perf" layer item's delegate's (slot 0 dynres_gpu_timestamps) */
IMAGE_ALIAS(0x84c226e0, engine::pLayerItemVtable);   /* agl::lyr::LayerItem's (GOT slot 0x84cac520 holds 0x84c226d0) */
IMAGE_ALIAS(0x84c228c8, engine::pLayerRendererArgVtable);   /* agl::lyr::LayerRenderer::InitArg's (GOT slot 0x84cb5858 holds 0x84c228b8) */
IMAGE_ALIAS(0x84c36b48, engine::pFrameSubmitDelegateVtable);   /* vt_frame_submit_delegate (the frame's +0x250) */
IMAGE_ALIAS(0x84e9f680, engine::pControllerMgr);   /* sead::ControllerMgr's instance* (GOT slot 0x84ca1b48) */
IMAGE_ALIAS(0x836cfac0, engine::pEmptyItemMethod);
IMAGE_ALIAS(0x84c85aa0, engine::pMovieRendererVtable);
IMAGE_ALIAS(0x84baa028, engine::pGpuMemBlockVirtuals);  /* agl's GPU memory block's table ([GOT 0x84ca9c98] + 0x10: gpu_mem_block_new, f_80521e20, gpu_calc_block_create) */
IMAGE_ALIAS(0x84baa038, engine::pGpuMemBlockVtable);    /* an empty layer item method, which the item's delegate skips */
IMAGE_ALIAS(0x84c21b78, engine::pVertexBufferVirtuals);  /* agl_vertex_buffer_destruct's table */
IMAGE_ALIAS(0x84c21b98, engine::pIndexStreamVirtuals);   /* agl_index_stream_destruct's table */
IMAGE_ALIAS(0x84c20228, engine::pVertexArrayVirtuals);    /* agl_vertex_array_destruct's table */
IMAGE_ALIAS(0x84c22b88, engine::pOcclusionQueryVirtuals); /* agl_occlusion_query_destruct's table */
IMAGE_ALIAS(0x84c22d28, engine::pOcclusionQueryMemoryVirtuals); /* the reports' block's table (occlusion_query_alloc) */
IMAGE_ALIAS(0x83e246b4, engine::pOcclusionQueryName);   /* "agl::cull::OcclusionQuery" (occlusion_query_alloc) */
IMAGE_ALIAS(0x84d64548, gsys::s_UnitScale);           /* the world's unit scale (1; the system task's prepare sets it) */
IMAGE_ALIAS(0x84ea2998, gsys::s_pArenaSlots);           /* the arenas' slots (cull_arena_commit, the render jobs' scratch; GOT slot 0x84cb5a10) */
IMAGE_ALIAS(0x84ea2cd0, gsys::s_OwnerlessDistanceRule);  /* 1: an instance with no LOD owner takes its LOD from its view depth (the instance culls' LOD choice) */
IMAGE_ALIAS(0x84ea2cc8, gsys::s_pQueryPool);            /* the occlusion queries' pool (cull_query_rotate, cull_query_block_alloc's callers) */
/* the sun shadow's cull class functions (sun_shadow_cascade_ranges stores a pair by the bounding calc type; the cull
   compares with the plane tests' GOT slots 0x84cb5920 / 0x84cb5928, which hold their code as the game calls it) */
IMAGE_FN(0x83565d60, f_sun_shadow_box_planes);   /* engine::addresses.pSunShadowBoxPlanes */
IMAGE_FN(0x83565e40, f_sun_shadow_sphere_planes);   /* engine::addresses.pSunShadowSpherePlanes */
IMAGE_FN(0x83565ac0, f_sun_shadow_box_bounds);   /* engine::addresses.pSunShadowBoxBounds */
IMAGE_FN(0x83565bf0, f_sun_shadow_sphere_bounds);   /* engine::addresses.pSunShadowSphereBounds */
IMAGE_FN(0x83565260, f_sun_shadow_box_light_fit);   /* engine::addresses.pSunShadowBoxLightFit */
IMAGE_FN(0x835653f0, f_sun_shadow_sphere_light_fit);   /* engine::addresses.pSunShadowSphereLightFit */
IMAGE_FN(0x835657b0, f_sun_shadow_box_record_bounds);   /* engine::addresses.pSunShadowBoxRecordBounds */
IMAGE_FN(0x83565940, f_sun_shadow_sphere_record_bounds);   /* engine::addresses.pSunShadowSphereRecordBounds */
IMAGE_FN(0x83565f10, f_sun_shadow_box_all);   /* engine::addresses.pSunShadowBoxAll */
IMAGE_FN(0x83565f50, f_sun_shadow_sphere_all);   /* engine::addresses.pSunShadowSphereAll */
IMAGE_ALIAS(0x84c229a8, engine::pGpuTimestampSetVirtuals); /* agl_gpu_timestamp_set_destruct's table */
IMAGE_ALIAS(0x84c1af40, engine::pGpuTimestampMemoryVirtuals); /* its memory block's (0x84c1af30 + 0x10) */
IMAGE_ALIAS(0x84c1aa90, engine::pGPUMemBlockVirtuals);   /* agl::GPUMemBlockBase's, which agl_memory_pool_destruct stores */
IMAGE_ALIAS(0x84c1ab20, engine::pPoolHeapVirtuals);        /* vt_gpu_pool_heap, which gpu_pool_create stores */
IMAGE_ALIAS(0x84c1abe8, engine::pPoolHeapFixedVirtuals);   /* vt_gpu_pool_heap_fixed */
IMAGE_ALIAS(0x84c1ac50, engine::pPoolHeapRangedVirtuals);  /* vt_gpu_pool_heap_ranged */
IMAGE_ALIAS(0x83d471ad, engine::pPoolRangeHeapName);       /* "gpu": the range heap's name gpu_pool_create gives */
IMAGE_ALIAS(0x83e26a1c, engine::pUnknownName);             /* "Unknown": the pool name of texture_sampler_create_rgba16f's block */
IMAGE_ALIAS(0x83e3e954, engine::pTextureJpgInitializerName);   /* "agl::utl::TextureDataInitializerJPG": texdata_init_jpg's blocks' name */
IMAGE_ALIAS(0x84c20150, engine::pHeapMemoryResourceVirtuals);  /* a sead heap's nn::MemoryResource adapter (texdata_init_jpg's decoder) */
IMAGE_ALIAS(0x84c2f440, engine::pModelShaderSetVirtuals);
IMAGE_ALIAS(0x84c2a1e0, engine::pModelResourceVirtuals);             /* gsys::ModelResource's table (model_resource_destruct) */
IMAGE_ALIAS(0x84c2a208, engine::pModelResourceSecondVirtuals);       /* its second base's table in it */
IMAGE_ALIAS(0x84c23828, engine::pModelResourceSecondBaseVirtuals);   /* the second base's own table, stored at the end */
IMAGE_ALIAS(0x84c2a230, engine::pModelResourceMemberVirtuals);       /* the table its members +0x280, +0x288 get at the end */
IMAGE_ALIAS(0x84c28878, engine::pModelResourceBufferVirtuals);       /* the table its members +0xa0, +0xc0 get at the end */      /* gsys::ModelShaderSet's table (model_shader_set_destruct stores it) */
IMAGE_ALIAS(0x83dae026, engine::pDynamicUniformBlockName); /* "agl::detail::DynamicUniformBlock" (agl_dynamic_ubo_buffer_init) */
IMAGE_ALIAS(0x84c201c0, engine::pUniformBlockVirtuals); /* vt_uniform_block (GOT slot 0x84cb56f0 + 0x10): the blocks tera_scene_init makes */
IMAGE_ALIAS(0x84b4a8f8, engine::pFrustumVirtuals);       /* sead::Frustum's (GOT slot 0x84ca49f8 + 0x10): the cameras ubo_view_env_blocks_create makes */
IMAGE_ALIAS(0x84c29820, engine::pEnvWriteDummyVirtuals); /* sead::DummyDelegate1's, an environment block's empty write delegate (ubo_view_env_blocks_create) */
IMAGE_ALIAS(0x84ea2780, gsys::s_pPipelineManager);      /* the render pipelines' manager (GOT slot 0x84ca9cc0) */
IMAGE_ALIAS(0x84ea25f0, gsys::s_pSceneViewLayout);      /* the scene views' shared layout (GOT slot 0x84cb5a08) */
IMAGE_ALIAS(0x84ea285c, gsys::s_SystemTextureIds);      /* the 44 system textures' ids, as the views' texture tables look them up */
IMAGE_ALIAS(0x84c1aab0, engine::pStorageBlockVirtuals); /* vt_shader_storage_block (GOT slot 0x84cb4fc0 + 0x10): the foliage load's blocks, the depth picks' results blocks (gpu_result_block_b_create) */
IMAGE_ALIAS(0x84b44780, engine::pStorageBlockListVirtuals); /* a ring of storage blocks' table (GOT slot 0x84ca3428 + 0x10): cull_task_block_create's */
IMAGE_ALIAS(0x83f0ff94, engine::pMeshPlacementRecordCounts); /* {5120, 65536, 4096}: cull_gpu_results_create's records by index */
IMAGE_ALIAS(0x83d9606e, engine::pTeraSceneHeapName);    /* "tera::Scene" (tera_scene_init's heap) */
IMAGE_ALIAS(0x84c2bb68, engine::pDebugMemberShapeDraw);
IMAGE_ALIAS(0x84baa450, engine::pMemberShapeDraw);
IMAGE_ALIAS(0x84c1b298, engine::pCubeFilterVirtuals);
IMAGE_ALIAS(0x84c419f8, engine::pCaptureAllocatorVirtuals);
IMAGE_ALIAS(0x84c41b18, engine::pCaptureFormatsVirtuals);
IMAGE_ALIAS(0x83f4848c, engine::pNvnFormats);
/* nn::gfx's sampler tables, which gfx_sampler_builder_fill reads */
IMAGE_ALIAS(0x83e79c88, engine::pGfxAddressModes);
IMAGE_ALIAS(0x83e7a420, engine::pGfxComparisonFunctions);
IMAGE_ALIAS(0x83e7a994, engine::pGfxReductionFilters);
IMAGE_ALIAS(0x83e7a9a0, engine::pGfxBorderColors);
/* nn::gfx's program members of a shader variation, in the order it takes them (gfx_shader_binary_pool_init: the first) */
IMAGE_ALIAS(0x84cf0008, engine::pGfxVariationProgramOffsets);
/* gfx_shader_initialize's compile from source (libs/src/gfx/gfx_Shader.cpp): its static mutex, the mutex's guard, the
   mutex's destructor (the thunk of nn::os::FinalizeMutex it registers) and the executable's DSO handle */
IMAGE_ALIAS(0x84cf0030, nn::gfx::detail::s_ShaderCompileMutex);
IMAGE_ALIAS(0x84d68648, nn::gfx::detail::s_ShaderCompileMutexGuard);
IMAGE_ALIAS(0x812c5670, nn::gfx::detail::s_ShaderCompileMutexFinalize);
IMAGE_ALIAS(0x848801b8, engine::pDsoHandle);
/* agl::ShaderProgram's vtable (GOT slot 0x84cb56d8 + 0x10): sharcb_programs_build's programs, shader_program_dtor */
IMAGE_ALIAS(0x84c20090, engine::pShaderProgramVirtuals);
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
/* the render pipeline's build (gsys_RenderPipelineBuild.cpp, job_list_build_b) */
IMAGE_ALIAS(0x84c2f530, engine::pModelUnitBaseVtable);
IMAGE_ALIAS(0x84c30448, engine::pModelEventHandlerVtable);
IMAGE_ALIAS(0x84c28cc8, engine::pModelUnitVtable);
IMAGE_ALIAS(0x84c29008, engine::pModelUnitVtableC0);
IMAGE_ALIAS(0x84c29030, engine::pModelUnitVtable170);
IMAGE_ALIAS(0x84c29358, engine::pVfxQueueSetBaseVtable);
IMAGE_ALIAS(0x84c36d70, engine::pVfxQueueSetVtable);
IMAGE_ALIAS(0x84c20850, engine::pEnvBufferCountsVtable);
IMAGE_ALIAS(0x84c20808, engine::pEnvFileCountsVtable);
IMAGE_ALIAS(0x84c291f8, engine::pEnvFileSetupVtable);
IMAGE_ALIAS(0x849fe9e0, engine::pEnvPipelineObjectVtable);
IMAGE_ALIAS(0x84babf18, engine::pEnvLightTypeVtable);
IMAGE_ALIAS(0x84c2a778, engine::pEnvCTypeVtable);
IMAGE_ALIAS(0x84c2a728, engine::pReflectionDrawModelsVtable);
IMAGE_ALIAS(0x84ea1a98, engine::s_EnvBufferTypeCount);
IMAGE_ALIAS(0x84ea2a80, engine::s_EnvPipelineCastGuard);
IMAGE_ALIAS(0x84ea2a78, engine::s_EnvPipelineCastType);
IMAGE_ALIAS(0x84e5ec48, engine::s_EnvLightCastGuard);
IMAGE_ALIAS(0x84e5ec40, engine::s_EnvLightCastType);
IMAGE_ALIAS(0x84ea2aa0, engine::s_EnvCCastGuard);
IMAGE_ALIAS(0x84ea2a98, engine::s_EnvCCastType);
IMAGE_ALIAS(0x84e5ec58, engine::s_EnvHemisphereCastGuard);
IMAGE_ALIAS(0x84e5ec50, engine::s_EnvHemisphereCastType);
IMAGE_ALIAS(0x84e5ec28, engine::s_EnvDCastGuard);
IMAGE_ALIAS(0x84e5ec20, engine::s_EnvDCastType);
IMAGE_ALIAS(0x84ea2d38, engine::pEnvIndexA);
IMAGE_ALIAS(0x84ea2dc0, engine::pEnvIndexB);
IMAGE_ALIAS(0x84ea2d30, engine::pEnvIndexC);
IMAGE_ALIAS(0x84ea1b30, engine::pEnvIndexD);
IMAGE_ALIAS(0x84ea1b38, engine::pEnvIndexE);
IMAGE_ALIAS(0x84ea1b50, engine::pEnvIndexF);
IMAGE_ALIAS(0x84ea2ac8, engine::pEnvIndexG);
IMAGE_ALIAS(0x84ea2680, engine::pEnvIndexH);
IMAGE_ALIAS(0x83cade07, engine::pEnvFileNameString);
IMAGE_ALIAS(0x83d14bff, engine::pPipelineShapeName0);
IMAGE_ALIAS(0x83d7b9d6, engine::pPipelineShapeName1);
IMAGE_ALIAS(0x83ce3afb, engine::pPipelineShapeName2);
IMAGE_ALIAS(0x83dae6a2, engine::pModelUnitName);
IMAGE_ALIAS(0x83da1aad, engine::pVfxQueueSetName);
IMAGE_FN(0x8360a0b0, f_reflection_draw_models_cb);   /* the reflection's models-drawing callback's member function */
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
IMAGE_ALIAS(0x84ea1cf0, engine::pCameraLayers);
IMAGE_DATA(0x84ea2de0, void *, hr_pLayerRenderer);
IMAGE_DATA(0x84ea2ea8, void *, hr_pVfxManager);    /* gsys's vfx manager: +0x1030 the vfx system (oot_scenario.c; its GOT slot 0x84ca2bc8) */
IMAGE_ALIAS(0x84ea2ea8, gsys::s_pVfxManager);
IMAGE_ALIAS(0x84eb3030, gsys::s_pVfxGsysDefaults);
IMAGE_ALIAS(0x84994a90, game::s_ProcLinkVtable);       /* the links' vtable 0x84994a80, its address point */
IMAGE_ALIAS(0x84994b20, game::s_ProcLinkBaseVtable);   /* the base link's address point */
IMAGE_ALIAS(0x84c1b000, engine::pComputeListNames);
IMAGE_ALIAS(0x84ea18c0, engine::pCubeFaceBasis);
IMAGE_ALIAS(0x84c16a00, engine::pDrawTreeTagValue);

/* the texture manager (hrhost/game_texture.cpp, libs/src/agl/agl_TextureRequest.cpp) */
IMAGE_DATA(0x84ea2fc0, uint64_t, g_pool_job_class);            /* a pool job's class description (GOT slot 0x84cb6038) */
IMAGE_DATA(0x84ea2fc8, uint64_t, g_pool_job_class_guard);      /* its guard (GOT slot 0x84cb6040) */
IMAGE_DATA(0x84c37698, const uint8_t[], g_pool_job_class_virtuals);   /* its table, + 0x10 (GOT slot 0x84cb6048) */
IMAGE_ALIAS(0x84c37d90, engine::s_JobRunMessageVirtuals);   /* a job's run listener's message's table */
IMAGE_ALIAS(0x84c37ab0, engine::s_JobDoneMessageVirtuals);  /* a job's done listener's message's table (GOT slot 0x84cb60d0, + 0x10) */
IMAGE_ALIAS(0x84c37c88, engine::s_JobDoneResultVirtuals);   /* its answer's table (GOT slot 0x84cb6110, + 0x10) */
IMAGE_ALIAS(0x84c37660, engine::res::s_LoadJobArgVirtuals);   /* the manager's load job description's table */
IMAGE_ALIAS(0x84ea2fe0, engine::res::s_pResourceMgr);         /* the resource system's manager* (GOT slot 0x84ca34c0) */
IMAGE_ALIAS(0x84ea2f18, engine::res::s_pResourceListener);    /* its listener* (also the manager's +0x40; GOT slot 0x84cb5fa8) */
IMAGE_ALIAS(0x84ea17e8, agl::s_pTextureDataMgr);              /* the TextureDataMgr* (GOT slot 0x84ca9bf0) */
IMAGE_ALIAS(0x84eb0eb0, agl::s_pTexResMgrHolder);             /* the TextureResourceMgr's holder* (GOT slot 0x84ca9c10) */
IMAGE_ALIAS(0x83d55462, gsys::pBakeTextureHolderName);        /* "NBake" (bake_records_textures_request) */
IMAGE_ALIAS(0x84ea1d90, agl::s_pScratchHeap);                 /* the texture work's scratch heap* (GOT slot 0x84ca9cb0); its +0x10 has sharcb_programs_build set up the source archive, its +0x80 the actor models' allocation context */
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
IMAGE_FN(0x81144d30, f_resource_count_ring_drain);
IMAGE_FN(0x80d5ba70, f_resource_unit_load_of_tag);
IMAGE_FN(0x836db430, f_resource_second_job_of_tag);
IMAGE_FN(0x836db800, f_resource_mgr_run_load_job);     /* its members (group +0x360, +0x320, +0x478, +0x380) */
IMAGE_FN(0x836db580, f_resource_mgr_clear_caches);
IMAGE_FN(0x801adae0, f_resource_mgr_count_queued);
IMAGE_FN(0x801bfc10, f_resource_mgr_update);
IMAGE_FN(0x801b6840, f_resource_mgr_prepare_unit_load);   /* the units' load jobs' group function (libs' PrepareUnitLoad) */
IMAGE_ALIAS(0x84c37a08, engine::res::s_UnitFileSizeCallVirtuals);   /* the units' path calls' tables (UnitPathCall) */
IMAGE_ALIAS(0x84c37a40, engine::res::s_UnitLoadCallVirtuals);
IMAGE_ALIAS(0x84c37a78, engine::res::s_UnitFindCallVirtuals);
IMAGE_DATA(0x84e41150, uint64_t, g_unit_resource_class);         /* the class the units' make and read cast their resource to (GOT slot 0x84ca2ab0) */
IMAGE_DATA(0x84e41158, uint64_t, g_unit_resource_class_guard);   /* its guard (GOT slot 0x84ca2ab8); its table (GOT slot 0x84ca2ac0) the pack resource class's */
/* sead's files, heaps and zstd as the zstd decompressor's load calls them (libs/src/sead/sead_ZstdDecompressor.cpp) */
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
IMAGE_ALIAS(0x84c797e0, agl::s_RetryThreadCallVirtuals);   /* texres_init's +0x258 member call table */
IMAGE_ALIAS(0x84c188d0, agl::s_DelegateThreadVirtuals);    /* sead::DelegateThread's table (f_8069db80) */
IMAGE_ALIAS(0x84c79830, agl::s_TexResOwnerVirtuals);       /* the manager's owner (+0x288) */
/* agl::TextureDataMgr (libs/src/agl/agl_TextureData.cpp, agl_TextureDataMgrInit.cpp, agl_TextureReplace.cpp) */
IMAGE_ALIAS(0x84ea17d8, agl::s_pTextureDataMgrHolder);        /* the manager's holder (a sead::IDisposer at its +0x430) */
IMAGE_ALIAS(0x84c1fc48, agl::s_TextureDataMgrHolderVirtuals); /* its table (f_80d322a0, f_83536e30) */
IMAGE_ALIAS(0x84c1fc68, agl::s_ThreadCallVirtuals);           /* sead's member call table of the Replace thread's call (+0x310) */
IMAGE_FN(0x83537580, f_texdata_replace_thread);               /* the Replace thread's call (+0x310): libs' OnReplaceMessage */
IMAGE_FN(0x807da3f0, f_texheap_compaction_thread);            /* the Compaction thread's call (+0x2e0) */
IMAGE_FN(0x83ad18e0, f_texres_retry_thread);                  /* the texture manager's retry thread's call (+0x258): libs' OnRetryMessage */
/* aglTextureDataMgr::CompactibleHeap (libs/src/agl/agl_CompactibleHeap.cpp) */
IMAGE_ALIAS(0x84c1fcb8, agl::s_CompactibleHeapVirtuals);      /* its table (texheap_compactible_create) */
IMAGE_ALIAS(0x84c17bd0, agl::s_HeapBaseVirtuals);             /* its base's table (texheap_construct, texheap_destroy) */
IMAGE_DATA(0x84ea14a4, uint32_t, g_texture_pool_page);        /* the memory pools' page (agl_texture_heap_create, texdata_replace_start) */
