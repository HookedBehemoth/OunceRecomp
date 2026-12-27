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
IMAGE_DATA(0x84ea42a8, uint64_t, g_oot_gamedata);       /* GameData (player.cpp; its GOT slot 0x84c9e180) */
IMAGE_DATA(0x84eb0cf8, uint64_t, g_oot_terrain);        /* tera::s_pSystem: +0x80 its stream manager (scenario.cpp) */
IMAGE_DATA(0x84e9eab0, uint64_t, g_oot_world);          /* the world manager: +0x510 its clock (scenario.cpp; its GOT slot 0x84c9e898) */
IMAGE_DATA(0x84e98e28, uint64_t, g_oot_player_status);  /* the pouch and PlayerStatus manager (scenario.cpp; its GOT slot 0x84c9e0d0) */
IMAGE_DATA(0x84c54f10, const uint64_t[], g_cct_vtbl);         /* a character controller's: +0xe8 phys_cct_change_position (scenario.cpp) */
IMAGE_DATA(0x84994b20, const uint64_t[], g_event_link_vtbl);  /* an event request's actor link's, as SeqOneShotRequestEvent resets it (scenario.cpp) */
IMAGE_ALIAS(0x84ea4518, game::s_pUiScreens);     /* (its GOT slot 0x84c9e098) */
IMAGE_ALIAS(0x84e9cfa8, game::s_pUiSingleton);   /* (its GOT slot 0x84c9e2a8) */
IMAGE_DATA(0x84e9f7ac, uint32_t, g_worker_tls_slot);    /* the TLS slot of the engine's worker index (engine::WorkerIndex) */
IMAGE_DATA(0x84ea17e8, uint8_t[], g_texture_data_mgr);  /* the agl::TextureDataMgr* (hooks.cpp: its +0x338 its Replace thread's work pending; GOT slot 0x84ca9bf0) */
IMAGE_ALIAS(0x83f0ffb0, tera::s_BakeZeros);     /* (0, 0, 0, 0): tera::DrawResources::DrawBake's first layer's constant (tera_DrawTargets.cpp) */
IMAGE_ALIAS(0x83f28e30, tera::s_BakeOnes);      /* (1, 1, 1, 1): its second layer's */
IMAGE_FN(0x81502390, f_ndsr_texture_register_cb);   /* an NDSR network's texture callbacks, held in its programs (gsys_SmaaSetup.cpp) */
IMAGE_FN(0x815023b0, f_ndsr_texture_release_cb);
IMAGE_ALIAS(0x83dc7779, game::s_TitlePaneName);   /* "T_Option_00" */
IMAGE_ALIAS(0x83de2306, game::s_ChoicePaneName);   /* "T_Text_00" */
IMAGE_ALIAS(0x83e3e351, game::s_CaptionPaneName);   /* "T_Caption_00" */
IMAGE_DATA(0x81222cd0, const uint32_t[], g_sys_nn_main_code);       /* nnMain's code: the address __nnmusl_init_dso checks (hooks.cpp) */

/* ---- vtables compared by address (the objects' vt) */
IMAGE_DATA(0x84b45e18, const uint64_t[], g_player_actor_vtbl);   /* the player actor's (player.cpp) */
IMAGE_DATA(0x84b6c460, const uint64_t[], g_life_actor_vtbl);     /* Link's life actor's (player.cpp) */
IMAGE_ALIAS(0x84c0d098, ui2d::pWholePictureScreenVirtuals0);
IMAGE_ALIAS(0x84c04fb0, ui2d::pWholePictureScreenVirtuals1);
IMAGE_ALIAS(0x84c061c8, ui2d::pWholePictureScreenVirtuals2);
IMAGE_ALIAS(0x84c07b30, ui2d::pWholePictureScreenVirtuals3);

/* ---- functions compared as code pointers */

/* ---- the game's globals */
IMAGE_FN(0x831e5d50, f_draw_bias_per_shape);             /* the same, taken at 0x80256610 */
IMAGE_FN(0x83613d40, f_debug_shape_draw);                /* the same, taken at 0x8027e50c */
IMAGE_FN(0x836d35d0, f_vfx_manager_bind_default);        /* the bind function of a new effect manager */
IMAGE_FN(0x80664580, f_vfx_gsys_bind);                   /* the effects' bind function, compared with at 0x8027ca90 */
IMAGE_FN(0x806ae3a0, f_gsys_LocalShadowManager_DrawStaticBiasPerShape);              /* a pass key's delegate, taken at 0x80664000 */
IMAGE_FN(0x802910a0, f_pass_vegetation_compute);   /* members of the scene, registered with the pipeline's lists by gfx_module_init_register */
IMAGE_FN(0x802771e0, f_pass_water_depth_copy);
IMAGE_FN(0x806602e0, f_gsys_ColorCopyPass_DrawScenePhase);
IMAGE_FN(0x802740c0, f_pass_vrs_bilateral);
IMAGE_FN(0x80697370, f_pass_copy_color_buffer);
/* what libs compares function objects and virtual functions with (engine_Calls.h Addresses) */
IMAGE_FN(0x80668820, f_gsys_SunShadowModule_CallCascadeJobs);
IMAGE_FN(0x831f4480, f_observer_nothing);
IMAGE_FN(0x836d30a0, f_vfx_nothing_a);
IMAGE_FN(0x80eba8e0, f_vfx_nothing_b);

/* ---- functions of the game's that libs names */

