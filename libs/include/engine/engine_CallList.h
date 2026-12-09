#pragma once

#include <stdint.h>

// What the translated code still runs in the game, one line each: ENGINE_CALL(result, name, parameters, arguments...).
// The list shrinks as functions are translated. Read as C and C++

// Functions of the game not translated yet, named as in the game's labels
#define ENGINE_FUNCTION_LIST(ENGINE_CALL) \
    ENGINE_CALL(uint32_t, game_data_bool, (const void* pTable, uint8_t* pOut, uint32_t hash), pTable, pOut, hash) \
    ENGINE_CALL(const void*, wm_global_param, (void), ) \
    ENGINE_CALL(void, grass_cut_owner_tell, (void* pOwner), pOwner) \
    ENGINE_CALL(const void*, projection_matrix, (void* pProjection), pProjection) \
    ENGINE_CALL(const uint8_t*, debug_clear_color, (void* pDebug), pDebug) \
    ENGINE_CALL(void, sead_method_tree_call, (void* pNode), pNode) \
    ENGINE_CALL(void, gfx_immediate_wait, (void* pList), pList) \
    ENGINE_CALL(void*, heap_alloc, (uint64_t size, void* pHeap, int32_t align), size, pHeap, align) \
    ENGINE_CALL(void, proc_link_use, (void* pOut, const void* pLink), pOut, pLink)

// Virtual functions of the game's classes: the code pointer from the object's table first
#define ENGINE_VIRTUAL_LIST(ENGINE_CALL) \
    ENGINE_CALL(void, delegate_invoke, (void* pCode, const void* pCallback, const void* pArgument), pCode, pCallback, pArgument)

// The operating system's calls, and what the renderer wants to be told
#define ENGINE_SYSTEM_LIST(ENGINE_CALL) \
    ENGINE_CALL(uint32_t, worker_index, (void), ) \
    ENGINE_CALL(void, fatal, (const char* pMessage), pMessage)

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
    ENGINE_PLACE(GBufferDrawnAlbedo) \
    ENGINE_PLACE(GBufferDrawnNormal) \
    ENGINE_PLACE(GBufferDrawnMaterialId) \
    ENGINE_PLACE(GBufferDrawnEmission) \
    ENGINE_PLACE(GBufferDrawnShadow) \
    ENGINE_PLACE(OutlineDepth) \
    ENGINE_PLACE(ReducedColor) \
    ENGINE_PLACE(ReducedQuarterColor) \
    ENGINE_PLACE(FrameCopy) \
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
    ENGINE_PLACE(SmaaOutput) \
    ENGINE_PLACE(TerrainNormalMap) \
    ENGINE_PLACE(SmaaTwoStep)

