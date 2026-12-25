#pragma once

#include "engine/engine_Boundary.h"
#include "engine/engine_CallList.h"
#include "nn/mem/mem_AlignedAllocate.h"
#include "nn/types.h"

// The way from translated code into what the game still runs (engine_CallList.h)

extern "C" {
#define ENGINE_CALL(result, name, parameters, ...) result hr_engine_##name parameters;
    ENGINE_FUNCTION_LIST(ENGINE_CALL)
    ENGINE_SYSTEM_LIST(ENGINE_CALL)
#undef ENGINE_CALL
#define ENGINE_SLOT(name) extern void* hr_##name;
    ENGINE_SLOT_LIST(ENGINE_SLOT)
#undef ENGINE_SLOT
}

namespace gsys {
struct GpuTimes;
}  // namespace gsys
namespace sead {
class Random;
struct MethodTreeNode;
}  // namespace sead

namespace engine {

/// The game's random number generator (sead_random_global_create makes it)
__attribute__((weak)) extern sead::Random* const s_pRandom;

__attribute__((weak)) extern const void* pBakeLightParamType;
__attribute__((weak)) extern const void* pCubeQueryType;
__attribute__((weak)) extern const void* const pCubeQueryTypeVtable[];
__attribute__((weak)) extern const void* pTeraDrawerUnitType;
__attribute__((weak)) extern const void* pModelUnitType;
__attribute__((weak)) extern const void* const pModelUnitTypeVtable[];
__attribute__((weak)) extern const void* pModelUnitBaseType;
__attribute__((weak)) extern const void* const pModelUnitBaseTypeVtable[];
__attribute__((weak)) extern const void* pViewBlockOwnerType;
__attribute__((weak)) extern const void* const pViewBlockOwnerTypeVtable[];
__attribute__((weak)) extern const void* const pTeraDrawerUnitTypeVtable[];
__attribute__((weak)) extern const void* pSceneShadingAnalyzerParamType;
__attribute__((weak)) extern const void* pRenderBufferType;
__attribute__((weak)) extern const void* pSettingsType;
__attribute__((weak)) extern const void* const pSettingsTypeVtable[];
__attribute__((weak)) extern const void* pWaterSurfaceType;
__attribute__((weak)) extern const void* pHeightMapParamType;
__attribute__((weak)) extern const void* pWaterSurfaceParamType;
__attribute__((weak)) extern const void* const pParamTypeVtable[];
__attribute__((weak)) extern unsigned char pHolderVtable[];
__attribute__((weak)) extern unsigned char pHolderBaseVtable[];
__attribute__((weak)) extern unsigned char pGraphicsDeviceVtable[];     // sead's graphics device (agl::GraphicsDevice)
__attribute__((weak)) extern unsigned char pGraphicsDelegateVtable[];   // its delegate's class
__attribute__((weak)) extern unsigned char pWindowFrameBufferVtable[];  // sead's frame buffer of the window (agl::WindowFrameBuffer)       // the delegate's method (code that returns)
__attribute__((weak)) extern GuestCode pNvnProcSlots[];             // the game's NVN proc slots (pfn_nvn*, 735)
// (sead_framework_graphics_init's: the presentation thread's delegate's class)
__attribute__((weak)) extern unsigned char pPresentDelegateVtable[];
__attribute__((weak)) extern unsigned char pDriverQueuesVtable[];     // agl::driver's queues'
__attribute__((weak)) extern unsigned char pCopyListVtable[];         // agl::lyr::CopyList's (the render manager's copy list)
__attribute__((weak)) extern unsigned char pOwnControlListVtable[];   // agl::lyr::OwnControlList's
__attribute__((weak)) extern unsigned char pLayerListVtable[];        // agl::lyr::LayerList's (the list recorder's lists)
__attribute__((weak)) extern const char pUntitledName[];              // "untitled": its name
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
__attribute__((weak)) extern const f32 pUnitScale[];      // 1, 1
__attribute__((weak)) extern const f32 pZeroPosition[];   // 0, 0
__attribute__((weak)) extern const f32 pSkyTableFill[];
__attribute__((weak)) extern const s8 pCurlNoiseTable[];   // 32 x 32 x 32 cells of 3 (CurlNoise)
__attribute__((weak)) extern const f32 pDivide32Vertices[];   // the tables of 2, 3, 4, 6, 8, 12, 20, 32 xyz (EmitterDivide32)
__attribute__((weak)) extern const f32 pDivide64Vertices[];   // the tables of 2..64 xyz (EmitterDivide64)
__attribute__((weak)) extern const char pEmptyString[];
// the resource jobs' names, the game's own strings (a job's +0x80 holds the pointer)
__attribute__((weak)) extern const char pUnloadJobName[];            // "Unload"
__attribute__((weak)) extern const char pUnloadForSyncJobName[];     // "Unload(ForSync)"
__attribute__((weak)) extern const char pLoadForSyncJobName[];       // "Load(ForSync)"
__attribute__((weak)) extern const char pClearCacheJobName[];        // "ClearCache"
__attribute__((weak)) extern const char pClearCachesJobName[];       // "ClearCaches"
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
__attribute__((weak)) extern void* const pPhysicsSystem;               // +0xc0 the world (its +0x108: the body pool)
__attribute__((weak)) extern unsigned char pSetupAllocContextVtable[];  // gsys::SetupAllocContext's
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
__attribute__((weak)) extern const void* pActorModelParamType;
__attribute__((weak)) extern const void* const pActorModelParamTypeVtable[];
/// The type static of the actor appearance component's parameter object (its class not known; the vtable is the one above)
__attribute__((weak)) extern const void* pActorAppearanceParamType;
__attribute__((weak)) extern const void* pActorModelGroupParamType;
__attribute__((weak)) extern const void* pActorModelResourceType;
__attribute__((weak)) extern const void* const pActorModelResourceTypeVtable[];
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
__attribute__((weak)) extern gsys::GpuTimes* const pGpuTimes;
__attribute__((weak)) extern unsigned char pPerfItemDelegateVtable[];     // the "Perf" layer item's delegate's (slot 0 dynres_gpu_timestamps)
__attribute__((weak)) extern unsigned char pLayerItemVtable[];            // agl::lyr::LayerItem's
__attribute__((weak)) extern unsigned char pLayerRendererArgVtable[];     // agl::lyr::LayerRenderer::InitArg's
__attribute__((weak)) extern unsigned char pFrameSubmitDelegateVtable[];  // the frame's submit delegate's (vt_frame_submit_delegate)
/// sead::ControllerMgr's instance (+0x178 the controllers' count, +0x180 the controllers)
__attribute__((weak)) extern unsigned char* const pControllerMgr;
__attribute__((weak)) extern unsigned char pMovieRendererVtable[];   // the plain movie renderer's, from its first function
__attribute__((weak)) extern unsigned char pGpuMemBlockVtable[];     // agl's GPU memory block's
__attribute__((weak)) extern const unsigned char pGpuMemBlockVirtuals[];   // agl's GPU memory block's, its address point (vt_gpu_mem_block)
__attribute__((weak)) extern const unsigned char pUniformBlockVirtuals[];   // agl::UniformBlock's, its address point
__attribute__((weak)) extern const unsigned char pFrustumVirtuals[];        // sead::Frustum's, its address point
__attribute__((weak)) extern const unsigned char pEnvWriteDummyVirtuals[];  // the empty delegate an environment block starts with
__attribute__((weak)) extern const unsigned char pVertexBufferVirtuals[];   // agl::VertexBuffer's
__attribute__((weak)) extern const unsigned char pIndexStreamVirtuals[];    // agl::IndexStream's
__attribute__((weak)) extern const unsigned char pVertexArrayVirtuals[];    // agl::VertexArray's
__attribute__((weak)) extern const unsigned char pOcclusionQueryVirtuals[]; // agl's occlusion query's (the base class's)
__attribute__((weak)) extern const unsigned char pOcclusionQueryMemoryVirtuals[];   // its reports' GPU memory block's
__attribute__((weak)) extern const char pOcclusionQueryName[];              // "agl::cull::OcclusionQuery"
__attribute__((weak)) extern const unsigned char pGpuTimestampSetVirtuals[];      // agl::perf's report set's (0xc0 bytes)
__attribute__((weak)) extern const unsigned char pGpuTimestampMemoryVirtuals[];   // its GPU memory block's (+0x50)
__attribute__((weak)) extern const unsigned char pGPUMemBlockVirtuals[];   // agl::GPUMemBlockBase's (its destructor's)
__attribute__((weak)) extern const unsigned char pPoolHeapVirtuals[];        // vt_gpu_pool_heap: a heap pool of one block
__attribute__((weak)) extern const unsigned char pPoolHeapFixedVirtuals[];   // vt_gpu_pool_heap_fixed: bumped blocks
__attribute__((weak)) extern const unsigned char pPoolHeapRangedVirtuals[];  // vt_gpu_pool_heap_ranged: a range heap's blocks
__attribute__((weak)) extern const char pPoolRangeHeapName[];                // "gpu": a ranged heap pool's range heap's name
__attribute__((weak)) extern const char pUnknownName[];                      // "Unknown": a pool's name where none is given
__attribute__((weak)) extern const char pTextureJpgInitializerName[];        // "agl::utl::TextureDataInitializerJPG"
__attribute__((weak)) extern const unsigned char pHeapMemoryResourceVirtuals[];   // a sead heap's nn::MemoryResource adapter's
__attribute__((weak)) extern const unsigned char pModelShaderSetVirtuals[];
__attribute__((weak)) extern const unsigned char pModelResourceVirtuals[];         // gsys::ModelResource's, its address point
__attribute__((weak)) extern const unsigned char pModelResourceSecondVirtuals[];   // its second base's in it
__attribute__((weak)) extern const unsigned char pModelResourceSecondBaseVirtuals[];   // the second base's own
__attribute__((weak)) extern const unsigned char pModelResourceMemberVirtuals[];   // its members' at +0x280, +0x288
__attribute__((weak)) extern const unsigned char pModelResourceBufferVirtuals[];   // its members' at +0xa0, +0xc0, at their end   // gsys::ModelShaderSet's, its address point
__attribute__((weak)) extern const char pDynamicUniformBlockName[];         // "agl::detail::DynamicUniformBlock"
__attribute__((weak)) extern const unsigned char pStorageBlockVirtuals[];   // agl::ShaderStorageBlock's, its address point
__attribute__((weak)) extern const unsigned char pStorageBlockListVirtuals[];   // a ring of storage blocks', its address point
__attribute__((weak)) extern const s32 pMeshPlacementRecordCounts[];        // the foliage mesh placements' records (3)
__attribute__((weak)) extern const char pTeraSceneHeapName[];               // "tera::Scene"
__attribute__((weak)) extern unsigned char pDebugMemberShapeDraw[];
__attribute__((weak)) extern unsigned char pMemberShapeDraw[];
__attribute__((weak)) extern unsigned char pCubeFilterVirtuals[];
__attribute__((weak)) extern unsigned char pCaptureAllocatorVirtuals[];
__attribute__((weak)) extern unsigned char pCaptureFormatsVirtuals[];
__attribute__((weak)) extern const u32 pNvnFormats[];
__attribute__((weak)) extern const u32 pGfxAddressModes[];         // nn::gfx's TextureAddressMode to NVN's wrap mode
__attribute__((weak)) extern const u32 pGfxComparisonFunctions[];  // nn::gfx's ComparisonFunction to NVN's compare function
__attribute__((weak)) extern const u32 pGfxReductionFilters[];     // a sampler's filter mode bits 8-9 to NVN's reduction filter
__attribute__((weak)) extern const f32 pGfxBorderColors[];         // nn::gfx's TextureBorderColorType to RGBA, 4 floats each
// nn::gfx's ResShaderVariation members by preference, as byte offsets: the binary program's (0x10), the intermediate
// one's (8), the source one's (0)
__attribute__((weak)) extern const s64 pGfxVariationProgramOffsets[];
__attribute__((weak)) extern const unsigned char pShaderProgramVirtuals[];   // agl::ShaderProgram's, its address point
__attribute__((weak)) extern const s32 pSampleClassOffsets[];
__attribute__((weak)) extern unsigned char pLayer3DVirtuals[];
__attribute__((weak)) extern unsigned char pWindowBufferVirtuals[];
__attribute__((weak)) extern unsigned char pPerspectiveVirtuals[];
__attribute__((weak)) extern unsigned char pFrustumProjectionVirtuals[];
__attribute__((weak)) extern unsigned char pDirectProjectionVirtuals[];
// The render pipeline's build (gsys_RenderPipelineBuild.cpp): the tables of the objects it constructs inline, the
// environment objects' type indices and the guarded type objects of its casts, its names
__attribute__((weak)) extern unsigned char pModelUnitBaseVtable[];   // the engine's model unit base's (the build's inlined constructors)
__attribute__((weak)) extern unsigned char pModelEventHandlerVtable[];   // a model unit's event handler's (+0x90)
__attribute__((weak)) extern unsigned char pModelUnitVtable[];   // gsys::ModelUnit's
__attribute__((weak)) extern unsigned char pModelUnitVtableC0[];   // gsys::ModelUnit's at +0xc0
__attribute__((weak)) extern unsigned char pModelUnitVtable170[];   // gsys::ModelUnit's at +0x170
__attribute__((weak)) extern unsigned char pModelGroupVtable[];   // gsys::ModelGroup's (model_group_create)
__attribute__((weak)) extern unsigned char pModelGroupSecondaryVtable[];   // gsys::ModelGroup's second base's
__attribute__((weak)) extern unsigned char pAnimControllerVtable[];   // gsys::AnimController's (anim_controller_construct)
__attribute__((weak)) extern unsigned char pModelInitHeapVtable[];   // the model unit's making's heap's (gsys::ModelInitHeap)
__attribute__((weak)) extern unsigned char pDrawBlockSetVtable[];   // a view's LOD block's blocks' set's (gsys::DrawBlockSet, the block's +0x90)
__attribute__((weak)) extern unsigned char pVfxQueueSetBaseVtable[];   // the vfx queue set's base's
__attribute__((weak)) extern unsigned char pVfxQueueSetVtable[];   // the vfx queue set's
__attribute__((weak)) extern unsigned char pEnvBufferCountsVtable[];   // the environment objects' counts' (the build's)
__attribute__((weak)) extern unsigned char pEnvFileCountsVtable[];   // an environment file's counts'
__attribute__((weak)) extern unsigned char pEnvFileSetupVtable[];   // the environment files' setup's
__attribute__((weak)) extern unsigned char pEnvPipelineObjectVtable[];   // the type object of the environment objects told their pipeline
__attribute__((weak)) extern unsigned char pEnvLightTypeVtable[];   // the type object of the directional and hemisphere lights' casts
__attribute__((weak)) extern unsigned char pEnvCTypeVtable[];   // the type object of the environment object type C's cast
__attribute__((weak)) extern unsigned char pReflectionDrawModelsVtable[];   // the reflection's models-drawing callback's
__attribute__((weak)) extern const s32 s_EnvBufferTypeCount;   // the environment object types
__attribute__((weak)) extern u64 s_EnvPipelineCastGuard;
__attribute__((weak)) extern const void* s_EnvPipelineCastType;
__attribute__((weak)) extern u64 s_EnvLightCastGuard;
__attribute__((weak)) extern const void* s_EnvLightCastType;
__attribute__((weak)) extern u64 s_EnvCCastGuard;
__attribute__((weak)) extern const void* s_EnvCCastType;
__attribute__((weak)) extern u64 s_EnvHemisphereCastGuard;
__attribute__((weak)) extern const void* s_EnvHemisphereCastType;
__attribute__((weak)) extern u64 s_EnvDCastGuard;
__attribute__((weak)) extern const void* s_EnvDCastType;
__attribute__((weak)) extern const s16* const pEnvIndexA;
__attribute__((weak)) extern const s16* const pEnvIndexB;
__attribute__((weak)) extern const s16* const pEnvIndexC;
__attribute__((weak)) extern const s16* const pEnvIndexD;
__attribute__((weak)) extern const s16* const pEnvIndexE;
__attribute__((weak)) extern const s16* const pEnvIndexF;
__attribute__((weak)) extern const s16* const pEnvIndexG;
__attribute__((weak)) extern const s16* const pEnvIndexH;
__attribute__((weak)) extern const char pEnvFileNameString[];
__attribute__((weak)) extern const char pPipelineShapeName0[];
__attribute__((weak)) extern const char pPipelineShapeName1[];
__attribute__((weak)) extern const char pPipelineShapeName2[];
__attribute__((weak)) extern const char pModelUnitName[];   // "モデル"
__attribute__((weak)) extern const char pVfxQueueSetName[];   // "vfxDrawProcedural"
// The vfx queue set's shape slots' names, "ParticlePass_" and the pass
__attribute__((weak)) extern const char pParticlePassPreColorCopy[];
__attribute__((weak)) extern const char pParticlePassPostColorCopy[];
__attribute__((weak)) extern const char pParticlePassColorCopyAfter[];
__attribute__((weak)) extern const char pParticlePassReduceBuffer[];
__attribute__((weak)) extern const char pParticlePassReduceBufferQuat[];
__attribute__((weak)) extern const char pParticlePassOpa[];
__attribute__((weak)) extern const char pParticlePassDepthShadow[];
__attribute__((weak)) extern const char pParticlePassAfterToneMapping[];
__attribute__((weak)) extern unsigned char pEnvDirectionalLightVtable[];
__attribute__((weak)) extern unsigned char pEnvAmbientLightVtable[];
__attribute__((weak)) extern unsigned char pEnvHemisphereLightVtable[];
__attribute__((weak)) extern unsigned char pEnvFogVtable[];
__attribute__((weak)) extern unsigned char pEnvIndexDirectionalLight[];
__attribute__((weak)) extern unsigned char pEnvIndexAmbientLight[];
__attribute__((weak)) extern unsigned char pEnvIndexHemisphereLight[];
__attribute__((weak)) extern unsigned char pEnvIndexFog[];
__attribute__((weak)) extern const s16* const pShadowEntryKind;
__attribute__((weak)) extern const void* const pComputeListNames[];
__attribute__((weak)) extern const f32 pCubeFaceBasis[][9];
__attribute__((weak)) extern unsigned char pDrawTreeTagValue[];

#define ENGINE_CALL(result, name, parameters, ...) \
    inline result name parameters { return hr_engine_##name(__VA_ARGS__); }
ENGINE_FUNCTION_LIST(ENGINE_CALL)
ENGINE_SYSTEM_LIST(ENGINE_CALL)
#undef ENGINE_CALL

// Functions of the game not translated yet, called through the boundary (docs/boundary.md)
GUEST_CALL(sead_persp_proj_inline_a) const void* projection_matrix(void* pProjection);   // (the matrix brought up to date)
GUEST_CALL(debug_clear_color_bytes) const u8* debug_clear_color(void* pDebug);
GUEST_CALL(sead_method_tree_call) void sead_method_tree_call(sead::MethodTreeNode* pNode);
GUEST_CALL(gfx_immediate_wait) void gfx_immediate_wait(void* pList);
GUEST_CALL(heap_alloc_ptr) void* heap_alloc(u64 size, void* pHeap, s32 align);
GUEST_CALL(heap_new_in_heap) void* heap_new(u64 size, void* pHeap, s32 align);
/// heap_new of the size rounded up to the alignment (nn::mem::AlignedAllocateWith), and that size: of the heap as its
/// caller holds it
template <typename Heap, typename T>
nn::mem::AlignedAllocation AlignedAllocate(Heap* pHeap, T size, u64 alignment) {
    return nn::mem::AlignedAllocateWith(size, alignment,
                                        [&](u64 rounded, u64 align) { return heap_new(rounded, pHeap, static_cast<s32>(align)); });
}
GUEST_CALL(heap_malloc) void* heap_malloc(u64 size);   // the game's malloc
GUEST_CALL(heap_free) void heap_free(void* pMemory);   // the game's free
GUEST_CALL(heap_operator_delete_size) void heap_delete(void* pObject, u64 size);   // the game's sized operator delete
// A guarded static's start and end (libc++abi's): the start is non-zero when the caller makes the static
GUEST_CALL(std_cxa_guard_acquire) s32 cxa_guard_acquire(u64* pGuard);
GUEST_CALL(std_cxa_guard_release) void cxa_guard_release(u64* pGuard);
// A static's destructor registered for the exit (the game's __cxa_atexit): 0, or -1 when its table is full
GUEST_CALL(std_cxa_atexit) s32 cxa_atexit(const void* pFunction, void* pObject, const void* pDsoHandle);
__attribute__((weak)) extern const unsigned char pDsoHandle[];   // the executable's DSO handle, as its statics register

struct Addresses {
#define ENGINE_ADDRESS(name) void* name = nullptr;
    ENGINE_ADDRESS_LIST(ENGINE_ADDRESS)
#undef ENGINE_ADDRESS
};

/// A place where the game's code and the translated code allocate the same dynamic texture
enum class TexturePlace : u32 {
#define ENGINE_PLACE(name) name,
    ENGINE_TEXTURE_PLACE_LIST(ENGINE_PLACE)
#undef ENGINE_PLACE
};

inline Addresses addresses;

/// A class's type object for the run-time casts (sead's RuntimeTypeInfo): a guarded static of the game's that is only
/// its table of virtual functions, made here at its first use as the game's code makes it. Its address is the cast's
/// argument (the casts compare it)
inline const void* MakeTypeObject(const void*& type, const void* const* pTypeVtable) {
    type = pTypeVtable + 2;
    return &type;
}

/// Whether an object's virtual function table is the one at pTable
inline bool HasVirtuals(const void* pObject, const void* pTable) { return *static_cast<const void* const*>(pObject) == pTable; }

/// Whether the object was made by the game: its virtual function table lies in the game's image
inline bool IsEngineObject(const void* pObject) {
    const auto* pTable = *static_cast<const u8* const*>(pObject);
    return pTable >= addresses.pImageBegin && pTable < addresses.pImageEnd;
}

}  // namespace engine