/* ---- engine slots and objects (libs/include/engine/engine_CallList.h) ---- */
IMAGE_ALIAS(0x84e9eab0, gsys::s_pWorldMgr);
IMAGE_ALIAS(0x84e40e20, gsys::s_pWorldTimeListeners);
IMAGE_ALIAS(0x84e42540, gsys::s_pFoliageModule);
IMAGE_ALIAS(0x84e8c7a8, gsys::s_pFoliageEnvValues);
IMAGE_ALIAS(0x84eb19e0, gsys::s_pCameraManager);
IMAGE_ALIAS(0x84e9f778, agl::record::s_pDebugFont);   /* the font set in place of the default (GOT slot 0x84cb4d30) */
IMAGE_ALIAS(0x84e9f338, agl::record::s_pDefaultDebugFont);   /* the default debug font (GOT slot 0x84cb4848) */
IMAGE_ALIAS(0x84eb1888, game::s_pActorJudgeHolder);   /* the holder of the placements' judge (GOT slot 0x84c9f3e0) */
IMAGE_ALIAS(0x84eb1940, game::s_pPlacementManager);   /* the placements' manager, PlacementMgr (GOT slot 0x84c9e238) */
IMAGE_ALIAS(0x84eb8490, game::s_pPreActorEffectLinks);   /* the effect link manager: the pre-actor update's observer at +0x160 */
IMAGE_ALIAS(0x84c2f510, engine::pShapeOptionListVirtuals);   /* gsys::ShapeOptionList's (GOT slot 0x84cb5f48 holds 0x84c2f500) */
IMAGE_ALIAS(0x83d00af4, engine::pUndefinedName);
IMAGE_ALIAS(0x84c28828, engine::pSetupAllocContextVtable);   /* gsys::SetupAllocContext's (GOT slot 0x84ca15a8 holds 0x84c28818) */
IMAGE_ALIAS(0x84eb1950, game::s_pBakeSystem);   /* the bake system: +0x120 the instances' bake row (GOT slot 0x84ca75f0) */
IMAGE_ALIAS(0x84eb0fd0, gsys::s_pBakeOptions);   /* the bakes' material options (GOT slot 0x84cd9270) */
IMAGE_ALIAS(0x84eb1958, gsys::s_UsesBakeFileIndices);   /* bake_word_format_set */
IMAGE_ALIAS(0x84994a68, engine::pParamTypeVtable);
IMAGE_ALIAS(0x84e9f788, engine::s_pRandom);
IMAGE_ALIAS(0x84e41668, gsys::s_pVfxGsys);
IMAGE_ALIAS(0x84e41668, gsys::s_pWaterHeightSource);
IMAGE_ALIAS(0x84e9f6c8, agl::s_pGraphicsDevice);
IMAGE_ALIAS(0x84e9fca8, agl::s_pRenderManager);
IMAGE_ALIAS(0x84e9fcb8, agl::s_pGraphicsSettings);
IMAGE_ALIAS(0x84c1aa38, engine::pHolderVtable);
IMAGE_ALIAS(0x84e9fc58, agl::detail::s_pMemoryPoolHeapMgr);   /* the gsys GPU heap's pools' owner* (GOT slot 0x84cb4f90): the pools' serial at +0x48 */
IMAGE_ALIAS(0x84c17248, engine::pHolderBaseVtable);
IMAGE_ALIAS(0x84c17108, engine::pGraphicsDeviceVtable);
IMAGE_ALIAS(0x84c171f8, engine::pGraphicsDelegateVtable);
IMAGE_FN(0x8055a250, f_gsys_OnModelTextureChanged);          /* engine::addresses.pModelTextureChanged */
IMAGE_FN(0x834905e0, f_gfx_device_delegate_nothing);   /* engine::addresses.pGraphicsDeviceNoOp */
IMAGE_ALIAS(0x84e9f380, agl::s_pFrameworkName);   /* the framework's name agl::PrimaryQueue::Create keeps */
IMAGE_ALIAS(0x84c17068, engine::pWindowFrameBufferVtable);
IMAGE_ALIAS(0x84d66f00, engine::pNvnProcSlots);   /* pfn_nvnDeviceBuilderSetDefaults, the first of 735 */
IMAGE_FN(0x80058cd0, f_nv_graphics_allocate);   /* engine::addresses.pGraphicsAllocate */
IMAGE_FN(0x80709560, f_nv_graphics_free);   /* engine::addresses.pGraphicsFree */
IMAGE_FN(0x8348c540, f_nv_graphics_reallocate);   /* engine::addresses.pGraphicsReallocate */
IMAGE_FN(0x8348c570, f_nv_devtools_allocate);   /* engine::addresses.pDevtoolsAllocate */
IMAGE_FN(0x8348c590, f_nv_devtools_free);   /* engine::addresses.pDevtoolsFree */
IMAGE_FN(0x8348c5a0, f_nv_devtools_reallocate);   /* engine::addresses.pDevtoolsReallocate */
IMAGE_FN(0x800ae150, f_agl_DisplayFrame_RunPresentThread);   /* engine::addresses.pPresentThreadMethod */
IMAGE_ALIAS(0x84c16950, engine::pPresentDelegateVtable);
IMAGE_ALIAS(0x84c1afe0, engine::pDriverQueuesVtable);   /* slot 0 agl::driver::DriverQueues::Destruct */
IMAGE_ALIAS(0x84c1ae88, engine::pCopyListVtable);   /* the render manager's copy list */
IMAGE_ALIAS(0x84c1ae50, engine::pOwnControlListVtable);   /* a command list with its own control memory (GOT slot 0x84cb4fe8) */
IMAGE_ALIAS(0x84c22808, engine::pLayerListVtable);        /* the list recorder's lists (GOT slot 0x84cb5850) */
IMAGE_ALIAS(0x83de2628, engine::pUntitledName);           /* "untitled": that list's name */
IMAGE_ALIAS(0x84baa208, engine::pViewportVtable);
IMAGE_ALIAS(0x84c1ff88, engine::pRenderBufferVtable);
IMAGE_ALIAS(0x84c1ffe0, engine::pColorTargetVtable);
IMAGE_ALIAS(0x84ea1dc0, agl::s_pSystemPrograms);
IMAGE_ALIAS(0x83f28798, engine::pClearColor);
IMAGE_ALIAS(0x84ea1b80, agl::s_pDynamicTextureAllocator);
IMAGE_ALIAS(0x84e9fc40, engine::pRenderBufferType);
IMAGE_ALIAS(0x84c170c0, engine::pRenderBufferTypeVtable);
IMAGE_ALIAS(0x84ea1cf0, agl::lyr::s_pLayerRenderer);
IMAGE_ALIAS(0x84e415c0, engine::pVfxPointLightType);
IMAGE_ALIAS(0x84e415e0, engine::pVfxNaviLightType);
IMAGE_ALIAS(0x84e1ee38, engine::pVfxSpotLightType);     /* g_84ca1218 */
IMAGE_ALIAS(0x84e415d0, engine::pVfxLineLightType);     /* g_84ca2cd0 */
IMAGE_ALIAS(0x84e0e1f8, engine::pVfxLightVolumeType);   /* g_84ca0de0 */
IMAGE_ALIAS(0x84a27ed8, engine::pVfxLightTypeVtable);
IMAGE_ALIAS(0x84e9f270, engine::pWindowOwnerType);
IMAGE_ALIAS(0x84c16990, engine::pWindowOwnerTypeVtable);
IMAGE_ALIAS(0x84e9f6b8, agl::s_ViewportMode);
IMAGE_ALIAS(0x84ea2d50, agl::lyr::s_pLayerProfiler);
IMAGE_ALIAS(0x84eb0cf8, tera::s_pSystem);
IMAGE_ALIAS(0x84eb0bb0, tera::s_DefaultFileDevice);
IMAGE_ALIAS(0x84eb0cf0, tera::TextureSizeHook::s_pInstance);
IMAGE_ALIAS(0x84eb0920, tera::s_TerrainDescriptor);
IMAGE_ALIAS(0x84e97e68, tera::s_pTerrainManager);
IMAGE_ALIAS(0x84e5e258, gsys::s_pEnvPlayer);
IMAGE_ALIAS(0x84ea1b70, agl::lyr::s_pLayerSystem);
IMAGE_ALIAS(0x84eb50a8, gsys::s_pRmRoot);
IMAGE_ALIAS(0x84eb50a8, engine::pPipelineList);
IMAGE_ALIAS(0x84ea1bc8, agl::s_pPrimitiveVertexArrays);
IMAGE_ALIAS(0x84ea1b98, agl::s_pPrimitiveMeshes);
IMAGE_ALIAS(0x83f28f8c, engine::pUnitScale);
IMAGE_ALIAS(0x83f0e464, engine::pZeroPosition);
IMAGE_ALIAS(0x83f47408, engine::pSkyTableFill);
IMAGE_ALIAS(0x83e480e0, engine::pCurlNoiseTable);
IMAGE_ALIAS(0x83e41ad8, engine::pDivide32Vertices);
IMAGE_ALIAS(0x83e41f6c, engine::pDivide64Vertices);
IMAGE_ALIAS(0x84ea1878, agl::s_pBlitOverlay);
IMAGE_ALIAS(0x83f04f8c, engine::pEmptyString);
IMAGE_ALIAS(0x83dfcc22, engine::pUnloadJobName);          /* "Unload" (engine::res::ResourceMgr::SubmitUnloads) */
IMAGE_ALIAS(0x83d88ff5, engine::pUnloadForSyncJobName);   /* "Unload(ForSync)" (engine::res::HandleJob::ReleaseHandle) */
IMAGE_ALIAS(0x83cfc9e5, engine::pLoadForSyncJobName);     /* "Load(ForSync)" (engine::res::ResourceMgr::RequestLoad) */
IMAGE_ALIAS(0x83defa53, engine::pClearCacheJobName);      /* "ClearCache" (engine::res::ResourceUnit::QueueRelease) */
IMAGE_ALIAS(0x83e09a72, engine::pClearCachesJobName);     /* "ClearCaches" (engine::res::ResourceMgr::AllocateUnit) */
IMAGE_ALIAS(0x84ea1c80, engine::pDefaultCamera);
IMAGE_ALIAS(0x84ea1bd0, engine::pDefaultProjection);
IMAGE_FN(0x83613900, f_gsys_DrawLayer3D);   /* engine::addresses.pLayer3dDrawMethod */
IMAGE_ALIAS(0x83cfc411, engine::pConstantsBlockName);
IMAGE_ALIAS(0x84ea1888, agl::record::s_pSystemConstants);
IMAGE_ALIAS(0x84c1ffe0, engine::pColorTargetVirtuals);
IMAGE_ALIAS(0x84c20010, engine::pDepthTargetVirtuals);
IMAGE_ALIAS(0x84ea1470, agl::s_pUniformRing);
IMAGE_ALIAS(0x84e9fc78, agl::s_pFrameCounter);
IMAGE_ALIAS(0x84ea17f0, agl::s_DefaultClearValues);
IMAGE_FN(0x831fa490, f_vfx_callback_nothing);   /* engine::addresses.pVfxNoCallback */
IMAGE_FN(0x831fa4a0, f_gsys_WaitForEffectLists);   /* engine::addresses.pWaterEffectsWait */
IMAGE_FN(0x82c01120, f_draw_delegate_gate_slot58);   /* engine::addresses.pFoliageShapeDraw */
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
IMAGE_ALIAS(0x84e42310, game::foliage::ResShootLeafUndergrowthList::s_pType);
IMAGE_ALIAS(0x84e423a0, game::foliage::ResStoneList::s_pType);
IMAGE_ALIAS(0x84e42068, game::foliage::ResMossList::s_pType);
IMAGE_ALIAS(0x84e424f0, game::foliage::ResTurfList::s_pType);
IMAGE_ALIAS(0x84e41f20, game::foliage::ResForestList::s_pType);
IMAGE_ALIAS(0x84e420b0, gsys::s_pFoliageBranchNodeTreeType);   /* the foliage's ResNodeTreeShootBranch type object (gsys::VegetationManager::LoadResLists) */
IMAGE_ALIAS(0x84e420f8, gsys::s_pFoliageLeafNodeTreeType);   /* the foliage's ResNodeTreeShootLeaf type object (gsys::VegetationManager::LoadResLists) */
IMAGE_ALIAS(0x84e421d0, gsys::s_pFoliageLeafShapeType);   /* the foliage's ResShootLeafShape type object (gsys::VegetationManager::LoadResLists) */
IMAGE_ALIAS(0x84e42188, gsys::s_pFoliageBranchShapeType);   /* the foliage's ResShootBranchShape type object (gsys::VegetationManager::LoadResLists) */
IMAGE_ALIAS(0x84ea2758, gsys::s_NoBindingEntry);
IMAGE_ALIAS(0x84df43d0, engine::pCubeQueryType);
/* the terrain drawer unit's type object and its vtable (tera::Scene::ViewRefresh's cast; GOT slots 0x84cac558, 0x84cac568) */
IMAGE_ALIAS(0x84e97e90, engine::pTeraDrawerUnitType);
/* the model unit's type object (gsys::ModelUnit::CastOwn, gsys::CullModel) and its base's, each with the vtable it is made of */
IMAGE_ALIAS(0x84e41c70, engine::pModelUnitType);
IMAGE_ALIAS(0x84b41d80, engine::pModelUnitTypeVtable);
IMAGE_ALIAS(0x84e41c80, engine::pModelUnitBaseType);
IMAGE_ALIAS(0x849946e0, engine::pModelUnitBaseTypeVtable);
/* nn::g3d's play policies, an animation frame's curves (g3d_play_policy_onetime, g3d_play_policy_loop) */
IMAGE_FN(0x814fb980, f_g3d_play_policy_onetime);   /* engine::addresses.pPlayPolicyOnetime */
IMAGE_FN(0x814fb9a0, f_g3d_play_policy_loop);   /* engine::addresses.pPlayPolicyLoop */
IMAGE_ALIAS(0x84bfbe30, engine::pTeraDrawerUnitTypeVtable);
IMAGE_ALIAS(0x84eb0b20, engine::pTeraNormalMapType);
IMAGE_ALIAS(0x84c77090, engine::pTeraNormalMapTypeVtable);
IMAGE_ALIAS(0x849a5638, engine::pCubeQueryTypeVtable);
IMAGE_ALIAS(0x84e492e8, engine::pBakeLightResourceType);      /* the bake light file's resource class's description (GOT slot 0x84ca5840) */
IMAGE_ALIAS(0x84b38c40, engine::pBakeLightResourceTypeVtable);   /* its table (GOT slot 0x84ca2ac0) */
IMAGE_ALIAS(0x84ea1d38, engine::pViewBlockOwnerType);         /* the type object gsys::ViewBlockShapeItem::WriteViewBlocks casts its owner to (GOT slot 0x84cb5990) */
IMAGE_ALIAS(0x84c234f0, engine::pViewBlockOwnerTypeVtable);   /* its table (the static holds 0x84c23500) */
IMAGE_ALIAS(0x84d61fcc, engine::pDeviceDepthScale);
IMAGE_ALIAS(0x84e9f6bc, engine::pDeviceDepthOffset);
IMAGE_ALIAS(0x84e5da08, game::gfx::ModelSceneEnvParam::s_pType);
IMAGE_ALIAS(0x84e5da18, game::gfx::WaterFogParam::s_pType);
IMAGE_ALIAS(0x84e5d0c0, game::gfx::DirtEffectParam::s_pType);
IMAGE_ALIAS(0x84e4bb00, game::component::ReplaceTextureParam::s_pType);
IMAGE_ALIAS(0x84e4bbc0, game::component::RidableParam::s_pType);
IMAGE_ALIAS(0x84df5308, game::player::PlayerGameParam::s_pType);
IMAGE_ALIAS(0x84995360, game::player::PlayerGameParam::s_pTypeVtable);
IMAGE_ALIAS(0x84e426a8, game::apc::AttackPoint::s_pType);
IMAGE_ALIAS(0x8499acc8, game::apc::AttackPoint::s_pTypeVtable);
IMAGE_ALIAS(0x84df2850, game::apc::ActorPositionData::s_pType);
IMAGE_ALIAS(0x8499ace0, game::apc::ActorPositionData::s_pTypeVtable);
IMAGE_ALIAS(0x84df2860, game::apc::ActorPositionDataBase::s_pType);
IMAGE_ALIAS(0x84e49ec8, game::component::ActorPositionCalculatorParam::s_pType);
IMAGE_ALIAS(0x84e49b48, game::component::EquipmentUserParam::s_pType);
IMAGE_ALIAS(0x84994a38, game::component::EquipmentUserParam::s_pTypeVtable);
IMAGE_ALIAS(0x84df1198, engine::component::ComponentParamBase::s_pType);
IMAGE_ALIAS(0x84e43638, game::pActorPositionsType);
IMAGE_ALIAS(0x849b2150, game::pActorPositionsTypeVtable);
IMAGE_ALIAS(0x84e8c060, game::s_pPouchActorTables);
IMAGE_ALIAS(0x84e4bc00, game::ride::RidableSeatParam::s_pType);
IMAGE_ALIAS(0x84e5dd80, game::gfx::SpecialFxParm::s_pType);
IMAGE_ALIAS(0x84e5dd90, game::gfx::WarpParam::s_pType);
IMAGE_ALIAS(0x84e5e098, game::gfx::WarpUnitParam::s_pType);
IMAGE_ALIAS(0x84eb1200, engine::actor::ActorParam::s_pType);
IMAGE_ALIAS(0x84e52148, engine::component::LODParam::s_pType);
IMAGE_ALIAS(0x84e42848, game::activecameraalpha::OccludeGeometryParam::s_pType);
IMAGE_ALIAS(0x84e415b0, game::component::SwordBlurParam::s_pType);
IMAGE_ALIAS(0x84eb2cf0, engine::component::DestructionParam::s_pType);
IMAGE_ALIAS(0x84c7b488, engine::actor::ActorParam::s_pTypeVtable);
IMAGE_ALIAS(0x84eb1870, engine::actor::ActorSystemSetting::s_pType);
IMAGE_ALIAS(0x84df1978, engine::actor::GameParameterBase::s_pType);
IMAGE_ALIAS(0x84df44d0, engine::banc::BancParam::s_pType);
IMAGE_ALIAS(0x84eb2d00, engine::component::DestructionBehaviorParam::s_pType);
IMAGE_ALIAS(0x84e49228, game::bake::SceneExtraSubareaInfo::s_pType);
IMAGE_ALIAS(0x84e49290, game::bake::SceneLayerConfig::s_pType);
IMAGE_ALIAS(0x84e492a0, game::bake::SceneSubareaInfo::s_pType);
IMAGE_ALIAS(0x84df44c0, game::banc::GameBancParam::s_pType);
IMAGE_ALIAS(0x849a5ba0, game::banc::GameBancParam::s_pTypeVtable);
IMAGE_ALIAS(0x84e49d50, game::component::ActiveCameraAlphaParam::s_pType);
IMAGE_ALIAS(0x84e49aa8, game::component::ChemicalParam::s_pType);
IMAGE_ALIAS(0x84e4b0b0, game::component::LocalDepthShadowParam::s_pType);
IMAGE_ALIAS(0x84e41e08, game::foliage::ResFlower::s_pType);
IMAGE_ALIAS(0x84e41e60, game::foliage::ResFoliageScene::s_pType);
IMAGE_ALIAS(0x84e41ec8, game::foliage::ResForest::s_pType);
IMAGE_ALIAS(0x84e41ed8, game::foliage::ResForestTex::s_pType);
IMAGE_ALIAS(0x84e41e70, game::foliage::ResLodSetting::s_pType);
IMAGE_ALIAS(0x84e41fd8, game::foliage::ResModColor::s_pType);
IMAGE_ALIAS(0x84e42020, game::foliage::ResMoss::s_pType);
IMAGE_ALIAS(0x84e42140, game::foliage::ResShapeParamExtra::s_pType);
IMAGE_ALIAS(0x84e42218, game::foliage::ResShootBranch::s_pType);
IMAGE_ALIAS(0x84e42270, game::foliage::ResShootLeaf::s_pType);
IMAGE_ALIAS(0x84e422c8, game::foliage::ResShootLeafUndergrowth::s_pType);
IMAGE_ALIAS(0x84e42358, game::foliage::ResStone::s_pType);
IMAGE_ALIAS(0x84e41c90, game::foliage::ResTexArray::s_pType);
IMAGE_ALIAS(0x84e41ca0, game::foliage::ResTexName::s_pType);
IMAGE_ALIAS(0x84e42498, game::foliage::ResTurf::s_pType);
IMAGE_ALIAS(0x84e424a8, game::foliage::ResTurfTex::s_pType);
IMAGE_ALIAS(0x84e41658, game::gfx::HeightMapParam::s_pType);
IMAGE_ALIAS(0x84e5d3a0, game::gfx::LightTimeTableParam::s_pType);
IMAGE_ALIAS(0x84e5d498, game::gfx::LocalDepthShadowParam::s_pType);
IMAGE_ALIAS(0x84e5d4a8, game::gfx::LocalDepthShadowSetting::s_pType);
IMAGE_ALIAS(0x84e5d7b8, game::gfx::LocationalLightRigSetting::s_pType);
IMAGE_ALIAS(0x84e5d9b0, game::gfx::ModelLodParam::s_pType);
IMAGE_ALIAS(0x84e4b0d0, game::gfx::PolygonOffset::s_pType);
IMAGE_ALIAS(0x84e5dcf0, game::gfx::SceneShadingAnalyzerParam::s_pType);
IMAGE_ALIAS(0x84e5dd38, game::gfx::SceneShadowSetting::s_pType);
IMAGE_ALIAS(0x84e04d80, game::gfx::VolumeFogCommonParam::s_pType);
IMAGE_ALIAS(0x84e04da0, game::gfx::VolumeFogNoiseParam::s_pType);
IMAGE_ALIAS(0x84e5e1b0, game::gfx::WaterSurfaceSimulationParam::s_pType);
IMAGE_ALIAS(0x84e5e1f8, game::gfx::WetAreaParam::s_pType);
IMAGE_ALIAS(0x84e15778, game::sound::BgmBaseParam::s_pType);
IMAGE_ALIAS(0x84e93fa8, game::sound::BgmLostWoodParam::s_pType);
IMAGE_ALIAS(0x84a510b8, game::sound::BgmLostWoodParam::s_pTypeVtable);
IMAGE_ALIAS(0x84e15768, game::sound::BgmProcParam::s_pType);
IMAGE_ALIAS(0x84a510d0, game::sound::BgmProcParam::s_pTypeVtable);
IMAGE_ALIAS(0x84e93fc8, game::sound::DirectivityParam::s_pType);
IMAGE_ALIAS(0x84e93fd8, game::sound::DirectivityWithBackLobeParam::s_pType);
IMAGE_ALIAS(0x84bf0d38, game::sound::DirectivityWithBackLobeParam::s_pTypeVtable);
IMAGE_ALIAS(0x84e9de08, game::wm::PrequelDofMgrParam::s_pType);
IMAGE_ALIAS(0x84e9d1b8, game::wm::PrequelPrCloud::s_pType);
IMAGE_ALIAS(0x84e9d1c8, game::wm::ResDemoPalette::s_pType);
IMAGE_ALIAS(0x84df3778, engine::component::CameraParam::s_pType);
IMAGE_ALIAS(0x84df3768, game::component::GameCameraParam::s_pType);
IMAGE_ALIAS(0x849a1188, game::component::GameCameraParam::s_pTypeVtable);
IMAGE_ALIAS(0x84e40da0, game::wm::WmGlobalParam::s_pType);
IMAGE_ALIAS(0x84995360, game::wm::WmGlobalParam::s_pTypeVtable);
IMAGE_ALIAS(0x84e07d20, game::wm::WorldParam::s_pType);
IMAGE_ALIAS(0x84e41c50, pp::ComponentListBase::s_pType);
IMAGE_ALIAS(0x84e5d030, engine::pBakeLightParamType);
IMAGE_ALIAS(0x84e4ca70, engine::pLayer3DType);
IMAGE_ALIAS(0x84b682a0, engine::pLayer3DTypeVtable);
IMAGE_ALIAS(0x84e9f6f0, engine::pDirectProjectionType);
IMAGE_ALIAS(0x84dffa70, engine::pPerspectiveType);
IMAGE_ALIAS(0x849df440, engine::pPerspectiveTypeVtable);
IMAGE_ALIAS(0x84eb7dd8, gsys::s_pConsoleMode);
IMAGE_ALIAS(0x84eb7e38, gsys::s_pGameFlags);
IMAGE_ALIAS(0x84eb4840, gsys::s_pEventManager);
IMAGE_ALIAS(0x84ea2a68, gsys::s_pPictureSettings);
IMAGE_ALIAS(0x84eb1930, game::s_pPlacementGrid);   /* GOT slot 0x84c9f3e8 */
IMAGE_ALIAS(0x84eb7648, game::s_pSceneComponents);   /* GOT slot 0x84c9e178 */
IMAGE_ALIAS(0x8499a1f0, game::pSceneComponentTypeVtable);
IMAGE_ALIAS(0x84e0bb20, game::pRoomMapType);
IMAGE_ALIAS(0x84df3728, game::pPlayerComponent1fType);
IMAGE_ALIAS(0x84b38d40, game::s_PrecomputedCullingEntryVirtuals);
IMAGE_ALIAS(0x84e41108, game::s_pPrecomputedCulling);   /* GOT slot 0x84ca0980 */
IMAGE_ALIAS(0x84e571e8, game::s_pActorActionsState);   /* GOT slot 0x84c9dda0 */
IMAGE_ALIAS(0x84ea40e0, game::s_pEffectUserQueue);   /* GOT slot 0x84ca2bd0 */
IMAGE_ALIAS(0x84ea4118, game::s_pSoundUserQueue);   /* GOT slot 0x84ca0c38 */
IMAGE_ALIAS(0x84eb6888, gsys::s_pParamFileModule);   /* GOT slot 0x84ca0d18 */
IMAGE_ALIAS(0x84e8c088, gsys::s_TagIndices);   /* GOT slot 0x84c9f6c0 */
IMAGE_ALIAS(0x84eb1920, game::s_pGameFrame);   /* the game's frame counter's object (GOT slot 0x84ca40d0) */
IMAGE_ALIAS(0x84e40c08, game::s_pActorFadeGameState);
IMAGE_ALIAS(0x84eb5fe0, game::s_pPhysicsSystem);
IMAGE_ALIAS(0x84eb2f10, game::s_pHoldsTaker);
IMAGE_ALIAS(0x84eb5f40, game::s_pModuleListener);
IMAGE_ALIAS(0x84eb8250, game::s_pLateSwitch);
IMAGE_ALIAS(0x84e3f7a8, game::pActorModelLinkType);   /* the model units' step: the cast of the unit's model link */
IMAGE_ALIAS(0x84b301a0, game::pActorModelLinkTypeVtable);
IMAGE_ALIAS(0x84df2ab0, game::pActorType);   /* what a proc link's handle casts the proc to */
IMAGE_ALIAS(0x8499bc58, game::pActorTypeVtable);
IMAGE_ALIAS(0x84df11e8, game::pActorBaseType);
IMAGE_ALIAS(0x84994ae0, game::pActorBaseTypeVtable);
IMAGE_ALIAS(0x84e293b8, game::pActorQueryBoundsType);   /* the model units' step: the cast of the query block */
IMAGE_ALIAS(0x84aaae20, game::pActorQueryBoundsTypeVtable);
IMAGE_ALIAS(0x84e41cc0, engine::pActorModelResourceType);
IMAGE_ALIAS(0x84b38c28, engine::pActorModelResourceTypeVtable);
IMAGE_ALIAS(0x84eb1888, game::s_pActorModelGpuHeapHolder);
IMAGE_ALIAS(0x84c823c8, game::pActorModelBoneRecordVtable);
IMAGE_ALIAS(0x84eb19d0, gsys::s_pStageOwner);
IMAGE_ALIAS(0x84ea42a8, gsys::s_pNamedFlags);
IMAGE_ALIAS(0x84ea42a8, game::s_pGameData);
IMAGE_ALIAS(0x84e9ee58, gsys::s_pWaterObject878);
IMAGE_ALIAS(0x84e9f7c8, gsys::s_pReleaseQueue);
IMAGE_ALIAS(0x84e4d2c0, engine::pRenderSizeType);
IMAGE_ALIAS(0x84e5db08, engine::pBaseResolutionType);
IMAGE_ALIAS(0x84e5d1b8, engine::pResolutionModesType);
IMAGE_ALIAS(0x84e5d160, engine::pResolutionSetType);
IMAGE_ALIAS(0x84e5d108, engine::pResolutionLevelType);
IMAGE_ALIAS(0x84eb4b20, gsys::s_pFrameTimer);
IMAGE_ALIAS(0x84eb0d90, gsys::s_pThreadSystem);
IMAGE_ALIAS(0x84e9f668, gsys::s_pThreadRegistry);
IMAGE_ALIAS(0x84e9f498, sead::s_pHeapMgr);            /* sead::HeapMgr's instance (GOT slot 0x84c9dff0) */
IMAGE_ALIAS(0x84e9f400, sead::s_TaskHeapCount);       /* how many heaps a task has (sead's HeapArray's) */
IMAGE_ALIAS(0x84e9f248, sead::s_pFileDeviceMgr);      /* sead::FileDeviceMgr's instance (GOT slot 0x84ca3188) */
IMAGE_ALIAS(0x84b3fda8, sead::pFileHandleVtable);     /* sead::FileHandle's table (GOT slot 0x84ca2d18) */
IMAGE_ALIAS(0x83f39014, sead::cSinCosTable);          /* sead::Mathf's sine table (GOT slot 0x84c9efd8) */
IMAGE_ALIAS(0x84b590a8, gsys::s_ProbeStreamStateVirtuals);
IMAGE_ALIAS(0x84eb0f80, gsys::s_pProbeManager);       /* the probes' module (GOT slot 0x84ca0fa8) */
IMAGE_ALIAS(0x84eb0f20, gsys::s_pLightProbeStorage);  /* the scene's probe storage, f_80c5c450's (GOT slot 0x84cd92d8) */
IMAGE_ALIAS(0x83f1edd8, engine::pFirstLevelBorder);
IMAGE_ALIAS(0x84ea2840, gsys::s_pSystemPrograms);
IMAGE_ALIAS(0x84ea1ba8, agl::s_pPrimitiveTextures);
IMAGE_ALIAS(0x84e9f2b0, sead::s_MethodTreeMgrType);
IMAGE_ALIAS(0x84e9f320, agl::s_FrameMeter);           /* a sead singleton the frame body reads (GOT slot 0x84cb4840) */
IMAGE_ALIAS(0x84e415f0, agl::s_TickFrequency);        /* the tick frequency's static, and its guard */
IMAGE_ALIAS(0x84e415f8, agl::s_TickFrequencyGuard);
IMAGE_ALIAS(0x84d61fc8, agl::s_GlobalStep);           /* the global step agl::DisplayFrame::RunFrame stores */
IMAGE_ALIAS(0x84eb50a8, engine::pCameraNameOwner);
IMAGE_ALIAS(0x84baab18, engine::pLightSelectCopy);
IMAGE_ALIAS(0x84baaa70, engine::pLightUpdateView);
IMAGE_ALIAS(0x84baaaa8, engine::pLightGather);
IMAGE_ALIAS(0x84e5eb70, gsys::s_EmptyViewCamera);
IMAGE_ALIAS(0x84e5eab0, engine::pEmptyViewProjection);
IMAGE_ALIAS(0x84eb52e8, gsys::s_PipelineListeners);
IMAGE_ALIAS(0x84c2a0c8, engine::pEmptyShapeDraw);
IMAGE_ALIAS(0x84c297f8, engine::pEmptyViewObserver);
IMAGE_ALIAS(0x84c2a828, engine::pEmptyReflectionModels);
IMAGE_ALIAS(0x84babe38, engine::pEmptyDepthListener);
IMAGE_ALIAS(0x84baa3b0, engine::pEmptySmaaOutput);
IMAGE_ALIAS(0x84babcf8, engine::pMemberCallbackVirtuals);
IMAGE_ALIAS(0x84d611dc, gsys::s_FoliageLodBands);
IMAGE_ALIAS(0x84ea1dd0, engine::pGpuTimes);
IMAGE_FN(0x836cf230, f_gsys_DrawGpuTimesItem);   /* engine::addresses.pGpuTimesItemDraw */
IMAGE_FN(0x836cfac0, f_layer_item_method_nothing);   /* engine::addresses.pEmptyItemMethod */
IMAGE_ALIAS(0x84c36b98, engine::pPerfItemDelegateVtable);   /* the "Perf" layer item's delegate's (slot 0 agl::lyr::LayerItemCall::InvokeGpuTimesItem) */
IMAGE_ALIAS(0x84c226e0, engine::pLayerItemVtable);   /* agl::lyr::LayerItem's (GOT slot 0x84cac520 holds 0x84c226d0) */
IMAGE_ALIAS(0x84c228c8, engine::pLayerRendererArgVtable);   /* agl::lyr::LayerRenderer::InitArg's (GOT slot 0x84cb5858 holds 0x84c228b8) */
IMAGE_ALIAS(0x84e9f680, engine::pControllerMgr);   /* sead::ControllerMgr's instance* (GOT slot 0x84ca1b48) */
IMAGE_ALIAS(0x84c85aa0, engine::pMovieRendererVtable);
IMAGE_ALIAS(0x84baa028, engine::pGpuMemBlockVirtuals);  /* agl's GPU memory block's table ([GOT 0x84ca9c98] + 0x10: agl::NewGPUMemBlock, f_80521e20, gsys::LightProbeStorage::Create) */
IMAGE_ALIAS(0x84baa038, engine::pGpuMemBlockVtable);    /* an empty layer item method, which the item's delegate skips */
IMAGE_ALIAS(0x84c21b78, engine::pVertexBufferVirtuals);  /* agl::VertexBuffer::Destruct's table */
IMAGE_ALIAS(0x84c21b98, engine::pIndexStreamVirtuals);   /* agl::IndexStream::Destruct's table */
IMAGE_ALIAS(0x84c20228, engine::pVertexArrayVirtuals);    /* agl::VertexArray::Destruct's table */
IMAGE_ALIAS(0x84c22b88, engine::pOcclusionQueryVirtuals); /* agl::OcclusionQuery::Destruct's table */
IMAGE_ALIAS(0x84c22d28, engine::pOcclusionQueryMemoryVirtuals); /* the reports' block's table (gsys::QueryBlock::Allocate) */
IMAGE_ALIAS(0x83e246b4, engine::pOcclusionQueryName);   /* "agl::cull::OcclusionQuery" (gsys::QueryBlock::Allocate) */
IMAGE_ALIAS(0x84d6454c, gsys::s_FrameTime60);
IMAGE_ALIAS(0x84eb0e48, game::s_pHeapBudgets);
IMAGE_ALIAS(0x84e9f558, game::s_pLanguageSetting);
IMAGE_ALIAS(0x83f3a464, game::s_LanguageTable);
IMAGE_ALIAS(0x83f859f0, game::s_FallbackLanguageRows);
IMAGE_ALIAS(0x84d64548, gsys::s_UnitScale);           /* the world's unit scale (1; the system task's prepare sets it) */
IMAGE_ALIAS(0x84ea2998, gsys::s_pArenaSlots);           /* the arenas' slots (gsys::CommitCullArena, the render jobs' scratch; GOT slot 0x84cb5a10) */
IMAGE_ALIAS(0x84ea2cd0, gsys::s_OwnerlessDistanceRule);  /* 1: an instance with no LOD owner takes its LOD from its view depth (the instance culls' LOD choice) */
IMAGE_ALIAS(0x84ea2cc8, gsys::s_pQueryPool);            /* the occlusion queries' pool (cull_query_rotate, gsys::AllocQueryBlock's callers) */
/* the sun shadow's cull class functions (sun_shadow_cascade_ranges stores a pair by the bounding calc type; the cull
   compares with the plane tests' GOT slots 0x84cb5920 / 0x84cb5928, which hold their code as the game calls it) */
