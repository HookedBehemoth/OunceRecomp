// What the program around the translated code gives it: the tests have no game, so a call of it stops them
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "agl/agl_TextureData.h"
#include "ounce/ounce_Texels.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_GameLayer.h"
#include "sead/sead_Framework.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_PipelineListener.h"
#include "gsys/gsys_MaterialBind.h"
#include "agl/agl_GraphicsSettings.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "engine/engine_CallList.h"
#include "engine/engine_System.h"
#include "gsys/gsys_BakeStream.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvCubeCapture.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_GameState.h"
#include "gsys/gsys_HeightMap.h"
#include "gsys/gsys_ModelResource.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_SystemPrograms.h"
#include "gsys/gsys_SystemTask.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "gsys/gsys_VolumeFog.h"
#include "gsys/gsys_Water.h"
#include "nn/gfx/gfx_Texture.h"
#include "nvn/nvn_ProcList.h"
#include "tera/tera_GroundDraw.h"

/// the program's ticks (runtime/hos_process.c in the game): 31.25 MHz from the first call
extern "C" uint64_t hos_ticks(void) {
    static const uint64_t s_Base = [] {
        timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return uint64_t(ts.tv_sec) * 1000000000ull + uint64_t(ts.tv_nsec);
    }();
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t(ts.tv_sec) * 1000000000ull + uint64_t(ts.tv_nsec) - s_Base) / 32;
}

/// the monotonic clock in ns (runtime/os_*.c in the game; ounce_Log.cpp's times)
extern "C" int64_t os_now_ns(void) {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000000000ll + int64_t(ts.tv_nsec);
}

/// the settings (runtime/settings.c in the game): the tests run with none given, each its default of 0 (debug.rand off)
extern "C" int64_t setting_int(int) { return 0; }
/// the host's log (ounce_Log.cpp in the game): the tests have none
extern "C" void hos_log(const char*, ...) {}
extern "C" int hos_log_switch(int) { return 0; }
/// the world's freeze and the GPU's finish (the game's patches and the renderer): the tests have neither
extern "C" int game_frozen_frames(void) { return -1; }

namespace engine {

void Fatal(const char* pMessage) {
    std::fprintf(stderr, "fatal: %s\n", pMessage);
    std::abort();
}

void CountVfx(VfxCount, s64, const char*) {}
void DeviationRan(const char*) {}
sead::Random* const s_pRandom = nullptr;
void BeginPoolRole(PoolRole, const char*) {}
void EndPoolRole() {}

}  // namespace engine

namespace nn::gfx {

/// the host's texture events (ounce_TextureStore.cpp and its neighbours in the game): the tests have no back end. Weak:
/// a test may count them (test_texres.cpp)
void OnFileTextureInitialize(const ResTexture&) {}

}  // namespace nn::gfx

namespace agl {

__attribute__((weak)) bool OnTextureLoad(TextureDataUnit&, const void*, bool) { return false; }
__attribute__((weak)) void OnTextureInitialized(TextureDataUnit&, const void*, bool) {}
__attribute__((weak)) void OnTextureRebind(TextureDataUnit&, const TexData&) {}
__attribute__((weak)) void SetTextureMoving(const void*) {}
__attribute__((weak)) void OnTextureCached(TextureDataUnit&, bool) {}
__attribute__((weak)) void OnTextureDestroyed(TextureDataUnit&) {}
__attribute__((weak)) u64 GetTextureEvictionThreshold(u64, u64 threshold) { return threshold; }
__attribute__((weak)) void CopyMovedBytes(u64 to, u64 from, u64 size) {
    std::memmove(reinterpret_cast<void*>(to), reinterpret_cast<const void*>(from), size);
}

}  // namespace agl

namespace ounce {
__attribute__((weak)) bool HandOverStorageTexels(const agl::TextureData&, const void*, u64) { return true; }
__attribute__((weak)) void HandOverWrittenStorage(const agl::TextureData&) {}
__attribute__((weak)) void HandOverTile(const agl::TextureData&, TileEvent) {}
__attribute__((weak)) void MarkTileWritten(const tera::ResourceData*) {}
__attribute__((weak)) bool TakeTileWritten(const tera::ResourceData*) { return false; }
}  // namespace ounce

namespace sead {
RuntimeTypeInfo s_MethodTreeMgrType;
}  // namespace sead

namespace agl {
const TextureFormatInfo s_TextureFormatInfos[0x100] = {};
const FormatSwizzle s_FormatSwizzles[0x100] = {};
const RenderBufferClearValues s_DefaultClearValues = {};
}  // namespace agl

namespace gsys {
const SharedLocations s_SharedLocations = {};
const ShapeBindingEntry s_NoBindingEntry = {};
CallListeners s_PipelineListeners[PipelineListener::Call_DrawEnd + 1] = {};
LightCamera s_EmptyViewCamera = {};
}  // namespace gsys

namespace tera {
Descriptor s_TerrainDescriptor = {};
}  // namespace tera

