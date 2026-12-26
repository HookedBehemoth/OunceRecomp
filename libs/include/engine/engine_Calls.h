#pragma once

#include "engine/engine_Boundary.h"
#include "engine/engine_CallList.h"
#include "nn/mem/mem_AlignedAllocate.h"
#include "nn/types.h"

// The way from translated code into what the game still runs (engine_CallList.h)

namespace gsys {
struct GpuTimes;
}  // namespace gsys
namespace sead {
class Heap;
class Random;
struct MethodTreeNode;
}  // namespace sead

namespace engine {

/// The game's random number generator (sead_random_global_create makes it)
extern sead::Random* const s_pRandom;
/// The render pipelines (gsys::s_pRmRoot too): each file that reads them has its own view of the parts that it reads
extern void* const pPipelineList;

extern const void* pBakeLightParamType;
extern const void* pCubeQueryType;
extern const void* const pCubeQueryTypeVtable[];
extern const void* pTeraDrawerUnitType;
extern const void* pTeraNormalMapType;
extern const void* pModelUnitType;
extern const void* const pModelUnitTypeVtable[];
extern const void* pModelUnitBaseType;
extern const void* const pModelUnitBaseTypeVtable[];
extern const void* pBakeLightResourceType;
extern const void* const pBakeLightResourceTypeVtable[];
extern const void* pViewBlockOwnerType;
extern const void* const pViewBlockOwnerTypeVtable[];
extern const void* const pTeraDrawerUnitTypeVtable[];
extern const void* const pTeraNormalMapTypeVtable[];
extern const void* pRenderBufferType;
extern const void* const pParamTypeVtable[];
extern unsigned char pHolderVtable[];
extern unsigned char pHolderBaseVtable[];
extern unsigned char pGraphicsDeviceVtable[];     // sead's graphics device (agl::GraphicsDevice)
extern unsigned char pGraphicsDelegateVtable[];   // its delegate's class
extern unsigned char pWindowFrameBufferVtable[];  // sead's frame buffer of the window (agl::WindowFrameBuffer)       // the delegate's method (code that returns)
extern GuestCode pNvnProcSlots[];             // the game's NVN proc slots (pfn_nvn*, 735)
// (agl::DisplayFrame::InitializeGraphicsSystem's: the presentation thread's delegate's class)
extern unsigned char pPresentDelegateVtable[];
extern unsigned char pDriverQueuesVtable[];     // agl::driver's queues'
extern unsigned char pCopyListVtable[];         // agl::lyr::CopyList's (the render manager's copy list)
extern unsigned char pOwnControlListVtable[];   // agl::lyr::OwnControlList's
extern unsigned char pLayerListVtable[];        // agl::lyr::LayerList's (the list recorder's lists)
extern const char pUntitledName[];              // "untitled": its name
extern unsigned char pViewportVtable[];
extern const void* const pRenderBufferVtable[];
extern unsigned char pColorTargetVtable[];
extern const f32 pClearColor[];
extern const void* const pRenderBufferTypeVtable[];
extern const void* pVfxPointLightType;     // the effects' lights' runtime types (f_82bea690)
extern const void* pVfxNaviLightType;
extern const void* pVfxSpotLightType;     // LightType 3
extern const void* pVfxLineLightType;     // LightType 1
extern const void* pVfxLightVolumeType;   // LightType 7
extern const void* const pVfxLightTypeVtable[];
extern const void* pWindowOwnerType;
extern const void* const pWindowOwnerTypeVtable[];
extern const f32 pUnitScale[];      // 1, 1
extern const f32 pZeroPosition[];   // 0, 0
extern const f32 pSkyTableFill[];
extern const s8 pCurlNoiseTable[];   // 32 x 32 x 32 cells of 3 (CurlNoise)
extern const f32 pDivide32Vertices[];   // the tables of 2, 3, 4, 6, 8, 12, 20, 32 xyz (EmitterDivide32)
extern const f32 pDivide64Vertices[];   // the tables of 2..64 xyz (EmitterDivide64)
extern const char pEmptyString[];
// the resource jobs' names, the game's own strings (a job's +0x80 holds the pointer)
extern const char pUnloadJobName[];            // "Unload"
extern const char pUnloadForSyncJobName[];     // "Unload(ForSync)"
extern const char pLoadForSyncJobName[];       // "Load(ForSync)"
extern const char pClearCacheJobName[];        // "ClearCache"
extern const char pClearCachesJobName[];       // "ClearCaches"
extern unsigned char pDefaultCamera[];
extern unsigned char pDefaultProjection[];
extern const char pConstantsBlockName[];
extern unsigned char pColorTargetVirtuals[];
extern unsigned char pDepthTargetVirtuals[];
extern unsigned char pCylinderQueryVtable[];
extern unsigned char pBoxQueryVtable[];
extern unsigned char pSphereQueryVtable[];
extern unsigned char pRayQueryVtable[];          // the physics world's ray query (EmissionSettings)
extern unsigned char pCollisionFilterVtable[];   // its filter info
extern void* const pPhysicsSystem;               // +0xc0 the world (its +0x108: the body pool)
extern unsigned char pSetupAllocContextVtable[];  // gsys::SetupAllocContext's
extern const unsigned char pShapeOptionListVirtuals[];   // gsys::ShapeOptionList's
extern const char pUndefinedName[];               // "Undefined"
extern unsigned char pUpRayQueryBaseVtable[];    // DisableIndoors' up-ray query (EmissionSettings)
extern unsigned char pUpRayQueryVtable[];
extern unsigned char pUpRayQueryPartVtable[];
extern const unsigned char pUpRayQueryDefaults[];   // its +0x28, 0x24 bytes
extern void* const pNamedProcs;                  // the procs by name: +0x50 their list
extern unsigned char* const pXLinkSlotBases[];   // the XLink slots by table: where they start
extern const u64 pXLinkSlotStrides[];            // and their size
extern unsigned char pDeviceDepthScale[];
extern unsigned char pDeviceDepthOffset[];
extern const void* pLayer3DType;
extern const void* const pLayer3DTypeVtable[];
extern const void* pDirectProjectionType;
extern const void* pPerspectiveType;
extern const void* const pPerspectiveTypeVtable[];
/// The type static of the actor appearance component's parameter object (its class not known; the vtable is the one above)
extern const void* pActorModelResourceType;
extern const void* const pActorModelResourceTypeVtable[];
extern const void* pRenderSizeType;
extern const void* pBaseResolutionType;
extern const void* pResolutionModesType;
extern const void* pResolutionSetType;
extern const void* pResolutionLevelType;
extern const f32 pFirstLevelBorder[];
extern const u8* const pCameraNameOwner;
extern unsigned char pLightSelectCopy[];
extern unsigned char pLightUpdateView[];
extern unsigned char pLightGather[];
extern unsigned char pEmptyViewProjection[];
extern unsigned char pEmptyShapeDraw[];
extern unsigned char pEmptyViewObserver[];
extern unsigned char pEmptyReflectionModels[];
extern unsigned char pEmptyDepthListener[];
extern unsigned char pEmptySmaaOutput[];
extern unsigned char pMemberCallbackVirtuals[];
extern gsys::GpuTimes* pGpuTimes;
extern unsigned char pPerfItemDelegateVtable[];     // the "Perf" layer item's delegate's (slot 0 agl::lyr::LayerItemCall::InvokeGpuTimesItem)
extern unsigned char pLayerItemVtable[];            // agl::lyr::LayerItem's
extern unsigned char pLayerRendererArgVtable[];     // agl::lyr::LayerRenderer::InitArg's
/// sead::ControllerMgr's instance (+0x178 the controllers' count, +0x180 the controllers)
extern unsigned char* const pControllerMgr;
extern unsigned char pMovieRendererVtable[];   // the plain movie renderer's, from its first function
extern unsigned char pGpuMemBlockVtable[];     // agl's GPU memory block's
extern const unsigned char pGpuMemBlockVirtuals[];   // agl's GPU memory block's, its address point (vt_gpu_mem_block)
extern const unsigned char pUniformBlockVirtuals[];   // agl::UniformBlock's, its address point
extern const unsigned char pFrustumVirtuals[];        // sead::Frustum's, its address point
extern const unsigned char pEnvWriteDummyVirtuals[];  // the empty delegate an environment block starts with
extern const unsigned char pVertexBufferVirtuals[];   // agl::VertexBuffer's
extern const unsigned char pIndexStreamVirtuals[];    // agl::IndexStream's
extern const unsigned char pVertexArrayVirtuals[];    // agl::VertexArray's
extern const unsigned char pOcclusionQueryVirtuals[]; // agl's occlusion query's (the base class's)
extern const unsigned char pOcclusionQueryMemoryVirtuals[];   // its reports' GPU memory block's
extern const char pOcclusionQueryName[];              // "agl::cull::OcclusionQuery"
extern const unsigned char pGpuTimestampSetVirtuals[];      // agl::perf's report set's (0xc0 bytes)
extern const unsigned char pGpuTimestampMemoryVirtuals[];   // its GPU memory block's (+0x50)
extern const unsigned char pGPUMemBlockVirtuals[];   // agl::GPUMemBlockBase's (its destructor's)
extern const unsigned char pSmaaDescriptorsVirtuals[]; // gsys::SmaaDescriptors'
extern const unsigned char pTextureArenaVirtuals[];    // agl::DynamicTextureArena's
extern const char pUnusedBlockName[];                  // "unused": an arena's block that is no texture's
extern const unsigned char pPoolHeapVirtuals[];        // vt_gpu_pool_heap: a heap pool of one block
extern const unsigned char pPoolHeapFixedVirtuals[];   // vt_gpu_pool_heap_fixed: bumped blocks
extern const unsigned char pPoolHeapRangedVirtuals[];  // vt_gpu_pool_heap_ranged: a range heap's blocks
extern const unsigned char pPoolHeapGroupVirtuals[];   // a heap's group of heap pools
extern const char pPoolRangeHeapName[];                // "gpu": a ranged heap pool's range heap's name
extern const char pUnknownName[];                      // "Unknown": a pool's name where none is given
extern const char pTextureJpgInitializerName[];        // "agl::utl::TextureDataInitializerJPG"
extern const unsigned char pHeapMemoryResourceVirtuals[];   // a sead heap's nn::MemoryResource adapter's
extern const unsigned char pModelShaderSetVirtuals[];
extern const unsigned char pModelResourceVirtuals[];         // gsys::ModelResource's, its address point
extern const unsigned char pModelResourceSecondVirtuals[];   // its second base's in it
extern const unsigned char pModelResourceSecondBaseVirtuals[];   // the second base's own
extern const unsigned char pModelResourceMemberVirtuals[];   // its members' at +0x280, +0x288
extern const unsigned char pModelResourceBufferVirtuals[];   // its members' at +0xa0, +0xc0, at their end   // gsys::ModelShaderSet's, its address point
extern const char pDynamicUniformBlockName[];         // "agl::detail::DynamicUniformBlock"
extern const unsigned char pStorageBlockVirtuals[];   // agl::ShaderStorageBlock's, its address point
extern const unsigned char pStorageBlockListVirtuals[];   // a ring of storage blocks', its address point
extern const s32 pMeshPlacementRecordCounts[];        // the foliage mesh placements' records (3)
extern const char pTeraSceneHeapName[];               // "tera::Scene"
extern unsigned char pDebugMemberShapeDraw[];
extern unsigned char pMemberShapeDraw[];
extern unsigned char pCubeFilterVirtuals[];
extern unsigned char pCaptureAllocatorVirtuals[];
extern unsigned char pCaptureFormatsVirtuals[];
extern const u32 pNvnFormats[];
extern const u32 pGfxAddressModes[];         // nn::gfx's TextureAddressMode to NVN's wrap mode
extern const u32 pGfxComparisonFunctions[];  // nn::gfx's ComparisonFunction to NVN's compare function
extern const u32 pGfxReductionFilters[];     // a sampler's filter mode bits 8-9 to NVN's reduction filter
extern const f32 pGfxBorderColors[];         // nn::gfx's TextureBorderColorType to RGBA, 4 floats each
// nn::gfx's ResShaderVariation members by preference, as byte offsets: the binary program's (0x10), the intermediate
// one's (8), the source one's (0)
extern const s64 pGfxVariationProgramOffsets[];
extern const unsigned char pShaderProgramVirtuals[];   // agl::ShaderProgram's, its address point
extern const unsigned char pShaderVariationsVirtuals[];   // agl::ShaderProgramVariations' (+0x08)
extern const s32 pSampleClassOffsets[];
extern unsigned char pLayer3DVirtuals[];
extern unsigned char pWindowBufferVirtuals[];
extern unsigned char pPerspectiveVirtuals[];
extern unsigned char pFrustumProjectionVirtuals[];
extern unsigned char pDirectProjectionVirtuals[];
// The render pipeline's build (gsys_RenderPipelineBuild.cpp): the tables of the objects it constructs inline, the
// environment objects' type indices and the guarded type objects of its casts, its names
extern unsigned char pModelUnitBaseVtable[];   // the engine's model unit base's (the build's inlined constructors)
extern unsigned char pModelEventHandlerVtable[];   // a model unit's event handler's (+0x90)
extern unsigned char pModelUnitVtable[];   // gsys::ModelUnit's
extern unsigned char pModelUnitVtableC0[];   // gsys::ModelUnit's at +0xc0
extern unsigned char pModelUnitVtable170[];   // gsys::ModelUnit's at +0x170
extern unsigned char pModelGroupVtable[];   // gsys::ModelGroup's (gsys::CreateModelGroup)
extern unsigned char pModelGroupSecondaryVtable[];   // gsys::ModelGroup's second base's
extern unsigned char pAnimControllerVtable[];   // gsys::AnimController's (gsys::AnimController::Construct)
extern unsigned char pSkeletalAnimVtable[];   // nn::g3d::SkeletalAnimObj's, MaterialAnimObj's, BoneVisibilityAnimObj's
extern unsigned char pMaterialAnimVtable[];
extern unsigned char pBoneVisibilityAnimVtable[];
extern unsigned char pModelInitHeapVtable[];   // the model unit's making's heap's (gsys::ModelInitHeap)
extern unsigned char pDrawBlockSetVtable[];   // a view's LOD block's blocks' set's (gsys::DrawBlockSet, the block's +0x90)
extern unsigned char pVfxQueueSetBaseVtable[];   // the vfx queue set's base's
extern unsigned char pVfxQueueSetVtable[];   // the vfx queue set's
extern unsigned char pEnvBufferCountsVtable[];   // the environment objects' counts' (the build's)
extern unsigned char pEnvFileCountsVtable[];   // an environment file's counts'
extern unsigned char pEnvFileSetupVtable[];   // the environment files' setup's
extern unsigned char pEnvPipelineObjectVtable[];   // the type object of the environment objects told their pipeline
extern unsigned char pEnvLightTypeVtable[];   // the type object of the directional and hemisphere lights' casts
extern unsigned char pEnvCTypeVtable[];   // the type object of the environment object type C's cast
extern unsigned char pReflectionDrawModelsVtable[];   // the reflection's models-drawing callback's
extern const s32 s_EnvBufferTypeCount;   // the environment object types
extern u64 s_EnvPipelineCastGuard;
extern const void* s_EnvPipelineCastType;
extern u64 s_EnvLightCastGuard;
extern const void* s_EnvLightCastType;
extern u64 s_EnvCCastGuard;
extern const void* s_EnvCCastType;
extern u64 s_EnvHemisphereCastGuard;
extern const void* s_EnvHemisphereCastType;
extern u64 s_EnvDCastGuard;
extern const void* s_EnvDCastType;
extern const s16* const pEnvIndexA;
extern const s16* const pEnvIndexB;
extern const s16* const pEnvIndexC;
extern const s16* const pEnvIndexD;
extern const s16* const pEnvIndexE;
extern const s16* const pEnvIndexF;
extern const s16* const pEnvIndexG;
extern const s16* const pEnvIndexH;
extern const char pEnvFileNameString[];
extern const char pPipelineShapeName0[];
extern const char pPipelineShapeName1[];
extern const char pPipelineShapeName2[];
extern const char pModelUnitName[];   // "モデル"
extern const char pVfxQueueSetName[];   // "vfxDrawProcedural"
// The vfx queue set's shape slots' names, "ParticlePass_" and the pass
extern const char pParticlePassPreColorCopy[];
extern const char pParticlePassPostColorCopy[];
extern const char pParticlePassColorCopyAfter[];
extern const char pParticlePassReduceBuffer[];
extern const char pParticlePassReduceBufferQuat[];
extern const char pParticlePassOpa[];
extern const char pParticlePassDepthShadow[];
extern const char pParticlePassAfterToneMapping[];
extern unsigned char pEnvDirectionalLightVtable[];
extern unsigned char pEnvAmbientLightVtable[];
extern unsigned char pEnvHemisphereLightVtable[];
extern unsigned char pEnvFogVtable[];
extern unsigned char pEnvProjectorVtable[];
extern unsigned char pEnvIndexDirectionalLight[];
extern unsigned char pEnvIndexAmbientLight[];
extern unsigned char pEnvIndexHemisphereLight[];
extern unsigned char pEnvIndexFog[];
extern unsigned char pEnvIndexProjector[];
extern const s16* const pShadowEntryKind;
extern const void* const pComputeListNames[];
extern const f32 pCubeFaceBasis[][9];
extern unsigned char pDrawTreeTagValue[];

// Functions of the game not translated yet, called through the boundary (docs/boundary.md)
GUEST_CALL() const u8* debug_clear_color(void* pDebug);
GUEST_CALL() void sead_method_tree_call(sead::MethodTreeNode* pNode);
GUEST_CALL() void* heap_alloc(u64 size, void* pHeap, s32 align);
GUEST_CALL() void* heap_new(u64 size, void* pHeap, s32 align);
/// heap_new of the size rounded up to the alignment (nn::mem::AlignedAllocateWith), and that size: of the heap as its
/// caller holds it
template <typename Heap, typename T>
nn::mem::AlignedAllocation AlignedAllocate(Heap* pHeap, T size, u64 alignment) {
    return nn::mem::AlignedAllocateWith(size, alignment,
                                        [&](u64 rounded, u64 align) { return heap_new(rounded, pHeap, static_cast<s32>(align)); });
}
/// Without a heap: the current one, or before there are any aligned_alloc
GUEST_CALL() void* heap_new_array(u64 size, sead::Heap* pHeap, s32 align);
GUEST_CALL() void* heap_malloc(u64 size);   // the game's malloc
GUEST_CALL() void heap_free(void* pMemory);   // the game's free
GUEST_CALL() void heap_delete(void* pObject, u64 size);   // the game's sized operator delete
// A guarded static's start and end (libc++abi's): the start is non-zero when the caller makes the static
GUEST_CALL() s32 cxa_guard_acquire(u64* pGuard);
GUEST_CALL() void cxa_guard_release(u64* pGuard);
// A static's destructor registered for the exit (the game's __cxa_atexit): 0, or -1 when its table is full
GUEST_CALL() s32 cxa_atexit(const void* pFunction, void* pObject, const void* pDsoHandle);
extern const unsigned char pDsoHandle[];   // the executable's DSO handle, as its statics register

/// Code of the game's that libs compares with, or stores where the game's code calls it (engine_Addresses.cpp)
struct Addresses {
    void* pShadowBias;   // LocalShadowManager::DrawBiasPerShape
    void* pDebugShapeDraw;   // the debug passes'
    void* pVfxBindFunction;   // the code that binds the engine's resources for an effect draw (gsys::BindVfxSystem)
    void* pVfxNoBindFunction;   // ... of a new effect manager (gsys::BindNoVfxSystem)
    void* pScenePrepare;   // members of the scene that the pipeline's lists call
    void* pSceneBeforeWater;
    void* pScenePhase;
    void* pSceneEnd;
    void* pSceneColorCopy;
    void* pStaticShadowBias;   // a pass key's delegate (LocalShadowManager::DrawStaticBiasPerShape)
    void* pCascadeJobCall;   // the sun shadow's: a cascade's jobs called
    void* pObserverNothing;   // function objects' functions that do nothing
    void* pVfxNothingA;
    void* pVfxNothingB;
    void* pPlayPolicyOnetime;   // g3d's play policies, an animation frame's function (AnimFrameCtrl)
    void* pPlayPolicyLoop;
    void* pShaderCompileMutexFinalize;   // the shader compile lock's destructor (the exit's)
    void* pGpuTimesItemDraw;   // gsys::DrawGpuTimesItem: the "Perf" layer item's method
    void* pEmptyItemMethod;   // a layer item's method that does nothing
    void* pLayer3dDrawMethod;   // gsys::DrawLayer3D: the 3D layer's item method
    void* pVfxNoCallback;   // the effects' callback before kind 4 that does nothing
    void* pWaterEffectsWait;   // gsys::WaitForEffectLists: the effects' callback before the water
    void* pFoliageShapeDraw;   // draw_delegate_gate_slot58: the foliage drawer's shape draw (FoliageDrawer::DrawShape)
    void* pGraphicsAllocate;   // the graphics library's allocator functions (nv::SetGraphicsAllocator's)
    void* pGraphicsFree;
    void* pGraphicsReallocate;
    void* pDevtoolsAllocate;   // the developer tools' over the SDK allocator
    void* pDevtoolsFree;
    void* pDevtoolsReallocate;
    void* pPresentThreadMethod;   // the Presentation Thread's member function (its delegate's)
    void* pModelTextureChanged;   // gsys::OnModelTextureChanged
    void* pGraphicsDeviceNoOp;   // the graphics device's delegate's method, which does nothing
};
extern const Addresses addresses;

/// A place where libs allocates a dynamic texture
enum class TexturePlace : u32 {
#define ENGINE_PLACE(name) name,
    ENGINE_TEXTURE_PLACE_LIST(ENGINE_PLACE)
#undef ENGINE_PLACE
};

/// A class's type object for the run-time casts (sead's RuntimeTypeInfo): a guarded static of the game's that is only
/// its table of virtual functions, made here at its first use as the game's code makes it. Its address is the cast's
/// argument (the casts compare it)
inline const void* MakeTypeObject(const void*& type, const void* const* pTypeVtable) {
    type = pTypeVtable + 2;
    return &type;
}

/// Whether an object's virtual function table is the one at pTable
inline bool HasVirtuals(const void* pObject, const void* pTable) { return *static_cast<const void* const*>(pObject) == pTable; }

/// Whether an address lies in the game's image
bool IsInImage(u64 address);
/// Whether the object was made by the game: its virtual function table lies in the game's image
inline bool IsEngineObject(const void* pObject) { return IsInImage(*static_cast<const u64*>(pObject)); }

}  // namespace engine