// The code addresses of the game's that libs compares with or calls (engine::Addresses), one a line. The C side
// (games/oot/patches/frame_spine.c) declares its struct from the same list and fills each field by name, so the two
// cannot drift apart: a row without its fill is a fatal at start, a fill without its row a compile error
#define ENGINE_ADDRESS_LIST(ENGINE_ADDRESS) \
    ENGINE_ADDRESS(pImageBegin) /* the game's image */ \
    ENGINE_ADDRESS(pImageEnd) \
    ENGINE_ADDRESS(pShadowBias) /* the same (LocalShadowManager::DrawBiasPerShape) */ \
    ENGINE_ADDRESS(pDebugShapeDraw) /* the same (the debug passes') */ \
    ENGINE_ADDRESS(pVfxBindFunction) /* the code that binds the engine's resources for an effect draw (gsys::BindVfxSystem) */ \
    ENGINE_ADDRESS(pScenePrepare) /* the code of members of the scene that the pipeline's lists call, translated here */ \
    ENGINE_ADDRESS(pSceneBeforeWater) \
    ENGINE_ADDRESS(pScenePhase) \
    ENGINE_ADDRESS(pSceneEnd) \
    ENGINE_ADDRESS(pSceneColorCopy) \
    ENGINE_ADDRESS(pStaticShadowBias) /* the code of a pass key's delegate (LocalShadowManager::DrawStaticBiasPerShape) */ \
    /* Code of the game, to compare with */ \
    ENGINE_ADDRESS(pCascadeJobCall) /* the sun shadow's: a cascade's jobs called */ \
    ENGINE_ADDRESS(pObserverNothing) /* function objects' functions that do nothing */ \
    ENGINE_ADDRESS(pVfxNothingA) \
    ENGINE_ADDRESS(pVfxNothingB) \
    ENGINE_ADDRESS(pDirectCameraUpdate) /* the code of a camera whose matrix is given */ \
    ENGINE_ADDRESS(pNotBoundA) /* the empty function object classes' test */ \
    ENGINE_ADDRESS(pNotBoundB) \
    ENGINE_ADDRESS(pNotBoundC) \
    ENGINE_ADDRESS(pStubShapeCount) /* stub models' count of items */ \
    ENGINE_ADDRESS(pStubBlendDraw) /* ... their draws: a blend state, and those that draw nothing */ \
    ENGINE_ADDRESS(pStubNothingA) \
    ENGINE_ADDRESS(pStubNothingB) \
    ENGINE_ADDRESS(pStubNothingC) \
    ENGINE_ADDRESS(pStubNothingD) \
    /* nn::gfx's shader file: its code's pool, a program's shader made and ended */ \
    ENGINE_ADDRESS(pGfxShaderBinaryPoolInit) \
    ENGINE_ADDRESS(pGfxShaderInitialize) \
    ENGINE_ADDRESS(pGfxShaderFinalize) \
    ENGINE_ADDRESS(pVfxTextureInit) \
    ENGINE_ADDRESS(pVfxTextureViewInfoDefault) \
    ENGINE_ADDRESS(pVfxTextureViewInit) \
    ENGINE_ADDRESS(pVfxTextureFinalize) \
    ENGINE_ADDRESS(pVfxTextureViewFinalize) \
    /* The game's links to procs (game::ProcLink), and what gsys' blur module asks the game */ \
    ENGINE_ADDRESS(pProcLinkCopy) \
    ENGINE_ADDRESS(pProcLinkAcquire) \
    ENGINE_ADDRESS(pProcLinkRelease) \
    ENGINE_ADDRESS(pAnimationName) \
    ENGINE_ADDRESS(pMatrixSlerp) \
    /* gsys' EmissionSettings: DisableIndoors' up-ray (a frame heap, the query's context made and ended, the cast) and a */ \
    /* ground contact's XLink event */ \
    ENGINE_ADDRESS(pFrameHeapCreate) \
    ENGINE_ADDRESS(pQueryContextInit) \
    ENGINE_ADDRESS(pQueryContextEnd) \
    ENGINE_ADDRESS(pEmissionRayCast) \
    ENGINE_ADDRESS(pXLinkEmit) \
    /* gsys' model renderer: an effect model's resource asked for (found, else its load started), a model of the scene's */ \
    /* pool made and given back */ \
    ENGINE_ADDRESS(pEffectModelRequest) \
    ENGINE_ADDRESS(pEffectModelCreate) \
    ENGINE_ADDRESS(pEffectModelRelease) \
    /* sead::FileDeviceMgr::tryOpen (its path's device found by code the lift demotes: no typed call) */ \
    ENGINE_ADDRESS(pFileDeviceMgrTryOpen)

