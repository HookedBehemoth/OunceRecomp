// What the program around the translated code gives it: the tests have no game, so a call of it stops them
#include <cstdio>
#include <cstdlib>

#include "agl/agl_OcclusionDepth.h"
#include "engine/engine_CallList.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "game/game_PreActorBakes.h"
#include "game/game_PrecomputedCulling.h"
#include "gsys/gsys_BakeStream.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvCubeCapture.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_HeightMap.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneActors.h"
#include "gsys/gsys_SceneJobs.h"
#include "gsys/gsys_ShapeCull.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VolumeFog.h"
#include "gsys/gsys_Water.h"
#include "gsys/gsys_WorldEnv.h"
#include "nvn/nvn_ProcList.h"

namespace engine {

void Fatal(const char* pMessage) {
    std::fprintf(stderr, "fatal: %s\n", pMessage);
    std::abort();
}

CodeResult RunCode(const char* pName, const void*, const CodeRegisters&) {
    std::fprintf(stderr, "a call of the game's code: %s\n", pName);
    std::abort();
}


alignas(16) unsigned char pBakeLightParamType[4096] = {};
alignas(16) unsigned char pCubeQueryType[4096] = {};
alignas(16) unsigned char pCubeQueryTypeVtable[4096] = {};
alignas(16) unsigned char pLightExposureType[4096] = {};
alignas(16) unsigned char pRenderBufferType[4096] = {};
alignas(16) unsigned char pSettingsType[4096] = {};
alignas(16) unsigned char pSettingsTypeVtable[4096] = {};
alignas(16) unsigned char pWaterSurfaceType[4096] = {};
alignas(16) unsigned char pHeightMapParamType[4096] = {};
alignas(16) unsigned char pWaterSurfaceParamType[4096] = {};
alignas(16) unsigned char pParamTypeVtable[4096] = {};
alignas(16) unsigned char pHolderVtable[4096] = {};
alignas(16) unsigned char pHolderBaseVtable[4096] = {};
alignas(16) unsigned char pViewportVtable[4096] = {};
alignas(16) unsigned char pRenderBufferVtable[4096] = {};
alignas(16) unsigned char pColorTargetVtable[4096] = {};
const f32 pClearColor[64] = {};
alignas(16) unsigned char pRenderBufferTypeVtable[4096] = {};
alignas(16) unsigned char pWindowOwnerType[4096] = {};
alignas(16) unsigned char pWindowOwnerTypeVtable[4096] = {};
const f32 pBlitUnkA[64] = {};
const f32 pBlitUnkB[64] = {};
const f32 pSkyTableFill[64] = {};
const char pEmptyString[64] = {};
alignas(16) unsigned char pDefaultCamera[4096] = {};
alignas(16) unsigned char pDefaultProjection[4096] = {};
const char pConstantsBlockName[64] = {};
alignas(16) unsigned char pColorTargetVirtuals[4096] = {};
alignas(16) unsigned char pDepthTargetVirtuals[4096] = {};
alignas(16) unsigned char pCylinderQueryVtable[4096] = {};
alignas(16) unsigned char pBoxQueryVtable[4096] = {};
alignas(16) unsigned char pSphereQueryVtable[4096] = {};
alignas(16) unsigned char pFoliageStageType[4096] = {};
alignas(16) unsigned char pDeviceDepthScale[4096] = {};
alignas(16) unsigned char pDeviceDepthOffset[4096] = {};
alignas(16) unsigned char pLayer3DType[4096] = {};
alignas(16) unsigned char pLayer3DTypeVtable[4096] = {};
alignas(16) unsigned char pPerspectiveType[4096] = {};
alignas(16) unsigned char pPerspectiveTypeVtable[4096] = {};
alignas(16) unsigned char pStageParamType[4096] = {};
alignas(16) unsigned char pStageParamTypeVtable[4096] = {};
alignas(16) unsigned char pRenderSizeType[4096] = {};
alignas(16) unsigned char pBaseResolutionType[4096] = {};
alignas(16) unsigned char pResolutionModesType[4096] = {};
alignas(16) unsigned char pResolutionSetType[4096] = {};
alignas(16) unsigned char pResolutionLevelType[4096] = {};
alignas(16) unsigned char pLodParamType[4096] = {};
const f32 pFirstLevelBorder[64] = {};
const u8* const pCameraNameOwner = nullptr;
alignas(16) unsigned char pLightSelectCopy[4096] = {};
alignas(16) unsigned char pLightUpdateView[4096] = {};
alignas(16) unsigned char pLightGather[4096] = {};
alignas(16) unsigned char pEmptyViewProjection[4096] = {};
alignas(16) unsigned char pEmptyShapeDraw[4096] = {};
alignas(16) unsigned char pEmptyViewObserver[4096] = {};
alignas(16) unsigned char pEmptyReflectionModels[4096] = {};
alignas(16) unsigned char pEmptyDepthListener[4096] = {};
alignas(16) unsigned char pEmptySmaaOutput[4096] = {};
alignas(16) unsigned char pMemberCallbackVirtuals[4096] = {};
alignas(16) unsigned char pGpuTimeSource[4096] = {};
alignas(16) unsigned char pDebugMemberShapeDraw[4096] = {};
alignas(16) unsigned char pMemberShapeDraw[4096] = {};
alignas(16) unsigned char pCubeFilterVirtuals[4096] = {};
alignas(16) unsigned char pCaptureAllocatorVirtuals[4096] = {};
alignas(16) unsigned char pCaptureFormatsVirtuals[4096] = {};
const u32 pNvnFormats[64] = {};
const s32 pSampleClassOffsets[64] = {};
alignas(16) unsigned char pLayer3DVirtuals[4096] = {};
alignas(16) unsigned char pWindowBufferVirtuals[4096] = {};
alignas(16) unsigned char pPerspectiveVirtuals[4096] = {};
alignas(16) unsigned char pFrustumProjectionVirtuals[4096] = {};
alignas(16) unsigned char pDirectProjectionVirtuals[4096] = {};
alignas(16) unsigned char pEnvDirectionalLightVtable[4096] = {};
alignas(16) unsigned char pEnvAmbientLightVtable[4096] = {};
alignas(16) unsigned char pEnvHemisphereLightVtable[4096] = {};
alignas(16) unsigned char pEnvFogVtable[4096] = {};
alignas(16) unsigned char pEnvIndexDirectionalLight[4096] = {};
alignas(16) unsigned char pEnvIndexAmbientLight[4096] = {};
alignas(16) unsigned char pEnvIndexHemisphereLight[4096] = {};
alignas(16) unsigned char pEnvIndexFog[4096] = {};
const s16* const pShadowEntryKind = nullptr;
alignas(16) unsigned char pCameraLayers[4096] = {};
alignas(16) unsigned char pVfxAllocatorVirtuals[4096] = {};
const void* const pComputeListNames[64] = {};
const f32 pCubeFaceBasis[1][9] = {};
alignas(16) unsigned char pDrawTreeTagValue[4096] = {};

}  // namespace engine

