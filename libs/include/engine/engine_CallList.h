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
    ENGINE_CALL(void, vfx_emitter_construct, (void* pEmitter, const void* pOwner), pEmitter, pOwner) \
    ENGINE_CALL(void, sead_method_tree_call, (void* pNode), pNode) \
    ENGINE_CALL(void, gfx_immediate_wait, (void* pList), pList) \
    ENGINE_CALL(void*, heap_alloc, (uint64_t size, void* pHeap, int32_t align), size, pHeap, align)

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

#define ENGINE_DATA_LIST(ENGINE_DATA) \
    ENGINE_DATA(pBakeLightParamType) \
    ENGINE_DATA(pCubeQueryType) \
    ENGINE_DATA(pCubeQueryTypeVtable) \
    ENGINE_DATA(pLightExposureType) \
    ENGINE_DATA(pRenderBufferType) \
    ENGINE_DATA(pSettingsType) \
    ENGINE_DATA(pSettingsTypeVtable) \
    ENGINE_DATA(pWaterSurfaceType) \
    ENGINE_DATA(pHeightMapParamType) \
    ENGINE_DATA(pWaterSurfaceParamType) \
    ENGINE_DATA(pParamTypeVtable) \
    ENGINE_DATA(pInlineCommands) \
    ENGINE_DATA(pHolderVtable) \
    ENGINE_DATA(pHolderBaseVtable) \
    ENGINE_DATA(pViewportVtable) \
    ENGINE_DATA(pRenderBufferVtable) \
    ENGINE_DATA(pColorTargetVtable) \
    ENGINE_DATA(pClearColor) \
    ENGINE_DATA(pRenderBufferTypeVtable) \
    ENGINE_DATA(pWindowOwnerType) \
    ENGINE_DATA(pWindowOwnerTypeVtable) \
    ENGINE_DATA(pViewportMode) \
    ENGINE_DATA(pTerrainDescriptor) \
    ENGINE_DATA(pBlitUnkA) \
    ENGINE_DATA(pBlitUnkB) \
    ENGINE_DATA(pSkyTableFill) \
    ENGINE_DATA(pEmptyString) \
    ENGINE_DATA(pDefaultCamera) \
    ENGINE_DATA(pDefaultProjection) \
    ENGINE_DATA(pConstantsBlockName) \
    ENGINE_DATA(pColorTargetVirtuals) \
    ENGINE_DATA(pDepthTargetVirtuals) \
    ENGINE_DATA(pDefaultClearValues) \
    ENGINE_DATA(pCylinderQueryVtable) \
    ENGINE_DATA(pBoxQueryVtable) \
    ENGINE_DATA(pSphereQueryVtable) \
    ENGINE_DATA(pFoliageStageType) \
    ENGINE_DATA(pNoBindingEntry) \
    ENGINE_DATA(pDeviceDepthScale) \
    ENGINE_DATA(pDeviceDepthOffset) \
    ENGINE_DATA(pLayer3DType) \
    ENGINE_DATA(pLayer3DTypeVtable) \
    ENGINE_DATA(pPerspectiveType) \
    ENGINE_DATA(pPerspectiveTypeVtable) \
    ENGINE_DATA(pStageParamType) \
    ENGINE_DATA(pStageParamTypeVtable) \
    ENGINE_DATA(pRenderSizeType) \
    ENGINE_DATA(pBaseResolutionType) \
    ENGINE_DATA(pResolutionModesType) \
    ENGINE_DATA(pResolutionSetType) \
    ENGINE_DATA(pResolutionLevelType) \
    ENGINE_DATA(pLodParamType) \
    ENGINE_DATA(pFirstLevelBorder) \
    ENGINE_DATA(pCameraNameOwner) \
    ENGINE_DATA(pLightSelectCopy) \
    ENGINE_DATA(pLightUpdateView) \
    ENGINE_DATA(pLightGather) \
    ENGINE_DATA(pEmptyViewCamera) \
    ENGINE_DATA(pEmptyViewProjection) \
    ENGINE_DATA(pPipelineListeners) \
    ENGINE_DATA(pEmptyShapeDraw) \
    ENGINE_DATA(pEmptyViewObserver) \
    ENGINE_DATA(pEmptyReflectionModels) \
    ENGINE_DATA(pEmptyDepthListener) \
    ENGINE_DATA(pEmptySmaaOutput) \
    ENGINE_DATA(pMemberCallbackVirtuals) \
    ENGINE_DATA(pFoliageLodBands) \
    ENGINE_DATA(pGpuTimeSource) \
    ENGINE_DATA(pDebugMemberShapeDraw) \
    ENGINE_DATA(pMemberShapeDraw) \
    ENGINE_DATA(pCubeFilterVirtuals) \
    ENGINE_DATA(pCaptureAllocatorVirtuals) \
    ENGINE_DATA(pCaptureFormatsVirtuals) \
    ENGINE_DATA(pNvnFormats) \
    ENGINE_DATA(pFormatInfos) \
    ENGINE_DATA(pSampleClassOffsets) \
    ENGINE_DATA(pFormatSwizzles) \
    ENGINE_DATA(pGraphicsDepthMode) \
    ENGINE_DATA(pCoreSlot) \
    ENGINE_DATA(pFogHistorySource) \
    ENGINE_DATA(pFogModeSource) \
    ENGINE_DATA(pLayer3DVirtuals) \
    ENGINE_DATA(pWindowBufferVirtuals) \
    ENGINE_DATA(pPerspectiveVirtuals) \
    ENGINE_DATA(pFrustumProjectionVirtuals) \
    ENGINE_DATA(pDirectProjectionVirtuals) \
    ENGINE_DATA(pEnvDirectionalLightVtable) \
    ENGINE_DATA(pEnvAmbientLightVtable) \
    ENGINE_DATA(pEnvHemisphereLightVtable) \
    ENGINE_DATA(pEnvFogVtable) \
    ENGINE_DATA(pEnvIndexDirectionalLight) \
    ENGINE_DATA(pEnvIndexAmbientLight) \
    ENGINE_DATA(pEnvIndexHemisphereLight) \
    ENGINE_DATA(pEnvIndexFog) \
    ENGINE_DATA(pShadowEntryKind) \
    ENGINE_DATA(pSharedLocations) \
    ENGINE_DATA(pCameraLayers) \
    ENGINE_DATA(pVfxDefaults) \
    ENGINE_DATA(pVfxAllocatorVirtuals) \
    ENGINE_DATA(pComputeListNames) \
    ENGINE_DATA(pCubeFaceBasis) \
    ENGINE_DATA(pDrawTreeTagValue)