namespace agl {

const sead::DeviceRotation s_ViewportMode = sead::DeviceRotation::kNone;
u32 s_GraphicsDepthMode = 0;
PrimitiveShapeMeshes* const s_pPrimitiveMeshes = nullptr;
PrimitiveShapeVertexArrays* const s_pPrimitiveVertexArrays = nullptr;
GraphicsSettings* const s_pGraphicsSettings = nullptr;
UniformRing* const s_pUniformRing = nullptr;
GraphicsDevice* s_pGraphicsDevice = nullptr;
static FrameCounter s_StubFrameCounter{};
FrameCounter* const s_pFrameCounter = &s_StubFrameCounter;
DynamicTextureAllocator* const s_pDynamicTextureAllocator = nullptr;
BlitOverlay* const s_pBlitOverlay = nullptr;
namespace lyr {
LayerProfiler* const s_pLayerProfiler = nullptr;
LayerRenderer* const s_pLayerRenderer = nullptr;
LayerSystem* const s_pLayerSystem = nullptr;
}
static RenderManager s_StubRenderManager{};
RenderManager* const s_pRenderManager = &s_StubRenderManager;
const SystemPrograms* const s_pSystemPrograms = nullptr;
const PrimitiveTextures* const s_pPrimitiveTextures = nullptr;
record::SystemConstants* const record::s_pSystemConstants = nullptr;

}  // namespace agl

namespace gsys {

const NamedFlagTable* const s_pNamedFlags = nullptr;
static const WaterObject878 s_StubWaterObject878{};
const WaterObject878* const s_pWaterObject878 = &s_StubWaterObject878;
static WaterHeightSource s_StubWaterHeightSource{};
WaterHeightSource* const s_pWaterHeightSource = &s_StubWaterHeightSource;
static RmScene s_StubRmScene{};
static EnvPlayer s_StubEnvPlayer{.pScene = &s_StubRmScene};
extern EnvPlayer* const s_pEnvPlayer = &s_StubEnvPlayer;
static const StageParamOwner s_StubStageOwner{};
const StageParamOwner* const s_pStageOwner = &s_StubStageOwner;
const RmRoot* const s_pRmRoot = nullptr;
RmGsys* const s_pRmGsys = nullptr;
const EnvE898* const s_pEnvE898 = nullptr;
const EventManager* const s_pEventManager = nullptr;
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
VfxManager* const s_pVfxManager = nullptr;
ProbeManager* const s_pProbeManager = nullptr;
PictureSettings* const s_pPictureSettings = nullptr;
SystemTask* const s_pSystemTask = nullptr;
const ThreadSystem* const s_pThreadSystem = nullptr;
static const ThreadRegistry s_StubThreadRegistry{};   // the thread's slot is 0
const ThreadRegistry* const s_pThreadRegistry = &s_StubThreadRegistry;
const VolumeFogHistorySource* const s_pVolumeFogHistorySource = nullptr;
static const VfxGsysDefaults s_StubVfxGsysDefaults{};
const VfxGsysDefaults* const s_pVfxGsysDefaults = &s_StubVfxGsysDefaults;
const nn::os::TlsSlot s_CoreIndexSlot{};
static FoliageSystem s_StubFoliageSystem{};
FoliageSystem* const s_pFoliageSystem = &s_StubFoliageSystem;
static const ConsoleMode s_StubConsoleMode{};
const ConsoleMode* const s_pConsoleMode = &s_StubConsoleMode;
const GameFlags* const s_pGameFlags = nullptr;
const FoliageLodBands s_FoliageLodBands{};
const FoliageWindManager* const s_pFoliageWindManager = nullptr;
const FoliageEnvValues* const s_pFoliageEnvValues = nullptr;
const u8 s_OwnerlessDistanceRule = 0;
QueryPool* const s_pQueryPool = nullptr;
const FrameTimer* const s_pFrameTimer = nullptr;
const SystemPrograms* const s_pSystemPrograms = nullptr;
ArenaSlot* s_pArenaSlots = nullptr;

}  // namespace gsys

namespace tera {
const TerrainManager* const s_pTerrainManager = nullptr;
System* const s_pSystem = nullptr;
}  // namespace tera

extern "C" {

#define ENGINE_STUB(result, name, parameters, ...) \
    result hr_engine_##name parameters { std::abort(); }
ENGINE_FUNCTION_LIST(ENGINE_STUB)
ENGINE_SYSTEM_LIST(ENGINE_STUB)
#undef ENGINE_STUB

// (weak: a test that needs a proc to answer defines its own)
#define NVN_STUB(result, name, parameters, ...) \
    __attribute__((weak)) result hr_nvn_##name parameters { return (result)0; }
NVN_PROC_LIST(NVN_STUB)
#undef NVN_STUB
__attribute__((weak)) uint64_t hr_nvn_BootstrapLoader(const char*) { return 0; }

#define NVN_FLOAT_STUB(name, parameters, ...) \
    void hr_nvn_##name parameters {}
NVN_FLOAT_PROC_LIST(NVN_FLOAT_STUB)
#undef NVN_FLOAT_STUB
#define NVN_FLOAT_RESULT_STUB(name, parameters, ...) \
    float hr_nvn_##name parameters { return 0.0f; }
NVN_FLOAT_RESULT_PROC_LIST(NVN_FLOAT_RESULT_STUB)
#undef NVN_FLOAT_RESULT_STUB

#define ENGINE_SLOT_STUB(name) void* hr_##name = nullptr;
ENGINE_SLOT_LIST(ENGINE_SLOT_STUB)
#undef ENGINE_SLOT_STUB

}  // extern "C"