IMAGE_ALIAS(0x84c229a8, engine::pGpuTimestampSetVirtuals); /* gsys::GpuTimestampSet::Destruct's table */
IMAGE_ALIAS(0x84c1af40, engine::pGpuTimestampMemoryVirtuals); /* its memory block's (0x84c1af30 + 0x10) */
IMAGE_ALIAS(0x84c1aa90, engine::pGPUMemBlockVirtuals);   /* agl::GPUMemBlockBase's, which agl::GPUMemBlockBase::Destruct stores */
IMAGE_ALIAS(0x84c1f558, engine::pSmaaDescriptorsVirtuals);   /* vt_smaa_descriptors (gsys::SmaaRenderer::Table::Load) */
IMAGE_ALIAS(0x84c22640, engine::pTextureArenaVirtuals);  /* agl::DynamicTextureArena's (0x84c22630 + 0x10) */
IMAGE_ALIAS(0x83e0330b, engine::pUnusedBlockName);       /* "unused" (agl::DynamicTextureArena::Initialize) */
IMAGE_ALIAS(0x84c1ab20, engine::pPoolHeapVirtuals);        /* vt_gpu_pool_heap, which agl::detail::MemoryPoolHeapGroup::CreateBlock stores */
IMAGE_ALIAS(0x84c1abe8, engine::pPoolHeapFixedVirtuals);   /* vt_gpu_pool_heap_fixed */
IMAGE_ALIAS(0x84c1ac50, engine::pPoolHeapRangedVirtuals);  /* vt_gpu_pool_heap_ranged */
IMAGE_ALIAS(0x84c1ab88, engine::pPoolHeapGroupVirtuals);   /* agl::detail::MemoryPoolHeapMgr::LockGroup stores it: +0 agl::detail::MemoryPoolHeapGroup::Destruct, +8 the deleting one */
IMAGE_ALIAS(0x83d471ad, engine::pPoolRangeHeapName);       /* "gpu": the range heap's name agl::detail::MemoryPoolHeapGroup::CreateBlock gives */
IMAGE_ALIAS(0x83e26a1c, engine::pUnknownName);             /* "Unknown": the pool name of agl::TextureSamplerData::CreateRgba16Float's block */
IMAGE_ALIAS(0x83e3e954, engine::pTextureJpgInitializerName);   /* "agl::utl::TextureDataInitializerJPG": agl::utl::InitializeTextureFromJpg's blocks' name */
IMAGE_ALIAS(0x84c20150, engine::pHeapMemoryResourceVirtuals);  /* a sead heap's nn::MemoryResource adapter (agl::utl::InitializeTextureFromJpg's decoder) */
IMAGE_ALIAS(0x84c2f440, engine::pModelShaderSetVirtuals);
IMAGE_ALIAS(0x84c2a1e0, engine::pModelResourceVirtuals);             /* gsys::ModelResource's table (gsys::ModelResource::Destruct) */
IMAGE_ALIAS(0x84c2a208, engine::pModelResourceSecondVirtuals);       /* its second base's table in it */
IMAGE_ALIAS(0x84c23828, engine::pModelResourceSecondBaseVirtuals);   /* the second base's own table, stored at the end */
IMAGE_ALIAS(0x84c2a230, engine::pModelResourceMemberVirtuals);       /* the table its members +0x280, +0x288 get at the end */
IMAGE_ALIAS(0x84c28878, engine::pModelResourceBufferVirtuals);       /* the table its members +0xa0, +0xc0 get at the end */      /* gsys::ModelShaderSet's table (gsys::ModelShaderSet::Destruct stores it) */
IMAGE_ALIAS(0x83dae026, engine::pDynamicUniformBlockName); /* "agl::detail::DynamicUniformBlock" (agl::DynamicUniformBlock::Init) */
IMAGE_ALIAS(0x84c201c0, engine::pUniformBlockVirtuals); /* vt_uniform_block (GOT slot 0x84cb56f0 + 0x10): the blocks tera::Scene::Init makes */
IMAGE_ALIAS(0x84b4a8f8, engine::pFrustumVirtuals);       /* sead::Frustum's (GOT slot 0x84ca49f8 + 0x10): the cameras gsys::CreateViewBlocks makes */
IMAGE_ALIAS(0x84c29820, engine::pEnvWriteDummyVirtuals); /* sead::DummyDelegate1's, an environment block's empty write delegate (gsys::CreateViewBlocks) */
IMAGE_ALIAS(0x84ea2780, gsys::s_pPipelineManager);      /* the render pipelines' manager (GOT slot 0x84ca9cc0) */
IMAGE_ALIAS(0x84ea25f0, gsys::s_pSceneViewLayout);      /* the scene views' shared layout (GOT slot 0x84cb5a08) */
IMAGE_ALIAS(0x84ea285c, gsys::s_SystemTextureIds);      /* the 44 system textures' ids, as the views' texture tables look them up */
IMAGE_ALIAS(0x84c1aab0, engine::pStorageBlockVirtuals); /* vt_shader_storage_block (GOT slot 0x84cb4fc0 + 0x10): the foliage load's blocks, the depth picks' results blocks (gsys::DepthPicks::Create) */
IMAGE_ALIAS(0x84b44780, engine::pStorageBlockListVirtuals); /* a ring of storage blocks' table (GOT slot 0x84ca3428 + 0x10): gsys::FoliageUnitRecord::CreateTaskBlocks's */
IMAGE_ALIAS(0x83f0ff94, engine::pMeshPlacementRecordCounts); /* {5120, 65536, 4096}: gsys::FoliageMeshPlacement::Create's records by index */
IMAGE_ALIAS(0x83d9606e, engine::pTeraSceneHeapName);    /* "tera::Scene" (tera::Scene::Init's heap) */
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
/* nn::gfx's program members of a shader variation, in the order it takes them (nn::gfx::ResShaderContainer::Initialize: the first) */
IMAGE_ALIAS(0x84cf0008, engine::pGfxVariationProgramOffsets);
/* nn::gfx::InitializeShader's compile from source (libs/src/gfx/gfx_Shader.cpp): its static mutex, the mutex's guard, the
   mutex's destructor (the thunk of nn::os::FinalizeMutex it registers) and the executable's DSO handle */
