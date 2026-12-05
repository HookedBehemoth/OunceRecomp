// What the program around the translated code gives it: the tests have no game, so a call of it stops them
#include <cstdio>
#include <cstdlib>

#include "engine/engine_CallList.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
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

}  // namespace engine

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
alignas(16) unsigned char hr_pBakeLightParamType[4096] = {};
alignas(16) unsigned char hr_pCubeQueryType[4096] = {};
alignas(16) unsigned char hr_pCubeQueryTypeVtable[4096] = {};
alignas(16) unsigned char hr_pLightExposureType[4096] = {};
alignas(16) unsigned char hr_pRenderBufferType[4096] = {};
alignas(16) unsigned char hr_pSettingsType[4096] = {};
alignas(16) unsigned char hr_pSettingsTypeVtable[4096] = {};
alignas(16) unsigned char hr_pWaterSurfaceType[4096] = {};

alignas(16) unsigned char hr_pHeightMapParamType[4096] = {};
alignas(16) unsigned char hr_pWaterSurfaceParamType[4096] = {};
alignas(16) unsigned char hr_pParamTypeVtable[4096] = {};
alignas(16) unsigned char hr_pInlineCommands[4096] = {};
alignas(16) unsigned char hr_pHolderVtable[4096] = {};
alignas(16) unsigned char hr_pHolderBaseVtable[4096] = {};
alignas(16) unsigned char hr_pViewportVtable[4096] = {};
alignas(16) unsigned char hr_pRenderBufferVtable[4096] = {};
alignas(16) unsigned char hr_pColorTargetVtable[4096] = {};
const f32 hr_pClearColor[64] = {};
alignas(16) unsigned char hr_pRenderBufferTypeVtable[4096] = {};
alignas(16) unsigned char hr_pWindowOwnerType[4096] = {};
alignas(16) unsigned char hr_pWindowOwnerTypeVtable[4096] = {};
const s32 hr_pViewportMode = 0;
alignas(16) unsigned char hr_pTerrainDescriptor[4096] = {};
const f32 hr_pBlitUnkA[64] = {};
const f32 hr_pBlitUnkB[64] = {};
const f32 hr_pSkyTableFill[64] = {};
const char hr_pEmptyString[64] = {};
alignas(16) unsigned char hr_pDefaultCamera[4096] = {};
alignas(16) unsigned char hr_pDefaultProjection[4096] = {};
const char hr_pConstantsBlockName[64] = {};
alignas(16) unsigned char hr_pColorTargetVirtuals[4096] = {};
alignas(16) unsigned char hr_pDepthTargetVirtuals[4096] = {};
alignas(16) unsigned char hr_pDefaultClearValues[4096] = {};
alignas(16) unsigned char hr_pCylinderQueryVtable[4096] = {};
alignas(16) unsigned char hr_pBoxQueryVtable[4096] = {};
alignas(16) unsigned char hr_pSphereQueryVtable[4096] = {};
alignas(16) unsigned char hr_pFoliageStageType[4096] = {};
alignas(16) unsigned char hr_pNoBindingEntry[4096] = {};
alignas(16) unsigned char hr_pDeviceDepthScale[4096] = {};
alignas(16) unsigned char hr_pDeviceDepthOffset[4096] = {};
alignas(16) unsigned char hr_pLayer3DType[4096] = {};
alignas(16) unsigned char hr_pLayer3DTypeVtable[4096] = {};
alignas(16) unsigned char hr_pPerspectiveType[4096] = {};
alignas(16) unsigned char hr_pPerspectiveTypeVtable[4096] = {};
alignas(16) unsigned char hr_pStageParamType[4096] = {};
alignas(16) unsigned char hr_pStageParamTypeVtable[4096] = {};
alignas(16) unsigned char hr_pRenderSizeType[4096] = {};
alignas(16) unsigned char hr_pBaseResolutionType[4096] = {};
alignas(16) unsigned char hr_pResolutionModesType[4096] = {};
alignas(16) unsigned char hr_pResolutionSetType[4096] = {};
alignas(16) unsigned char hr_pResolutionLevelType[4096] = {};
alignas(16) unsigned char hr_pLodParamType[4096] = {};
const f32 hr_pFirstLevelBorder[64] = {};
const u8* const hr_pCameraNameOwner = nullptr;
alignas(16) unsigned char hr_pLightSelectCopy[4096] = {};
alignas(16) unsigned char hr_pLightUpdateView[4096] = {};
alignas(16) unsigned char hr_pLightGather[4096] = {};
alignas(16) unsigned char hr_pEmptyViewCamera[4096] = {};
alignas(16) unsigned char hr_pEmptyViewProjection[4096] = {};
alignas(16) unsigned char hr_pPipelineListeners[4096] = {};
alignas(16) unsigned char hr_pEmptyShapeDraw[4096] = {};
alignas(16) unsigned char hr_pEmptyViewObserver[4096] = {};
alignas(16) unsigned char hr_pEmptyReflectionModels[4096] = {};
alignas(16) unsigned char hr_pEmptyDepthListener[4096] = {};
alignas(16) unsigned char hr_pEmptySmaaOutput[4096] = {};
alignas(16) unsigned char hr_pMemberCallbackVirtuals[4096] = {};
alignas(16) unsigned char hr_pFoliageLodBands[4096] = {};
alignas(16) unsigned char hr_pGpuTimeSource[4096] = {};
alignas(16) unsigned char hr_pDebugMemberShapeDraw[4096] = {};
alignas(16) unsigned char hr_pMemberShapeDraw[4096] = {};
alignas(16) unsigned char hr_pCubeFilterVirtuals[4096] = {};
alignas(16) unsigned char hr_pCaptureAllocatorVirtuals[4096] = {};
alignas(16) unsigned char hr_pCaptureFormatsVirtuals[4096] = {};
const u32 hr_pNvnFormats[64] = {};
alignas(16) unsigned char hr_pFormatInfos[4096] = {};
const s32 hr_pSampleClassOffsets[64] = {};
alignas(16) unsigned char hr_pFormatSwizzles[4096] = {};
const s32 hr_pGraphicsDepthMode = 0;
const u32 hr_pCoreSlot = 0;
alignas(16) unsigned char hr_pFogHistorySource[4096] = {};
alignas(16) unsigned char hr_pFogModeSource[4096] = {};
alignas(16) unsigned char hr_pLayer3DVirtuals[4096] = {};
alignas(16) unsigned char hr_pWindowBufferVirtuals[4096] = {};
alignas(16) unsigned char hr_pPerspectiveVirtuals[4096] = {};
alignas(16) unsigned char hr_pFrustumProjectionVirtuals[4096] = {};
alignas(16) unsigned char hr_pDirectProjectionVirtuals[4096] = {};
alignas(16) unsigned char hr_pEnvDirectionalLightVtable[4096] = {};
alignas(16) unsigned char hr_pEnvAmbientLightVtable[4096] = {};
alignas(16) unsigned char hr_pEnvHemisphereLightVtable[4096] = {};
alignas(16) unsigned char hr_pEnvFogVtable[4096] = {};
alignas(16) unsigned char hr_pEnvIndexDirectionalLight[4096] = {};
alignas(16) unsigned char hr_pEnvIndexAmbientLight[4096] = {};
alignas(16) unsigned char hr_pEnvIndexHemisphereLight[4096] = {};
alignas(16) unsigned char hr_pEnvIndexFog[4096] = {};
const s16* const hr_pShadowEntryKind = nullptr;
alignas(16) unsigned char hr_pSharedLocations[4096] = {};
alignas(16) unsigned char hr_pCameraLayers[4096] = {};
alignas(16) unsigned char hr_pVfxDefaults[4096] = {};
alignas(16) unsigned char hr_pVfxAllocatorVirtuals[4096] = {};
const void* const hr_pComputeListNames[64] = {};
const f32 hr_pCubeFaceBasis[1][9] = {};
alignas(16) unsigned char hr_pDrawTreeTagValue[4096] = {};

}  // extern "C"
