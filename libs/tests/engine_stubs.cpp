// What the program around the translated code gives it: the tests have no game, so a call of it stops them
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "agl/agl_TextureData.h"
#include "ounce/ounce_Texels.h"
#include "agl/agl_CompactibleHeap.h"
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
#include "engine/engine_Job.h"
#include "engine/engine_Resource.h"
#include "game/game_ProcLink.h"
#include "gsys/gsys_BakeStream.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvCubeCapture.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_GameState.h"
#include "gsys/gsys_HeightMap.h"
#include "tera/tera_TileUpload.h"
#include "gsys/gsys_ModelResource.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_SystemPrograms.h"
#include "gsys/gsys_SystemTask.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "gsys/gsys_ViewCreate.h"
#include "gsys/gsys_VolumeFog.h"
#include "gsys/gsys_Water.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_Texture.h"
#include "sead/sead_Heap.h"
#include "sead/sead_Math.h"
#include "settings/GameBancParam.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_Node.h"

/// the world's freeze and the GPU's finish (the game's patches and the renderer): the tests have neither
extern "C" int game_frozen_frames(void) { return -1; }
extern "C" void game_streams_from_here(void) {}

namespace engine {

void Fatal(const char* pMessage) {
    std::fprintf(stderr, "fatal: %s\n", pMessage);
    std::abort();
}

void CountVfx(VfxCount, s64, const char*) {}
void DeviationRan(const char*) {}
sead::Random* const s_pRandom = nullptr;

u32 WorkerIndex() { return 0; }
GuestCode GetNvnProc(const char*) { return GuestCode{}; }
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
__attribute__((weak)) bool IsImageKeptByMove() { return true; }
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
__attribute__((weak)) const TextureFormatInfo s_TextureFormatInfos[0x100] = {};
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
PrimitiveShapeMeshes* s_pPrimitiveMeshes = nullptr;
PrimitiveShapeVertexArrays* s_pPrimitiveVertexArrays = nullptr;
GraphicsSettings* s_pGraphicsSettings = nullptr;
UniformRing* s_pUniformRing = nullptr;
GraphicsDevice* s_pGraphicsDevice = nullptr;
static FrameCounter s_StubFrameCounter{};
FrameCounter* s_pFrameCounter = &s_StubFrameCounter;
DynamicTextureAllocator* const s_pDynamicTextureAllocator = nullptr;
BlitOverlay* const s_pBlitOverlay = nullptr;
namespace lyr {
LayerProfiler* s_pLayerProfiler = nullptr;
LayerRenderer* s_pLayerRenderer = nullptr;
LayerSystem* s_pLayerSystem = nullptr;
}
static RenderManager s_StubRenderManager{};
RenderManager* s_pRenderManager = &s_StubRenderManager;
SystemPrograms* s_pSystemPrograms = nullptr;
PrimitiveTextures* s_pPrimitiveTextures = nullptr;
record::SystemConstants* record::s_pSystemConstants = nullptr;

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
PictureSettings* s_pPictureSettings = nullptr;
SystemTask* const s_pSystemTask = nullptr;
ThreadSystem* const s_pThreadSystem = nullptr;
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
QueryPool* s_pQueryPool = nullptr;
const FrameTimer* const s_pFrameTimer = nullptr;
SystemPrograms* s_pSystemPrograms = nullptr;
ArenaSlot* s_pArenaSlots = nullptr;

}  // namespace gsys

namespace game {
struct GameData;
extern const GameData* const s_pGameData;
const GameData* const s_pGameData = nullptr;
}  // namespace game

namespace tera {
const TerrainManager* const s_pTerrainManager = nullptr;
System* const s_pSystem = nullptr;
TextureSizeHook* TextureSizeHook::s_pInstance = nullptr;
}  // namespace tera

// ---- the image's data that libs refers to: zeros. Weak: a test that needs one gives its own
#define IMAGE_DATA __attribute__((weak))

namespace agl {
IMAGE_DATA const u8 s_CompactibleHeapVirtuals[1] = {};
IMAGE_DATA const u8 s_HeapBaseVirtuals[1] = {};
}  // namespace agl