IMAGE_ALIAS(0x84cf0030, nn::gfx::detail::s_ShaderCompileMutex);
IMAGE_ALIAS(0x84d68648, nn::gfx::detail::s_ShaderCompileMutexGuard);
IMAGE_FN(0x812c5670, f_gfx_shader_compile_mutex_finalize);   /* engine::addresses.pShaderCompileMutexFinalize */
IMAGE_ALIAS(0x848801b8, engine::pDsoHandle);
/* agl::ShaderProgram's vtable (GOT slot 0x84cb56d8 + 0x10): agl::ShaderProgramArchive::CreateWithOption's programs, agl::ShaderProgram::Destroy */
IMAGE_ALIAS(0x84c20090, engine::pShaderProgramVirtuals);
IMAGE_ALIAS(0x84c200b0, engine::pShaderVariationsVirtuals);
IMAGE_ALIAS(0x83f47b44, agl::s_TextureFormatInfos);
IMAGE_ALIAS(0x83f49570, engine::pSampleClassOffsets);
IMAGE_ALIAS(0x83f47554, agl::s_FormatSwizzles);
IMAGE_ALIAS(0x84e9f6c0, agl::s_GraphicsDepthMode);
IMAGE_ALIAS(0x84d65880, agl::lyr::s_ProfilerColors);
IMAGE_ALIAS(0x84e9f7ac, gsys::s_CoreIndexSlot);
IMAGE_ALIAS(0x84eb7e50, agl::s_RequestLogSlot);   /* agl::NoteRequestedPath reads it, f_80e4e6e0 allocates it */
IMAGE_ALIAS(0x84eb7648, gsys::s_pVolumeFogHistorySource);
IMAGE_ALIAS(0x84c2b9f0, engine::pLayer3DVirtuals);
IMAGE_ALIAS(0x84c17078, engine::pWindowBufferVirtuals);
IMAGE_ALIAS(0x84c18c70, engine::pPerspectiveVirtuals);
IMAGE_ALIAS(0x84c18d70, engine::pFrustumProjectionVirtuals);
IMAGE_ALIAS(0x84c18df0, engine::pDirectProjectionVirtuals);
/* the render pipeline's build (gsys_RenderPipelineBuild.cpp, gsys::RenderPipeline::Build) */
IMAGE_ALIAS(0x84c2f530, engine::pModelUnitBaseVtable);
IMAGE_ALIAS(0x84c30448, engine::pModelEventHandlerVtable);
IMAGE_ALIAS(0x84c28cc8, engine::pModelUnitVtable);
IMAGE_ALIAS(0x84c29008, engine::pModelUnitVtableC0);
IMAGE_ALIAS(0x84c29030, engine::pModelUnitVtable170);
IMAGE_ALIAS(0x84c288a0, engine::pModelGroupVtable);
IMAGE_ALIAS(0x84c288e0, engine::pModelGroupSecondaryVtable);
IMAGE_ALIAS(0x84c28850, engine::pModelInitHeapVtable);
IMAGE_ALIAS(0x84c289e8, engine::pAnimControllerVtable);
IMAGE_ALIAS(0x8489a9a0, engine::pSkeletalAnimVtable);
IMAGE_ALIAS(0x8489aa90, engine::pMaterialAnimVtable);
IMAGE_ALIAS(0x8489aa40, engine::pBoneVisibilityAnimVtable);
IMAGE_ALIAS(0x84c29848, engine::pDrawBlockSetVtable);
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
IMAGE_ALIAS(0x83e3efdc, engine::pParticlePassPreColorCopy);
IMAGE_ALIAS(0x83d3ac6d, engine::pParticlePassPostColorCopy);
IMAGE_ALIAS(0x83d7bc25, engine::pParticlePassColorCopyAfter);
IMAGE_ALIAS(0x83d7bc41, engine::pParticlePassReduceBuffer);
IMAGE_ALIAS(0x83d14e1a, engine::pParticlePassReduceBufferQuat);
IMAGE_ALIAS(0x83cf08f0, engine::pParticlePassOpa);
IMAGE_ALIAS(0x83caf27b, engine::pParticlePassDepthShadow);
IMAGE_ALIAS(0x83defa2e, engine::pParticlePassAfterToneMapping);
IMAGE_FN(0x8360a0b0, f_reflection_draw_models_cb);   /* the reflection's models-drawing callback's member function */
IMAGE_ALIAS(0x84c20f90, engine::pEnvDirectionalLightVtable);
IMAGE_ALIAS(0x84c20d20, engine::pEnvAmbientLightVtable);
IMAGE_ALIAS(0x84c20e58, engine::pEnvHemisphereLightVtable);
IMAGE_ALIAS(0x84c20b48, engine::pEnvFogVtable);
IMAGE_ALIAS(0x84ea1ad0, engine::pEnvIndexDirectionalLight);
IMAGE_ALIAS(0x84ea1ac0, engine::pEnvIndexAmbientLight);
IMAGE_ALIAS(0x84ea1ac8, engine::pEnvIndexHemisphereLight);
IMAGE_ALIAS(0x84ea1ab8, engine::pEnvIndexFog);
IMAGE_ALIAS(0x84c21470, engine::pEnvProjectorVtable);
IMAGE_ALIAS(0x84ea1b30, engine::pEnvIndexProjector);
IMAGE_ALIAS(0x84ea2678, engine::pShadowEntryKind);
IMAGE_ALIAS(0x84ea2848, gsys::s_SharedLocations);
IMAGE_ALIAS(0x84ea2de0, gsys::s_pSystemTask);
/* gsys's singletons made at boot (libs/src/gsys/gsys_SystemCreate.cpp): each class's disposer's table, its own, the disposer */
IMAGE_ALIAS(0x84c25220, gsys::s_GpuTimesDisposerVirtuals);
IMAGE_ALIAS(0x84c25240, gsys::s_GpuTimesVirtuals);
IMAGE_ALIAS(0x84ea1dc8, gsys::s_pGpuTimesDisposer);
IMAGE_ALIAS(0x84c28c88, gsys::s_SystemProgramsDisposerVirtuals);
IMAGE_ALIAS(0x84c28ca8, gsys::s_SystemProgramsVirtuals);
IMAGE_ALIAS(0x84ea2838, gsys::s_pSystemProgramsDisposer);
IMAGE_ALIAS(0x84c28c00, gsys::s_Singleton84ea2830DisposerVirtuals);
IMAGE_ALIAS(0x84c28c20, gsys::s_Singleton84ea2830Virtuals);
IMAGE_ALIAS(0x84ea2828, gsys::s_pSingleton84ea2830Disposer);
IMAGE_ALIAS(0x84ea2830, gsys::s_pSingleton84ea2830);
IMAGE_ALIAS(0x84c271f8, gsys::s_MinimumProgramsDisposerVirtuals);
IMAGE_ALIAS(0x84c27218, gsys::s_MinimumProgramsVirtuals);
IMAGE_ALIAS(0x84ea2628, gsys::s_pMinimumProgramsDisposer);
IMAGE_ALIAS(0x84ea2660, gsys::s_pMinimumPrograms);
IMAGE_ALIAS(0x84c2a088, gsys::s_ArenasDisposerVirtuals);
IMAGE_ALIAS(0x84c2a0a8, gsys::s_ArenasVirtuals);
IMAGE_ALIAS(0x84ea2990, gsys::s_pArenasDisposer);
IMAGE_ALIAS(0x84c27060, gsys::s_SceneViewLayoutDisposerVirtuals);
IMAGE_ALIAS(0x84c27080, gsys::s_SceneViewLayoutVirtuals);
IMAGE_ALIAS(0x84ea25e8, gsys::s_pSceneViewLayoutDisposer);
IMAGE_ALIAS(0x84c2a250, gsys::s_PictureSettingsDisposerVirtuals);
IMAGE_ALIAS(0x84c2a270, gsys::s_PictureSettingsVirtuals);
IMAGE_ALIAS(0x84ea2a60, gsys::s_pPictureSettingsDisposer);
IMAGE_ALIAS(0x84c339f0, gsys::s_BinaryCheckModelDisposerVirtuals);
IMAGE_ALIAS(0x84c33a10, gsys::s_BinaryCheckModelVirtuals);
IMAGE_ALIAS(0x84ea2d58, gsys::s_pBinaryCheckModelDisposer);
IMAGE_ALIAS(0x84ea2d60, gsys::s_pBinaryCheckModel);
IMAGE_ALIAS(0x84c228a8, agl::lyr::s_LayerRendererDisposerVirtuals);
IMAGE_ALIAS(0x84c228e8, agl::lyr::s_LayerRendererVirtuals);
IMAGE_ALIAS(0x84ea1ce8, agl::lyr::s_pLayerRendererDisposer);
IMAGE_ALIAS(0x84c227b0, agl::lyr::s_LayerDisplayVirtuals);
IMAGE_ALIAS(0x84c227d0, agl::lyr::s_LayerJobVirtuals);
IMAGE_ALIAS(0x84c1ff40, agl::lyr::s_WindowBlitVirtuals);
IMAGE_ALIAS(0x84c21d88, agl::lyr::s_LayerSystemDisposerVirtuals);
IMAGE_ALIAS(0x84c21da8, agl::lyr::s_LayerSystemVirtuals);
IMAGE_ALIAS(0x84ea1b68, agl::lyr::s_pLayerSystemDisposer);
IMAGE_ALIAS(0x84c338f8, agl::lyr::s_LayerProfilerDisposerVirtuals);
IMAGE_ALIAS(0x84c33918, agl::lyr::s_LayerProfilerVirtuals);
IMAGE_ALIAS(0x84ea2d48, agl::lyr::s_pLayerProfilerDisposer);
IMAGE_ALIAS(0x84c28a68, gsys::s_PipelineManagerDisposerVirtuals);
IMAGE_ALIAS(0x84c28a88, gsys::s_PipelineManagerVirtuals);
IMAGE_ALIAS(0x84ea2778, gsys::s_pPipelineManagerDisposer);
IMAGE_ALIAS(0x84c28ac8, gsys::s_GroupRecordsVirtuals);
IMAGE_ALIAS(0x84c28ae8, gsys::s_ModelTextureUserVirtuals);
IMAGE_ALIAS(0x84c28b38, gsys::s_DynamicResolutionVirtuals);
IMAGE_ALIAS(0x84c36c68, gsys::s_SystemSettingsVirtuals);
IMAGE_ALIAS(0x84c36c88, gsys::s_FrameJobVirtuals);
IMAGE_ALIAS(0x84c18770, sead::s_EventVirtuals);
IMAGE_ALIAS(0x84c22938, sead::s_JobQueueVirtuals);
/* the dynamic resolution's actions' tables (f_81136680), the display settings' and its listeners' (gsys_display_settings_construct) */
IMAGE_ALIAS(0x84c28b58, gsys::s_GpuTimeResolutionVirtuals);
IMAGE_ALIAS(0x84c28b90, gsys::s_GpuTimeValueActionVirtuals);
IMAGE_ALIAS(0x84c28bc8, gsys::s_GpuTimeFeatureActionVirtuals);
IMAGE_ALIAS(0x84c36cb0, gsys::s_DisplaySettingsVirtuals);
IMAGE_ALIAS(0x84c36cd0, gsys::s_FrameSizeListenerVirtuals);
IMAGE_ALIAS(0x84c36d20, gsys::s_ModeListenerVirtuals);
IMAGE_ALIAS(0x84ea2ea8, gsys::s_pVfxManager);
IMAGE_ALIAS(0x84c370b0, gsys::s_VfxManagerVirtuals);
IMAGE_ALIAS(0x84d630b8, gsys::s_VfxManagerConfig);
IMAGE_ALIAS(0x83dae701, gsys::VfxManagerName);
IMAGE_ALIAS(0x849a1930, gsys::DefaultWorldName);
IMAGE_ALIAS(0x84eb3030, gsys::s_pVfxGsysDefaults);
IMAGE_ALIAS(0x84994a90, game::s_ProcLinkVtable);       /* the links' vtable 0x84994a80, its address point */
IMAGE_ALIAS(0x84994b20, game::s_ProcLinkBaseVtable);   /* the base link's address point */
IMAGE_ALIAS(0x84c1b000, engine::pComputeListNames);
IMAGE_ALIAS(0x84ea18c0, engine::pCubeFaceBasis);
IMAGE_ALIAS(0x84c16a00, engine::pDrawTreeTagValue);

