#pragma once

#include <stdint.h>

// What the translated code still runs in the game, one line each: ENGINE_CALL(result, name, parameters, arguments...).
// The list shrinks as functions are translated. Read as C and C++

// Functions of the game not translated yet, named as in the game's labels. The others are GUEST_CALL declarations
// (docs/boundary.md); proc_link_use returns its result through x8, a class the boundary's calls cannot return
#define ENGINE_FUNCTION_LIST(ENGINE_CALL) \
    ENGINE_CALL(void, proc_link_use, (void* pOut, const void* pLink), pOut, pLink)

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
    ENGINE_PLACE(MovieLuma) \
    ENGINE_PLACE(MovieChroma) \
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
    ENGINE_PLACE(SmaaTwoStep) \
    ENGINE_PLACE(ColorCopyCapture) \
    ENGINE_PLACE(FilterAATemp) \
    ENGINE_PLACE(FilterAALuma) \
    ENGINE_PLACE(FilterAAReduce) \
    ENGINE_PLACE(TerrainPolish) \
    ENGINE_PLACE(LineMapStencil) \
    ENGINE_PLACE(LineMapStencilLines) \
    ENGINE_PLACE(LineMapComputeLines) \
    ENGINE_PLACE(LineMapEdgeStorage) \
    ENGINE_PLACE(LineMapLines) \
    ENGINE_PLACE(LineMapWeights) \
    ENGINE_PLACE(LineMapScreen) \
    ENGINE_PLACE(LineMapLuma) \
    ENGINE_PLACE(SkyBakeIrradiance) \
    ENGINE_PLACE(SkyBakeRayleigh) \
    ENGINE_PLACE(SkyBakeMie) \
    ENGINE_PLACE(SkyBakeDeltaJ)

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
    /* Code of the game that libs stores where the game's code calls it */ \
    ENGINE_ADDRESS(pGraphicsAllocate) /* the graphics library's allocator functions (nv::SetGraphicsAllocator's) */ \
    ENGINE_ADDRESS(pGraphicsFree) \
    ENGINE_ADDRESS(pGraphicsReallocate) \
    ENGINE_ADDRESS(pDevtoolsAllocate) /* the developer tools' over the SDK allocator */ \
    ENGINE_ADDRESS(pDevtoolsFree) \
    ENGINE_ADDRESS(pDevtoolsReallocate) \
    ENGINE_ADDRESS(pPresentThreadMethod) /* the Presentation Thread's member function (its delegate's) */ \
    ENGINE_ADDRESS(pNvnDebugCallback) /* NVN's debug layer's callback */ \
    ENGINE_ADDRESS(pGraphicsDeviceNoOp) /* the graphics device's delegate's method, which does nothing */ \
    ENGINE_ADDRESS(pPrimaryMemoryCallback) /* the primary command buffer's memory callback (code that returns) */ \
    ENGINE_ADDRESS(pSunShadowBoxPlanes) /* the sun shadow's cull class functions (SetCullTests stores a pair) */ \
    ENGINE_ADDRESS(pSunShadowSpherePlanes) \
    ENGINE_ADDRESS(pSunShadowBoxBounds) \
    ENGINE_ADDRESS(pSunShadowSphereBounds) \
    ENGINE_ADDRESS(pSunShadowBoxLightFit) \
    ENGINE_ADDRESS(pSunShadowSphereLightFit) \
    ENGINE_ADDRESS(pSunShadowBoxRecordBounds) \
    ENGINE_ADDRESS(pSunShadowSphereRecordBounds) \
    ENGINE_ADDRESS(pSunShadowBoxAll) \
    ENGINE_ADDRESS(pSunShadowSphereAll) \
    ENGINE_ADDRESS(pGpuTimesItemDraw) /* perf_item_draw: the "Perf" layer item's method (the system task's prepare's) */ \
    ENGINE_ADDRESS(pFrameSubmit) /* submit_waiting_and_handle: the frame's submit delegate's function (the same) */

// Addresses in the game's image that its global offset table holds, one a line (games/oot/patches/spine_addresses.h: where)
#define ENGINE_SLOT_LIST(ENGINE_SLOT) \
    ENGINE_SLOT(pMemoryCallback) \
    ENGINE_SLOT(pItemDrawLayer3d) \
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
    ENGINE_SLOT(pFoliageObjectDispatch) \
    ENGINE_SLOT(pLayerRenderer) \
    ENGINE_SLOT(pPipelineManager) \
    ENGINE_SLOT(pVfxManager) \
    ENGINE_SLOT(pCameraManager) \
    ENGINE_SLOT(pRandom) \
    ENGINE_SLOT(pVfxGsys) \
    ENGINE_SLOT(pGraphicsDevice) \
    ENGINE_SLOT(pRenderManager) \
    ENGINE_SLOT(pRecordOptions) \
    ENGINE_SLOT(pAglPrograms) \
    ENGINE_SLOT(pDynamicTextures) \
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
    ENGINE_SLOT(pArenaSlots) \
    ENGINE_SLOT(pConsoleMode) \
    ENGINE_SLOT(pGameFlags) \
    ENGINE_SLOT(pEventManager) \
    ENGINE_SLOT(pPictureSettings) \
    ENGINE_SLOT(pStageOwner) \
    ENGINE_SLOT(pReleaseQueue) \
    ENGINE_SLOT(pFrameTimer) \
    ENGINE_SLOT(pSceneStorage) \
    ENGINE_SLOT(pSystemPrograms) \
    ENGINE_SLOT(pSystemTextures) \
    ENGINE_SLOT(pDrawTreeTag)