// Addresses in the game's image that its global offset table holds, one a line (games/oot/patches/spine_addresses.h: where)
#define ENGINE_SLOT_LIST(ENGINE_SLOT) \
    ENGINE_SLOT(pMemoryCallback) \
    ENGINE_SLOT(pResidencyFill) \
    ENGINE_SLOT(pLayerJobRun) \
    ENGINE_SLOT(pItemInvoke) \
    ENGINE_SLOT(pItemDrawLayer3d) \
    ENGINE_SLOT(pUniformBlockBindStage) \
    ENGINE_SLOT(pStorageBlockBindStage) \
    ENGINE_SLOT(pColorTargetUpdate) \
    ENGINE_SLOT(pColorTextureChanged) \
    ENGINE_SLOT(pDepthTextureChanged) \
    ENGINE_SLOT(pDepthTargetUpdate) \
    ENGINE_SLOT(pDrawShapeItem) \
    ENGINE_SLOT(pDrawInstancedItem) \
    ENGINE_SLOT(pDrawDelegateItem) \
    ENGINE_SLOT(pDrawOwnerItem) \
    ENGINE_SLOT(pDrawEffectItem) \
    ENGINE_SLOT(pDrawPipelineItem) \
    ENGINE_SLOT(pEffectsNoCallback) \
    ENGINE_SLOT(pEffectsWait) \
    ENGINE_SLOT(pUnitShapeCount) \
    ENGINE_SLOT(pDrawFoliageShape) \
    ENGINE_SLOT(pBlockAlignment) \
    ENGINE_SLOT(pStorageBlockBarrier) \
    ENGINE_SLOT(pStorageBlockFlush) \
    ENGINE_SLOT(pFoliageObjectDispatch) \
    ENGINE_SLOT(pStorageBlockAlignment) \
    ENGINE_SLOT(pBlockBindUniform) \
    ENGINE_SLOT(pBlockBindStorage) \
    ENGINE_SLOT(pLayerRenderer) \
    ENGINE_SLOT(pPipelineManager) \
    ENGINE_SLOT(pPrimitiveTextures) \
    ENGINE_SLOT(pProbeAddresses) \
    ENGINE_SLOT(pScaledDrawPrograms) \
    ENGINE_SLOT(pVfxManager) \
    ENGINE_SLOT(pCameraManager) \
    ENGINE_SLOT(pRandom) \
    ENGINE_SLOT(pVfxGsys) \
    ENGINE_SLOT(pGraphicsDevice) \
    ENGINE_SLOT(pRenderManager) \
    ENGINE_SLOT(pRecordOptions) \
    ENGINE_SLOT(pAglPrograms) \
    ENGINE_SLOT(pDynamicTextures) \
    ENGINE_SLOT(pEventCounter) \
    ENGINE_SLOT(pDisplayRenderer) \
    ENGINE_SLOT(pProfiler) \
    ENGINE_SLOT(pDrawGlobals) \
    ENGINE_SLOT(pTerrainManager) \
    ENGINE_SLOT(pWorld) \
    ENGINE_SLOT(pLayerSystem) \
    ENGINE_SLOT(pPipelineList) \
    ENGINE_SLOT(pPrimitiveVertexArrays) \
    ENGINE_SLOT(pPrimitiveMeshes) \
    ENGINE_SLOT(pBlitOverlay) \
    ENGINE_SLOT(pSystemConstants) \
    ENGINE_SLOT(pUniformRing) \
    ENGINE_SLOT(pFrameCounter) \
    ENGINE_SLOT(pTiledCache) \
    ENGINE_SLOT(pArenaSlots) \
    ENGINE_SLOT(pConsoleMode) \
    ENGINE_SLOT(pGameFlags) \
    ENGINE_SLOT(pStageHolder) \
    ENGINE_SLOT(pPictureSettings) \
    ENGINE_SLOT(pStageOwner) \
    ENGINE_SLOT(pReleaseQueue) \
    ENGINE_SLOT(pFrameTimer) \
    ENGINE_SLOT(pSceneStorage) \
    ENGINE_SLOT(pSystemPrograms) \
    ENGINE_SLOT(pSystemTextures) \
    ENGINE_SLOT(pDrawTreeTag) \
    ENGINE_SLOT(ppFrameRing)