/* the texture manager (libs/src/agl/agl_TexturePoolContext.cpp, agl_TextureRequest.cpp) */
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
IMAGE_ALIAS(0x83d55462, gsys::pBakeTextureHolderName);        /* "NBake" (gsys::BakeRecordRange::RequestTextures) */
IMAGE_ALIAS(0x84ea1db0, agl::detail::s_pDrawFilter);               /* the draw filter's instance (GOT slot 0x84cb59c8) */
IMAGE_ALIAS(0x84ea1d90, agl::s_pScratchHeap);                 /* the texture work's scratch heap* (GOT slot 0x84ca9cb0); its +0x10 has agl::ShaderProgramArchive::CreateWithOption set up the source archive, its +0x80 the actor models' allocation context */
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
/* agl's singletons (libs/src/agl/agl_SystemCreate.cpp): each one's static disposer, its disposer's table, its own */
IMAGE_ALIAS(0x84e9fcb0, agl::s_pGraphicsSettingsDisposer);
IMAGE_ALIAS(0x84c1af80, agl::s_GraphicsSettingsDisposerVirtuals);
IMAGE_ALIAS(0x84c1afa0, agl::s_GraphicsSettingsVirtuals);
IMAGE_ALIAS(0x84e9fca0, agl::s_pRenderManagerDisposer);
IMAGE_ALIAS(0x84c1af60, agl::s_RenderManagerDisposerVirtuals);
IMAGE_ALIAS(0x84c1afc0, agl::s_RenderManagerVirtuals);
IMAGE_ALIAS(0x84e9fc70, agl::s_pFrameCounterDisposer);
IMAGE_ALIAS(0x84c1adb8, agl::s_FrameCounterDisposerVirtuals);
IMAGE_ALIAS(0x84c1add8, agl::s_FrameCounterVirtuals);
IMAGE_ALIAS(0x84ea1468, agl::s_pUniformRingDisposer);
IMAGE_ALIAS(0x84c1fb38, agl::s_UniformRingDisposerVirtuals);
IMAGE_ALIAS(0x84c1fb58, agl::s_UniformRingVirtuals);
IMAGE_ALIAS(0x84ea1b90, agl::s_pPrimitiveMeshesDisposer);
IMAGE_ALIAS(0x84c22418, agl::s_PrimitiveMeshesDisposerVirtuals);
IMAGE_ALIAS(0x84c22438, agl::s_PrimitiveMeshesVirtuals);
IMAGE_ALIAS(0x84ea1bc0, agl::s_pPrimitiveVertexArraysDisposer);
IMAGE_ALIAS(0x84c22660, agl::s_PrimitiveVertexArraysDisposerVirtuals);
IMAGE_ALIAS(0x84c22680, agl::s_PrimitiveVertexArraysVirtuals);
IMAGE_ALIAS(0x84ea1ba0, agl::s_pPrimitiveTexturesDisposer);
IMAGE_ALIAS(0x84c22498, agl::s_PrimitiveTexturesDisposerVirtuals);
IMAGE_ALIAS(0x84c224b8, agl::s_PrimitiveTexturesVirtuals);
IMAGE_ALIAS(0x84ea1880, agl::s_pSystemConstantsDisposer);
IMAGE_ALIAS(0x84c20050, agl::s_SystemConstantsDisposerVirtuals);
IMAGE_ALIAS(0x84c20070, agl::s_SystemConstantsVirtuals);
IMAGE_ALIAS(0x84ea1db8, agl::s_pSystemProgramsDisposer);
IMAGE_ALIAS(0x84c23ae8, agl::s_SystemProgramsDisposerVirtuals);
IMAGE_ALIAS(0x84c23b08, agl::s_SystemProgramsVirtuals);
IMAGE_ALIAS(0x84c200f0, agl::s_ShaderProgramArchiveVirtuals);
IMAGE_ALIAS(0x84ea1d88, agl::s_pScratchHeapDisposer);
IMAGE_ALIAS(0x84c23930, agl::s_ScratchHeapDisposerVirtuals);
IMAGE_ALIAS(0x84c23950, agl::s_ScratchHeapVirtuals);
IMAGE_ALIAS(0x84e9fc50, agl::detail::s_pMemoryPoolHeapMgrDisposer);
IMAGE_ALIAS(0x84c1aba8, agl::detail::s_MemoryPoolHeapMgrDisposerVirtuals);
IMAGE_ALIAS(0x84c1abc8, agl::detail::s_MemoryPoolHeapMgrVirtuals);
IMAGE_ALIAS(0x84ea1da8, agl::detail::s_pDrawFilterDisposer);
IMAGE_ALIAS(0x84c23aa8, agl::detail::s_DrawFilterDisposerVirtuals);
IMAGE_ALIAS(0x84c23ac8, agl::detail::s_DrawFilterVirtuals);
IMAGE_ALIAS(0x84ea2c70, agl::detail::s_pDynamicBlockAllocatorDisposer);
IMAGE_ALIAS(0x84c2ea58, agl::detail::s_DynamicBlockAllocatorDisposerVirtuals);
IMAGE_ALIAS(0x84c2ea78, agl::detail::s_DynamicBlockAllocatorVirtuals);
IMAGE_ALIAS(0x84ea2de8, agl::detail::s_pDebugResourceDisposer);
IMAGE_ALIAS(0x84c36c08, agl::detail::s_DebugResourceDisposerVirtuals);
IMAGE_ALIAS(0x84ea2df8, agl::detail::s_pPrimitiveVertexDisposer);
IMAGE_ALIAS(0x84c36c28, agl::detail::s_PrimitiveVertexDisposerVirtuals);
IMAGE_ALIAS(0x84c36c48, agl::detail::s_PrimitiveVertexVirtuals);
IMAGE_ALIAS(0x84ea1d78, agl::detail::s_pHostPcDisposer);
IMAGE_ALIAS(0x84c238f0, agl::detail::s_HostPcDisposerVirtuals);
IMAGE_ALIAS(0x84c23910, agl::detail::s_HostPcVirtuals);
IMAGE_ALIAS(0x84ea2cc0, agl::detail::s_pQueryPoolDisposer);
IMAGE_ALIAS(0x84c30470, agl::detail::s_QueryPoolDisposerVirtuals);
IMAGE_ALIAS(0x84c30490, agl::detail::s_QueryPoolVirtuals);
IMAGE_ALIAS(0x84ea2c78, agl::detail::s_pDynamicBlockAllocator);
IMAGE_ALIAS(0x84ea2df0, agl::detail::s_pDebugResource);
IMAGE_ALIAS(0x84ea2e00, agl::detail::s_pPrimitiveVertex);
IMAGE_ALIAS(0x84ea1d80, agl::detail::s_pHostPc);
/* GPU memory blocks' tables, a class for each use */
IMAGE_ALIAS(0x84c1af20, agl::s_RecordMemoryVirtuals);        /* what the GPU writes: the texture uses' records, the time stamps */
IMAGE_ALIAS(0x84c1b040, agl::s_ListMemoryVirtuals);          /* the driver queues' sync events', the list recorder's */
IMAGE_ALIAS(0x84c22458, agl::s_ShapeVertexMemoryVirtuals);   /* the primitive shapes' vertices */
IMAGE_ALIAS(0x84c226a0, agl::s_VertexMemoryVirtuals);        /* the attribute holder's vertex, agl::PrimitiveVertex's */
IMAGE_ALIAS(0x84baaca0, agl::s_IndexMemoryVirtuals);         /* the round primitive shapes' indices */
IMAGE_ALIAS(0x84c1ae28, agl::s_ImmediateListVirtuals);       /* the render manager's immediate list */
IMAGE_ALIAS(0x84c1aed0, agl::s_RenderManagerDelegateVirtuals);
IMAGE_ALIAS(0x84c22888, agl::lyr::s_ListRecorderVirtuals);   /* slot 1 agl::lyr::ListRecorder::Delete */
/* the units (libs/src/engine/engine_ResourceUnit.cpp) */
/* the defaults the engine's code compares an object's table's function with and runs inline (libs/src/engine/engine_ResourceClasses.cpp) */
IMAGE_FN(0x81144d30, f_engine_res_DrainResourceCountRing);
IMAGE_FN(0x80d5ba70, f_resource_unit_load_of_tag);
IMAGE_FN(0x836db430, f_engine_res_RunSecondJobOfTag);
IMAGE_FN(0x836db800, f_engine_res_ResourceMgr_RunLoadJob);     /* its members (group +0x360, +0x320, +0x478, +0x380) */
IMAGE_FN(0x836db580, f_engine_res_ResourceMgr_ClearCaches);
IMAGE_FN(0x801adae0, f_engine_res_ResourceMgr_CountQueuedUnits);
IMAGE_FN(0x801bfc10, f_engine_res_ResourceMgr_Update);
IMAGE_FN(0x801b6840, f_engine_res_PrepareResourceUnitLoad);   /* the units' load jobs' group function (libs' PrepareUnitLoad) */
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
IMAGE_ALIAS(0x84c797e0, agl::s_RetryThreadCallVirtuals);   /* agl::TexResMgr::Initialize's +0x258 member call table */
IMAGE_ALIAS(0x84c188d0, agl::s_DelegateThreadVirtuals);    /* sead::DelegateThread's table (f_8069db80) */
IMAGE_ALIAS(0x84c79830, agl::s_TexResOwnerVirtuals);       /* the manager's owner (+0x288) */
IMAGE_ALIAS(0x84c78010, tera::s_MoveOrderVirtuals);        /* the terrain's compactions' order's table (vt_tera_move_comparator) */
/* agl::TextureDataMgr (libs/src/agl/agl_TextureData.cpp, agl_TextureDataMgrInit.cpp, agl_TextureReplace.cpp) */
IMAGE_ALIAS(0x84ea17d8, agl::s_pTextureDataMgrHolder);        /* the manager's holder (a sead::IDisposer at its +0x430) */
IMAGE_ALIAS(0x84c1fc48, agl::s_TextureDataMgrHolderVirtuals); /* its table (f_80d322a0, f_83536e30) */
IMAGE_ALIAS(0x84c1fc68, agl::s_ThreadCallVirtuals);           /* sead's member call table of the Replace thread's call (+0x310) */
IMAGE_FN(0x83537580, f_agl_TextureDataMgr_OnReplaceMessage);               /* the Replace thread's call (+0x310): libs' OnReplaceMessage */
IMAGE_FN(0x8379a800, f_pool_allocator_range_malloc);          /* agl::MemoryPoolAllocatorMgr's callbacks, held in its NumberLineAllocator */
IMAGE_FN(0x8379a820, f_pool_allocator_range_free);
IMAGE_FN(0x83ad18e0, f_agl_TexResMgr_OnRetryMessage);                  /* the texture manager's retry thread's call (+0x258): libs' OnRetryMessage */
/* aglTextureDataMgr::CompactibleHeap (libs/src/agl/agl_CompactibleHeap.cpp) */
IMAGE_ALIAS(0x84c1fcb8, agl::s_CompactibleHeapVirtuals);      /* its table (agl::CompactibleHeap::Create) */
IMAGE_ALIAS(0x84c17bd0, agl::s_HeapBaseVirtuals);             /* its base's table (texheap_construct, agl::CompactibleHeap::Destroy) */
IMAGE_ALIAS(0x84c22988, tera::s_ResourceDataVirtuals);        /* tera's resource data (tera::ResourceData::Construct) */
IMAGE_DATA(0x84ea14a4, uint32_t, g_texture_pool_page);        /* the memory pools' page (agl::TextureDataMgr::InitializeHeap, texdata_replace_start) */
