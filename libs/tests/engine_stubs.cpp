// What the program around the translated code gives it: the tests have no game, so a call of it stops them
#include <cstdio>
#include <cstdlib>

#include "agl/agl_OcclusionDepth.h"
#include "engine/engine_CallList.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvCubeCapture.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_HeightMap.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "gsys/gsys_VolumeFog.h"
#include "gsys/gsys_Water.h"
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

void CountVfx(VfxCount, s64, const char*) {}
void DeviationRan(const char*) {}

}  // namespace engine

namespace agl {

const sead::DeviceRotation s_ViewportMode = sead::DeviceRotation::kNone;
const u32 s_GraphicsDepthMode = 0;

}  // namespace agl

namespace gsys {

const NamedFlagTable* const s_pNamedFlags = nullptr;
static const WaterObject878 s_StubWaterObject878{};
const WaterObject878* const s_pWaterObject878 = &s_StubWaterObject878;
static WaterHeightSource s_StubWaterHeightSource{};
WaterHeightSource* const s_pWaterHeightSource = &s_StubWaterHeightSource;
static EnvPlayer s_StubEnvPlayer{};
extern EnvPlayer* const s_pEnvPlayer = &s_StubEnvPlayer;
static const StageParamOwner s_StubStageOwner{};
const StageParamOwner* const s_pStageOwner = &s_StubStageOwner;
const RmGraphicsState* const s_pRmGraphicsState = nullptr;
const RmRoot* const s_pRmRoot = nullptr;
RmGsys* const s_pRmGsys = nullptr;
const EnvE898* const s_pEnvE898 = nullptr;
const EnvEvent* const s_pEnvEvent = nullptr;
VfxGsysState s_StubVfxGsys;
VfxGsysState* const s_pVfxGsys = &s_StubVfxGsys;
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
static const ThreadRegistry s_StubThreadRegistry{};   // the thread's slot is 0
const ThreadRegistry* const s_pThreadRegistry = &s_StubThreadRegistry;
const VolumeFogModeSource* const s_pVolumeFogModeSource = nullptr;
const VolumeFogHistorySource* const s_pVolumeFogHistorySource = nullptr;
static const VfxGsysDefaults s_StubVfxGsysDefaults{};
const VfxGsysDefaults* const s_pVfxGsysDefaults = &s_StubVfxGsysDefaults;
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
extern agl::PrimitiveShapeVertexArrays* const s_pPrimitiveShapeVertexArrays = nullptr;
const EnvCubeShaderRoot* const s_pCubeShaderRoot = nullptr;
const EnvCubeClearContext* const s_pCubeClearContext = nullptr;
const EnvCubeBakeTextureDefaults* const s_pCubeBakeTextureDefaults = nullptr;
const u8 s_OwnerlessDistanceRule = 0;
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
static const ArenaGlobals s_StubArenaGlobals{};
const ArenaGlobals* const s_pArena = &s_StubArenaGlobals;
void ReportVfxLightPools(void*) {}
void CalcFluidArea(void*) {}
void UnregisterFluidArea(void*) {}

}  // namespace gsys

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
