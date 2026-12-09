#pragma once

#include "engine/engine_CallList.h"
#include "nn/types.h"

// The way from translated code into what the game still runs (engine_CallList.h)

extern "C" {
#define ENGINE_CALL(result, name, parameters, ...) result hr_engine_##name parameters;
    ENGINE_FUNCTION_LIST(ENGINE_CALL)
    ENGINE_VIRTUAL_LIST(ENGINE_CALL)
    ENGINE_SYSTEM_LIST(ENGINE_CALL)
#undef ENGINE_CALL
#define ENGINE_SLOT(name) extern void* hr_##name;
    ENGINE_SLOT_LIST(ENGINE_SLOT)
#undef ENGINE_SLOT
}

namespace gsys {
struct CameraLayers;
struct GpuTimeSource;
}  // namespace gsys

namespace engine {

__attribute__((weak)) extern const void* pBakeLightParamType;
__attribute__((weak)) extern const void* pCubeQueryType;
__attribute__((weak)) extern const void* const pCubeQueryTypeVtable[];
__attribute__((weak)) extern const void* pLightExposureType;
__attribute__((weak)) extern const void* pRenderBufferType;
__attribute__((weak)) extern const void* pSettingsType;
__attribute__((weak)) extern const void* const pSettingsTypeVtable[];
__attribute__((weak)) extern const void* pWaterSurfaceType;
__attribute__((weak)) extern const void* pHeightMapParamType;
__attribute__((weak)) extern const void* pWaterSurfaceParamType;
__attribute__((weak)) extern const void* const pParamTypeVtable[];
__attribute__((weak)) extern unsigned char pHolderVtable[];
__attribute__((weak)) extern unsigned char pHolderBaseVtable[];
__attribute__((weak)) extern unsigned char pViewportVtable[];
__attribute__((weak)) extern const void* const pRenderBufferVtable[];
__attribute__((weak)) extern unsigned char pColorTargetVtable[];
__attribute__((weak)) extern const f32 pClearColor[];
__attribute__((weak)) extern const void* const pRenderBufferTypeVtable[];
__attribute__((weak)) extern const void* pVfxPointLightType;     // the effects' lights' runtime types (f_82bea690)
__attribute__((weak)) extern const void* pVfxNaviLightType;
__attribute__((weak)) extern const void* pVfxSpotLightType;     // LightType 3
__attribute__((weak)) extern const void* pVfxLineLightType;     // LightType 1
__attribute__((weak)) extern const void* pVfxLightVolumeType;   // LightType 7
__attribute__((weak)) extern const void* const pVfxLightTypeVtable[];
__attribute__((weak)) extern const void* pWindowOwnerType;
__attribute__((weak)) extern const void* const pWindowOwnerTypeVtable[];
__attribute__((weak)) extern const f32 pBlitUnkA[];
__attribute__((weak)) extern const f32 pBlitUnkB[];
__attribute__((weak)) extern const f32 pSkyTableFill[];
__attribute__((weak)) extern const s8 pCurlNoiseTable[];   // 32 x 32 x 32 cells of 3 (CurlNoise)
__attribute__((weak)) extern const f32 pDivide32Vertices[];   // the tables of 2, 3, 4, 6, 8, 12, 20, 32 xyz (EmitterDivide32)
__attribute__((weak)) extern const f32 pDivide64Vertices[];   // the tables of 2..64 xyz (EmitterDivide64)
__attribute__((weak)) extern const char pEmptyString[];
__attribute__((weak)) extern unsigned char pDefaultCamera[];
__attribute__((weak)) extern unsigned char pDefaultProjection[];
__attribute__((weak)) extern const char pConstantsBlockName[];
__attribute__((weak)) extern unsigned char pColorTargetVirtuals[];
__attribute__((weak)) extern unsigned char pDepthTargetVirtuals[];
__attribute__((weak)) extern unsigned char pCylinderQueryVtable[];
__attribute__((weak)) extern unsigned char pBoxQueryVtable[];
__attribute__((weak)) extern unsigned char pSphereQueryVtable[];
__attribute__((weak)) extern unsigned char pRayQueryVtable[];          // the physics world's ray query (EmissionSettings)
__attribute__((weak)) extern unsigned char pCollisionFilterVtable[];   // its filter info
__attribute__((weak)) extern void* const pPhysicsSystem;               // +0xc0 the world, +0x600 its bodies
__attribute__((weak)) extern unsigned char pUpRayQueryBaseVtable[];    // DisableIndoors' up-ray query (EmissionSettings)
__attribute__((weak)) extern unsigned char pUpRayQueryVtable[];
__attribute__((weak)) extern unsigned char pUpRayQueryPartVtable[];
__attribute__((weak)) extern const unsigned char pUpRayQueryDefaults[];   // its +0x28, 0x24 bytes
__attribute__((weak)) extern void* const pNamedProcs;                  // the procs by name: +0x50 their list
__attribute__((weak)) extern unsigned char* const pXLinkSlotBases[];   // the XLink slots by table: where they start
__attribute__((weak)) extern const u64 pXLinkSlotStrides[];            // and their size
__attribute__((weak)) extern const void* pFoliageStageType;
__attribute__((weak)) extern unsigned char pDeviceDepthScale[];
__attribute__((weak)) extern unsigned char pDeviceDepthOffset[];
__attribute__((weak)) extern const void* pLayer3DType;
__attribute__((weak)) extern const void* const pLayer3DTypeVtable[];
__attribute__((weak)) extern const void* pPerspectiveType;
__attribute__((weak)) extern const void* const pPerspectiveTypeVtable[];
__attribute__((weak)) extern const void* pStageParamType;
__attribute__((weak)) extern const void* const pStageParamTypeVtable[];
__attribute__((weak)) extern const void* pRenderSizeType;
__attribute__((weak)) extern const void* pBaseResolutionType;
__attribute__((weak)) extern const void* pResolutionModesType;
__attribute__((weak)) extern const void* pResolutionSetType;
__attribute__((weak)) extern const void* pResolutionLevelType;
__attribute__((weak)) extern const void* pLodParamType;
__attribute__((weak)) extern const f32 pFirstLevelBorder[];
__attribute__((weak)) extern const u8* const pCameraNameOwner;
__attribute__((weak)) extern unsigned char pLightSelectCopy[];
__attribute__((weak)) extern unsigned char pLightUpdateView[];
__attribute__((weak)) extern unsigned char pLightGather[];
__attribute__((weak)) extern unsigned char pEmptyViewProjection[];
__attribute__((weak)) extern unsigned char pEmptyShapeDraw[];
__attribute__((weak)) extern unsigned char pEmptyViewObserver[];
__attribute__((weak)) extern unsigned char pEmptyReflectionModels[];
__attribute__((weak)) extern unsigned char pEmptyDepthListener[];
__attribute__((weak)) extern unsigned char pEmptySmaaOutput[];
__attribute__((weak)) extern unsigned char pMemberCallbackVirtuals[];
__attribute__((weak)) extern gsys::GpuTimeSource* const pGpuTimeSource;
__attribute__((weak)) extern unsigned char pDebugMemberShapeDraw[];
__attribute__((weak)) extern unsigned char pMemberShapeDraw[];
__attribute__((weak)) extern unsigned char pCubeFilterVirtuals[];
__attribute__((weak)) extern unsigned char pCaptureAllocatorVirtuals[];
__attribute__((weak)) extern unsigned char pCaptureFormatsVirtuals[];
__attribute__((weak)) extern const u32 pNvnFormats[];
__attribute__((weak)) extern const s32 pSampleClassOffsets[];
__attribute__((weak)) extern unsigned char pLayer3DVirtuals[];
__attribute__((weak)) extern unsigned char pWindowBufferVirtuals[];
__attribute__((weak)) extern unsigned char pPerspectiveVirtuals[];
__attribute__((weak)) extern unsigned char pFrustumProjectionVirtuals[];
__attribute__((weak)) extern unsigned char pDirectProjectionVirtuals[];
__attribute__((weak)) extern unsigned char pEnvDirectionalLightVtable[];
__attribute__((weak)) extern unsigned char pEnvAmbientLightVtable[];
__attribute__((weak)) extern unsigned char pEnvHemisphereLightVtable[];
__attribute__((weak)) extern unsigned char pEnvFogVtable[];
__attribute__((weak)) extern unsigned char pEnvIndexDirectionalLight[];
__attribute__((weak)) extern unsigned char pEnvIndexAmbientLight[];
__attribute__((weak)) extern unsigned char pEnvIndexHemisphereLight[];
__attribute__((weak)) extern unsigned char pEnvIndexFog[];
__attribute__((weak)) extern const s16* const pShadowEntryKind;
__attribute__((weak)) extern const gsys::CameraLayers* const pCameraLayers;
__attribute__((weak)) extern const void* const pComputeListNames[];
__attribute__((weak)) extern const f32 pCubeFaceBasis[][9];
__attribute__((weak)) extern unsigned char pDrawTreeTagValue[];

#define ENGINE_CALL(result, name, parameters, ...) \
    inline result name parameters { return hr_engine_##name(__VA_ARGS__); }
ENGINE_FUNCTION_LIST(ENGINE_CALL)
ENGINE_VIRTUAL_LIST(ENGINE_CALL)
ENGINE_SYSTEM_LIST(ENGINE_CALL)
#undef ENGINE_CALL

struct Addresses {
    void* pImageBegin = nullptr;   // the game's image
    void* pImageEnd = nullptr;
    void* pShadowBias = nullptr;         // the same (LocalShadowManager::DrawBiasPerShape)
    void* pDebugShapeDraw = nullptr;     // the same (the debug passes')
    void* pVfxBindFunction = nullptr;    // the code that binds the engine's resources for an effect draw (gsys::BindVfxSystem)
    void* pScenePrepare = nullptr;       // the code of members of the scene that the pipeline's lists call, translated here
    void* pSceneBeforeWater = nullptr;
    void* pScenePhase = nullptr;
    void* pSceneEnd = nullptr;
    void* pSceneColorCopy = nullptr;
    void* pStaticShadowBias = nullptr;   // the code of a pass key's delegate (LocalShadowManager::DrawStaticBiasPerShape)
    // Code of the game, to compare with
    void* pCascadeJobCall = nullptr;   // the sun shadow's: a cascade's jobs called
    void* pObserverNothing = nullptr;   // function objects' functions that do nothing
    void* pVfxNothingA = nullptr;
    void* pVfxNothingB = nullptr;
    void* pDirectCameraUpdate = nullptr;   // the code of a camera whose matrix is given
    void* pNotBoundA = nullptr;   // the empty function object classes' test
    void* pNotBoundB = nullptr;
    void* pNotBoundC = nullptr;
    void* pStubShapeCount = nullptr;   // stub models' count of items
    void* pStubBlendDraw = nullptr;   // ... their draws: a blend state, and those that draw nothing
    void* pStubNothingA = nullptr;
    void* pStubNothingB = nullptr;
    void* pStubNothingC = nullptr;
    void* pStubNothingD = nullptr;
    // nn::gfx's shader file: its code's pool, a program's shader made and ended
    void* pGfxShaderBinaryPoolInit = nullptr;
    void* pGfxShaderInitialize = nullptr;
    void* pGfxShaderFinalize = nullptr;
    void* pVfxTextureInit = nullptr;
    void* pVfxTextureViewInfoDefault = nullptr;
    void* pVfxTextureViewInit = nullptr;
    void* pVfxTextureFinalize = nullptr;
    void* pVfxTextureViewFinalize = nullptr;
    // The game's links to procs (game::ProcLink), and what gsys' blur module asks the game
    void* pProcLinkCopy = nullptr;
    void* pProcLinkAcquire = nullptr;
    void* pProcLinkRelease = nullptr;
    void* pAnimationName = nullptr;
    void* pMatrixSlerp = nullptr;
    // gsys' EmissionSettings: DisableIndoors' up-ray (a frame heap, the query's context made and ended, the cast) and a
    // ground contact's XLink event
    void* pFrameHeapCreate = nullptr;
    void* pQueryContextInit = nullptr;
    void* pQueryContextEnd = nullptr;
    void* pEmissionRayCast = nullptr;
    void* pXLinkEmit = nullptr;
    // gsys' model renderer: an effect model's resource asked for (found, else its load started), a model of the scene's
    // pool made and given back
    void* pEffectModelRequest = nullptr;
    void* pEffectModelCreate = nullptr;
    void* pEffectModelRelease = nullptr;
};

/// A place where the game's code and the translated code allocate the same dynamic texture
enum class TexturePlace : u32 {
#define ENGINE_PLACE(name) name,
    ENGINE_TEXTURE_PLACE_LIST(ENGINE_PLACE)
#undef ENGINE_PLACE
};

inline Addresses addresses;

/// The code pointer `index` of an object's virtual function table
inline void* GetVirtual(const void* pObject, usize index) { return (*static_cast<void* const* const*>(pObject))[index]; }

/// Whether an object's virtual function table is the one at pTable
inline bool HasVirtuals(const void* pObject, const void* pTable) { return *static_cast<const void* const*>(pObject) == pTable; }

/// Whether the object was made by the game: its virtual function table lies in the game's image
inline bool IsEngineObject(const void* pObject) {
    const auto* pTable = *static_cast<const u8* const*>(pObject);
    return pTable >= addresses.pImageBegin && pTable < addresses.pImageEnd;
}

}  // namespace engine
