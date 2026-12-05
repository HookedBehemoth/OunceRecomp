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
extern unsigned char hr_pBakeLightParamType[];
extern unsigned char hr_pCubeQueryType[];
extern unsigned char hr_pCubeQueryTypeVtable[];
extern unsigned char hr_pLightExposureType[];
extern unsigned char hr_pRenderBufferType[];
extern unsigned char hr_pSettingsType[];
extern unsigned char hr_pSettingsTypeVtable[];
extern unsigned char hr_pWaterSurfaceType[];
extern unsigned char hr_pHeightMapParamType[];
extern unsigned char hr_pWaterSurfaceParamType[];
extern unsigned char hr_pParamTypeVtable[];
extern unsigned char hr_pInlineCommands[];
extern unsigned char hr_pHolderVtable[];
extern unsigned char hr_pHolderBaseVtable[];
extern unsigned char hr_pViewportVtable[];
extern unsigned char hr_pRenderBufferVtable[];
extern unsigned char hr_pColorTargetVtable[];
extern const f32 hr_pClearColor[];
extern unsigned char hr_pRenderBufferTypeVtable[];
extern unsigned char hr_pWindowOwnerType[];
extern unsigned char hr_pWindowOwnerTypeVtable[];
extern const s32 hr_pViewportMode;
extern const f32 hr_pBlitUnkA[];
extern const f32 hr_pBlitUnkB[];
extern const f32 hr_pSkyTableFill[];
extern const char hr_pEmptyString[];
extern unsigned char hr_pDefaultCamera[];
extern unsigned char hr_pDefaultProjection[];
extern const char hr_pConstantsBlockName[];
extern unsigned char hr_pColorTargetVirtuals[];
extern unsigned char hr_pDepthTargetVirtuals[];
extern unsigned char hr_pCylinderQueryVtable[];
extern unsigned char hr_pBoxQueryVtable[];
extern unsigned char hr_pSphereQueryVtable[];
extern unsigned char hr_pFoliageStageType[];
extern unsigned char hr_pDeviceDepthScale[];
extern unsigned char hr_pDeviceDepthOffset[];
extern unsigned char hr_pLayer3DType[];
extern unsigned char hr_pLayer3DTypeVtable[];
extern unsigned char hr_pPerspectiveType[];
extern unsigned char hr_pPerspectiveTypeVtable[];
extern unsigned char hr_pStageParamType[];
extern unsigned char hr_pStageParamTypeVtable[];
extern unsigned char hr_pRenderSizeType[];
extern unsigned char hr_pBaseResolutionType[];
extern unsigned char hr_pResolutionModesType[];
extern unsigned char hr_pResolutionSetType[];
extern unsigned char hr_pResolutionLevelType[];
extern unsigned char hr_pLodParamType[];
extern const f32 hr_pFirstLevelBorder[];
extern const u8* const hr_pCameraNameOwner;
extern unsigned char hr_pLightSelectCopy[];
extern unsigned char hr_pLightUpdateView[];
extern unsigned char hr_pLightGather[];
extern unsigned char hr_pEmptyViewProjection[];
extern unsigned char hr_pEmptyShapeDraw[];
extern unsigned char hr_pEmptyViewObserver[];
extern unsigned char hr_pEmptyReflectionModels[];
extern unsigned char hr_pEmptyDepthListener[];
extern unsigned char hr_pEmptySmaaOutput[];
extern unsigned char hr_pMemberCallbackVirtuals[];
extern unsigned char hr_pGpuTimeSource[];
extern unsigned char hr_pDebugMemberShapeDraw[];
extern unsigned char hr_pMemberShapeDraw[];
extern unsigned char hr_pCubeFilterVirtuals[];
extern unsigned char hr_pCaptureAllocatorVirtuals[];
extern unsigned char hr_pCaptureFormatsVirtuals[];
extern const u32 hr_pNvnFormats[];
extern const s32 hr_pSampleClassOffsets[];
extern const s32 hr_pGraphicsDepthMode;
extern const u32 hr_pCoreSlot;
extern unsigned char hr_pFogHistorySource[];
extern unsigned char hr_pFogModeSource[];
extern unsigned char hr_pLayer3DVirtuals[];
extern unsigned char hr_pWindowBufferVirtuals[];
extern unsigned char hr_pPerspectiveVirtuals[];
extern unsigned char hr_pFrustumProjectionVirtuals[];
extern unsigned char hr_pDirectProjectionVirtuals[];
extern unsigned char hr_pEnvDirectionalLightVtable[];
extern unsigned char hr_pEnvAmbientLightVtable[];
extern unsigned char hr_pEnvHemisphereLightVtable[];
extern unsigned char hr_pEnvFogVtable[];
extern unsigned char hr_pEnvIndexDirectionalLight[];
extern unsigned char hr_pEnvIndexAmbientLight[];
extern unsigned char hr_pEnvIndexHemisphereLight[];
extern unsigned char hr_pEnvIndexFog[];
extern const s16* const hr_pShadowEntryKind;
extern unsigned char hr_pCameraLayers[];
extern unsigned char hr_pVfxAllocatorVirtuals[];
extern const void* const hr_pComputeListNames[];
extern const f32 hr_pCubeFaceBasis[][9];
extern unsigned char hr_pDrawTreeTagValue[];
}

namespace engine {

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