namespace agl {

const s32 s_ViewportMode = 0;
const u32 s_GraphicsDepthMode = 0;

}  // namespace agl

namespace gsys {

const NamedFlagTable* const s_pNamedFlags = nullptr;
static const WaterObject878 s_StubWaterObject878{};
const WaterObject878* const s_pWaterObject878 = &s_StubWaterObject878;
static WaterHeightSource s_StubWaterHeightSource{};
WaterHeightSource* const s_pWaterHeightSource = &s_StubWaterHeightSource;
static EnvPlayer s_StubEnvPlayer{};
EnvPlayer* const s_pEnvPlayer = &s_StubEnvPlayer;
static const StageParamOwner s_StubStageOwner{};
const StageParamOwner* const s_pStageOwner = &s_StubStageOwner;
const RmGraphicsState* const s_pRmGraphicsState = nullptr;
const RmRoot* const s_pRmRoot = nullptr;
RmGsys* const s_pRmGsys = nullptr;
const EnvE898* const s_pEnvE898 = nullptr;
const EnvEvent* const s_pEnvEvent = nullptr;
VfxGsysState* const s_pVfxGsys = nullptr;
ResourceReleaseQueue* const s_pReleaseQueue = nullptr;
const void* const s_pCasterFallback = nullptr;
const void* const s_pViewSetupA = nullptr;
const void* const s_pViewSetupB = nullptr;
const sead::Camera* const s_pDefaultCamera = nullptr;
const CameraManager* const s_pCameraManager = nullptr;
const u64* const s_pCameraUserData = nullptr;
const char* const s_pOcarinaEventName = nullptr;
const VfxManager* const s_pVfxManager = nullptr;
const ThreadSystem* const s_pThreadSystem = nullptr;
const ThreadRegistry* const s_pThreadRegistry = nullptr;
const VolumeFogModeSource* const s_pVolumeFogModeSource = nullptr;
const VolumeFogHistorySource* const s_pVolumeFogHistorySource = nullptr;
const VfxGsysDefaults s_VfxGsysDefaults{};
const nn::os::TlsSlot s_CoreIndexSlot{};
static TextureViewManager s_StubTextureViewManager{};
TextureViewManager* const s_pTextureViewManager = &s_StubTextureViewManager;
static FoliageSystem s_StubFoliageSystem{};
FoliageSystem* const s_pFoliageSystem = &s_StubFoliageSystem;
static const FoliageLodSwitch s_StubFoliageLodSwitch{};
const FoliageLodSwitch* const s_pFoliageLodSwitch = &s_StubFoliageLodSwitch;
const FoliageLodBands s_FoliageLodBands{};
static FoliageRenderScene s_StubFoliageRenderScene{};
static FoliageGameScene s_StubFoliageGameScene{{}, &s_StubFoliageRenderScene};
const FoliageGameScene* const s_pFoliageGameScene = &s_StubFoliageGameScene;
const FoliageWindManager* const s_pFoliageWindManager = nullptr;
const FoliageEnvValues* const s_pFoliageEnvValues = nullptr;
const f32 s_DeviceZScale = 1.0f;
const f32 s_DeviceZOffset = 0.0f;
const u64 s_CubeViewportVtable = 0;
const f32 s_CubeFaceBasis[6][9] = {};
const u64 s_CubeDepthFormats[8] = {};
EnvCubeQuery* const s_pCubeDefaultQuery = nullptr;
const void* const s_pCubeQueryKey = nullptr;
const EnvCubeGraphics* const s_pCubeGraphics = nullptr;
DtaAllocator* const s_pCubeDtaAllocator = nullptr;
const agl::PrimitiveShapeMeshes* const s_pPrimitiveShapeMeshes = nullptr;
agl::PrimitiveShapeVertexArrays* const s_pPrimitiveShapeVertexArrays = nullptr;
const EnvCubeShaderRoot* const s_pCubeShaderRoot = nullptr;
const EnvCubeClearContext* const s_pCubeClearContext = nullptr;
const EnvCubeBakeTextureDefaults* const s_pCubeBakeTextureDefaults = nullptr;
const FrameTimer* const s_pFrameTimer = nullptr;
const SceneActorList* const s_pSceneActors = nullptr;
const SceneModelManager* const s_pSceneModels = nullptr;
ModelUnitRegistry* const s_pModelUnitRegistry = nullptr;
const u32* const s_pSceneFrameCounter = nullptr;
PhysicsWorld* const s_pPhysicsWorld = nullptr;
u8* const s_pIsLastOfEight = nullptr;
const BakeFocusOwner* const s_pBakeFocus = nullptr;
ProbeManager* const s_pProbeManager = nullptr;
const BakeManager* const s_pBakeManager = nullptr;
WorldManager* const s_pWorldManager = nullptr;
f32* const s_pRainRate = nullptr;
WorldGsys* const s_pWorldGsys = nullptr;
const s16 s_SkyObjectId = 0;
const char* const s_pJobPalettePath = nullptr;
const u8 s_OwnerlessDistanceRule = 1;
const u64 s_LoaderTlsLow = 0;
const u64 s_LoaderTlsHigh = 0;
const u64 s_CurrentTls = 0;
const agl::utl::ParameterTypeId s_LodParamType{};
const agl::utl::ParameterCastFn s_LodParamCast = nullptr;
const u64 s_QueryDevice = 0;
u32* const s_pQueryLiveBuffers = nullptr;
const u32 s_QueryAllocFrame = 0;
const u32 s_LodMemberOffset = 0;
const u32 s_QueryFrame = 0;
QueryPool* const s_pQueryPool = nullptr;
ModelVisibleEntry* s_pArenaCursor = nullptr;
const u32 s_FrameParity = 0;
const ArenaGlobals* const s_pArena = nullptr;
const u32 s_FrameHalf = 0;
const nn::g3d::ShapeMemberTable s_ShapeMembers{};

}  // namespace gsys