namespace engine {
IMAGE_DATA unsigned char pCollisionFilterVtable[1] = {};
IMAGE_DATA unsigned char pCopyListVtable[1] = {};
IMAGE_DATA const s8 pCurlNoiseTable[1] = {};
IMAGE_DATA const f32 pDivide32Vertices[1] = {};
IMAGE_DATA const f32 pDivide64Vertices[1] = {};
IMAGE_DATA const unsigned char pDsoHandle[1] = {};
IMAGE_DATA const char pEmptyString[1] = {};
IMAGE_DATA const s64 pGfxVariationProgramOffsets[1] = {};
IMAGE_DATA unsigned char pHolderVtable[1] = {};
IMAGE_DATA void* const pNamedProcs = nullptr;
IMAGE_DATA const u32 pNvnFormats[1] = {};
IMAGE_DATA const void* const pParamTypeVtable[1] = {};
IMAGE_DATA void* const pPhysicsSystem = nullptr;
IMAGE_DATA unsigned char pRayQueryVtable[1] = {};
IMAGE_DATA const char pUnloadForSyncJobName[1] = {};
IMAGE_DATA const char pUnloadJobName[1] = {};
IMAGE_DATA const char pUntitledName[1] = {};
IMAGE_DATA unsigned char pUpRayQueryBaseVtable[1] = {};
IMAGE_DATA const unsigned char pUpRayQueryDefaults[0x24] = {};
IMAGE_DATA unsigned char pUpRayQueryPartVtable[1] = {};
IMAGE_DATA unsigned char pUpRayQueryVtable[1] = {};
IMAGE_DATA unsigned char* const pXLinkSlotBases[1] = {};
IMAGE_DATA const u64 pXLinkSlotStrides[1] = {};
IMAGE_DATA const u8 s_JobArgVirtuals[1] = {};
IMAGE_DATA const u8 s_JobDoneMessageVirtuals[1] = {};
IMAGE_DATA const u8 s_JobDoneResultVirtuals[1] = {};
IMAGE_DATA const u8 s_JobRunMessageVirtuals[1] = {};
namespace res {
IMAGE_DATA const char s_EmptyPath[1] = {};
IMAGE_DATA const u8 s_FileLoadArgVirtuals[1] = {};
IMAGE_DATA const u8 s_LoadJobArgVirtuals[1] = {};
IMAGE_DATA const u8 s_SharedLoadArgVirtuals[1] = {};
IMAGE_DATA ResourceMgr* s_pResourceMgr = nullptr;
IMAGE_DATA nn::os::MutexType s_UnitTreeMutex = {};
}  // namespace res
}  // namespace engine

namespace game {
IMAGE_DATA const void* pActorType = nullptr;
IMAGE_DATA const void* const pActorTypeVtable[1] = {};
IMAGE_DATA unsigned char s_ProcLinkVtable[1] = {};
IMAGE_DATA unsigned char s_ProcLinkBaseVtable[1] = {};
IMAGE_DATA const void* const banc::GameBancParam::s_pTypeVtable[1] = {};
}  // namespace game

namespace gsys {
IMAGE_DATA const SceneViewLayout* s_pSceneViewLayout = nullptr;
}  // namespace gsys

namespace nn::gfx::detail {
IMAGE_DATA os::MutexType s_ShaderCompileMutex = {};
IMAGE_DATA u64 s_ShaderCompileMutexGuard = 0;
}  // namespace nn::gfx::detail

namespace sead {
IMAGE_DATA HeapMgr* const s_pHeapMgr = nullptr;
IMAGE_DATA const SinCosSample cSinCosTable[1] = {};
}  // namespace sead

namespace tera {
IMAGE_DATA const u8 s_ResourceDataVirtuals[1] = {};
}  // namespace tera

#undef IMAGE_DATA

extern "C" {

#define ENGINE_STUB(result, name, parameters, ...) \
    result hr_engine_##name parameters { std::abort(); }
ENGINE_SYSTEM_LIST(ENGINE_STUB)
#undef ENGINE_STUB

#define ENGINE_SLOT_STUB(name) void* hr_##name = nullptr;
ENGINE_SLOT_LIST(ENGINE_SLOT_STUB)
#undef ENGINE_SLOT_STUB

}  // extern "C"