namespace game {

PlacementGrid* const s_pPlacementGrid = nullptr;
const PrecomputedCullingEvents* const s_pPrecomputedCullingEvents = nullptr;
const sead::Camera* const s_pCullingCamera = nullptr;
const GameData* const s_pGameData = nullptr;
BakeSystem* const s_pBakeSystem = nullptr;
const gsys::BakeOptionTable* const s_pBakeOptions = nullptr;
const nn::g3d::ShapeMemberTable* const s_pShapeMembers = nullptr;
const bool s_UsesBakeFileIndices = false;

}  // namespace game

extern "C" {

#define ENGINE_STUB(result, name, parameters, ...) \
    result hr_engine_##name parameters { std::abort(); }
ENGINE_FUNCTION_LIST(ENGINE_STUB)
ENGINE_VIRTUAL_LIST(ENGINE_STUB)
ENGINE_SYSTEM_LIST(ENGINE_STUB)
#undef ENGINE_STUB

#define NVN_STUB(result, name, parameters, ...) \
    result hr_nvn_##name parameters { return (result)0; }
NVN_PROC_LIST(NVN_STUB)
#undef NVN_STUB

#define NVN_FLOAT_STUB(name, parameters, ...) \
    void hr_nvn_##name parameters {}
NVN_FLOAT_PROC_LIST(NVN_FLOAT_STUB)
NVN_MIXED_PROC_LIST(NVN_FLOAT_STUB)
#undef NVN_FLOAT_STUB

#define ENGINE_SLOT_STUB(name) void* hr_##name = nullptr;
ENGINE_SLOT_LIST(ENGINE_SLOT_STUB)
#undef ENGINE_SLOT_STUB

alignas(16) unsigned char hr_pTerrainDescriptor[4096] = {};
alignas(16) unsigned char hr_pDefaultClearValues[4096] = {};
alignas(16) unsigned char hr_pNoBindingEntry[4096] = {};
alignas(16) unsigned char hr_pEmptyViewCamera[4096] = {};
alignas(16) unsigned char hr_pPipelineListeners[4096] = {};
alignas(16) unsigned char hr_pFormatInfos[4096] = {};
alignas(16) unsigned char hr_pFormatSwizzles[4096] = {};
alignas(16) unsigned char hr_pSharedLocations[4096] = {};

}  // extern "C"
