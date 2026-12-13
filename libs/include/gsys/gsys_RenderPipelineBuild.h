#pragma once
// What the render pipeline's build (job_list_build_b) gives the game's code: its arguments, the objects it makes in
// place and the engine functions it calls (not ported).

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace sead {
class Heap;
}  // namespace sead

namespace gsys {

class RenderPipeline;
struct EnvObject;
struct EnvObjectSet;
struct ModelUnit;
struct RenderViewHelper;
struct SetupAllocContext;
struct SunShadowModule;
struct ViewItemRenderer;
struct VfxQueueSet;
struct PipelineEffects;
struct EnvFileName;
struct ModelResourceList;
struct ResourceNameArg;

/// The build's arguments (job_list_build_b's x1)
struct PipelineBuildArgs {
    static constexpr s32 MaxBufferTypes = 128;

    s32 viewCount = 0;                    // +0x00
    u8 reserved04[0xd] = {};
    u8 unk11 = 0;                         // +0x11: into the work item +0x1c8's arguments
    u8 reserved12[0x16] = {};
    s32 bufferCounts[MaxBufferTypes] = {};   // +0x28: by environment object type, added to the options'
};
static_assert(NN_OFFSETOF(PipelineBuildArgs, unk11) == 0x11);
static_assert(NN_OFFSETOF(PipelineBuildArgs, bufferCounts) == 0x28);

/// The counts of an environment object set's objects by type (an engine class; its table the game's)
struct EnvBufferCounts {
    static constexpr s32 MaxTypes = 128;

    const void* pVtable = nullptr;
    s32 counts[MaxTypes] = {};            // +0x008: a type past the last: the first
    s32 total = 0;                        // +0x208: the counts' sum
    u32 unk20c = 0;                       // +0x20c
    s32 viewCount = 0;                    // +0x210

    s32& At(u32 type) { return counts[type < MaxTypes ? type : 0]; }
    /// A type's count (the total kept)
    void Set(u32 type, s32 count) {
        s32& slot = At(type);
        total -= slot;
        slot = count;
        total += count;
    }
};
static_assert(NN_OFFSETOF(EnvBufferCounts, total) == 0x208);
static_assert(NN_OFFSETOF(EnvBufferCounts, viewCount) == 0x210);

/// The environment files' object's setup (the pipeline's object +0x38e0; its table the game's)
struct EnvFileSetup {
    const void* pVtable = nullptr;
    u64 unk08 = 0;                        // +0x08: the options' +0xf30
};

/// The work item +0x1c8's arguments
struct ViewWork1c8Arg {
    u32 unk00 = 0;                        // the options' +0x1fd8
    u32 unk04 = 0;
    u32 unk08 = 0;
    u32 unk0c = 0;
    s32 viewCount = 0;                    // +0x10
    u32 unk14 = 0;
    u8 unk18 = 0;                         // +0x18: the build's unk11
};
static_assert(NN_OFFSETOF(ViewWork1c8Arg, unk18) == 0x18);

/// The probes' capture's arguments (constructed by probe_capture_arg_init)
struct ProbeCaptureArg {
    s32 viewCount;                        // +0x00
    u8 reserved04[0x24];
    EnvObjectSet* pEnvObjects;            // +0x28
    const void* pObject3b68Part;          // +0x30: the pipeline's object +0x3b68's +0x5b0, or null
    void* pObject38e0;                    // +0x38
    u32 unk40;                            // +0x40: the options' +0x13c8, +0x13e8, +0x1408
    u32 unk44;
    u32 unk48;
    u8 reserved4c[4];
    u32 unk50;                            // +0x50: the options' +0x13a8
    s32 clusterElementCount;              // +0x54
    u8 probeClusters;                     // +0x58: the options' useClusters & useProbeClusters
    u8 reserved59[7];
};
static_assert(NN_OFFSETOF(ProbeCaptureArg, pObject38e0) == 0x38);
static_assert(NN_OFFSETOF(ProbeCaptureArg, probeClusters) == 0x58);

/// model_unit_init's record as the game lays it out
struct ModelInitRecordOfGame {
    const void* pRes = nullptr;           // +0x00: the model resource
    s32 viewCount = 0;                    // +0x08
    s32 copyCount = -1;                   // +0x0c
    u64 unk10 = 0;                        // +0x10
    u8 unk18 = 0;                         // +0x18
    u8 unk19 = 0;
    u16 unk1a = 0;                        // +0x1a
    u32 unk1c = 0;                        // +0x1c: (left over from the views' setup in the game's stack)
    u64 unk20 = 0;                        // +0x20
};
static_assert(sizeof(ModelInitRecordOfGame) == 0x28);

/// The vfx queue set's name and pipeline (vfx_queue_set_create's x2)
struct VfxQueueSetName {
    const char* pName = nullptr;
    RenderPipeline* pPipeline = nullptr;
};

/// The pipeline's listener as the build calls it (the game's object)
struct GUEST_CLASS(vt_render_pipeline_listener) RenderPipelineListenerOfGame {
    /// The environment objects' counts, before the build's are added (+0x0)
    GUEST_VIRTUAL(0x0) void OnBuildCounts(RenderPipeline& pipeline, EnvBufferCounts& counts);
    /// An environment file's counts (+0x8)
    GUEST_VIRTUAL(0x8) void OnEnvFileCounts(RenderPipeline& pipeline, u32 index, EnvBufferCounts& counts);
    /// The build's end (+0x10)
    GUEST_VIRTUAL(0x10) void OnBuilt(RenderPipeline& pipeline, const PipelineBuildArgs& args);
};

GUEST_CALL(env_set_create) void CreateEnvObjectSet(EnvObjectSet* pSet, const EnvBufferCounts* pCounts, sead::Heap* pHeap);
GUEST_CALL(env_set_link_object) void LinkEnvObject(EnvObjectSet* pSet, EnvObject* pObject);
/// An object of a type by its index in the type (null past the type's count)
GUEST_CALL(env_set_typed_object_a) EnvObject* GetEnvObjectA(EnvObjectSet* pSet, u32 index);
GUEST_CALL(env_set_typed_object_b) EnvObject* GetEnvObjectB(EnvObjectSet* pSet, u32 index);
GUEST_CALL(env_set_ambient_light) EnvObject* GetEnvAmbientLight(EnvObjectSet* pSet, u32 index);
GUEST_CALL(env_set_fog) EnvObject* GetEnvFog(EnvObjectSet* pSet, u32 index);
GUEST_CALL(env_set_typed_object_c) EnvObject* GetEnvObjectC(EnvObjectSet* pSet, u32 index);
GUEST_CALL(env_set_typed_object_d) EnvObject* GetEnvObjectD(EnvObjectSet* pSet, u32 index);
GUEST_CALL(env_set_shadow_entry) EnvObject* GetEnvShadowEntry(EnvObjectSet* pSet, u32 index);
GUEST_CALL(env_set_typed_object_e) EnvObject* GetEnvObjectE(EnvObjectSet* pSet, u32 index);
GUEST_CALL(env_set_typed_object_f) EnvObject* GetEnvObjectF(EnvObjectSet* pSet, u32 index);

GUEST_CALL(pipeline_env_files_create) void CreateEnvFiles(void* pObject, const EnvFileSetup* pSetup, EnvObjectSet* pSet,
                                                          sead::Heap* pHeap);
GUEST_CALL(pipeline_env_file_add) void AddEnvFile(void* pObject, EnvFileName* pName, EnvBufferCounts* pCounts, s32 count,
                                                  sead::Heap* pHeap);
GUEST_CALL(pipeline_queue_build_create) void CreateQueueBuild(void* pObject, RenderPipeline* pPipeline, u32 queueCount,
                                                              s32 listCapacity, s32 drawListCapacity, s32 unk,
                                                              s32 viewCount, SetupAllocContext* pContext);
GUEST_CALL(pipeline_object3b68_ctor) void ConstructObject3b68(void* pObject);
GUEST_CALL(pipeline_object3b68_create) void CreateObject3b68(void* pObject, s32 viewCount, sead::Heap* pHeap);
GUEST_CALL(pipeline_object3b70_ctor) void ConstructObject3b70(void* pObject);
GUEST_CALL(pipeline_object3b70_create) void CreateObject3b70(void* pObject, s32 viewCount, s32 unk, sead::Heap* pHeap);
GUEST_CALL(cull_geometry_mgr_ctor) void ConstructGeometryCullingMgr(void* pObject);
GUEST_CALL(gpu_result_block_a_create) void CreateGeometryCullingMemory(void* pObject, const u32* pArg,
                                                                      SetupAllocContext* pContext);
GUEST_CALL(view_work_1c8_create) void CreateViewWork1c8(void* pItem, const ViewWork1c8Arg* pArg, SetupAllocContext* pContext);
GUEST_CALL(probe_capture_arg_init) void InitProbeCaptureArg(ProbeCaptureArg* pArg);
GUEST_CALL(probe_capture_create) void CreateProbeCapture(void* pObject, const ProbeCaptureArg* pArg,
                                                         SetupAllocContext* pContext);
GUEST_CALL(shadow_module_init) void InitSunShadowModule(SunShadowModule* pModule, s32 viewCount, EnvObjectSet* pSet,
                                                        void* pItem1c8, SetupAllocContext* pContext);
GUEST_CALL(view_helper_create) void CreateViewHelper(RenderViewHelper* pHelper, const u32* pArg, SetupAllocContext* pContext);
GUEST_CALL(item_renderer_create) void CreateItemRenderer(ViewItemRenderer* pRenderer, const u32* pArg, EnvObjectSet* pSet,
                                                         SetupAllocContext* pContext);
GUEST_CALL(scene_stages_init) void InitSceneStages(void* pStages, const u32* pArg, SetupAllocContext* pContext);
GUEST_CALL(view_records_create) void CreateViewRecords(s32* pViewCount, s32 count, sead::Heap* pHeap);
GUEST_CALL(pipeline_effects_create) void CreatePipelineEffects(PipelineEffects* pEffects, sead::Heap* pHeap, void* pFile);
GUEST_CALL(pipeline_unit_init) void InitPipelineUnit(RenderPipeline* pPipeline, s32 kind, s32 viewCount,
                                                     SetupAllocContext* pContext);
GUEST_CALL(model_resource_find) const void* FindModelResource(ModelResourceList* pList, const ResourceNameArg* pName);
GUEST_CALL(model_unit_init) void InitModelUnitOfGame(void* pUnit, const ModelInitRecordOfGame* pRecord,
                                                     SetupAllocContext* pEnv, SetupAllocContext* pContext);
GUEST_CALL(item_renderer_scene_unit_set) void SetItemRendererSceneUnit(ViewItemRenderer* pRenderer, const void* pUnit);
GUEST_CALL(vfx_queue_set_create) void CreateVfxQueueSet(VfxQueueSet* pSet, sead::Heap* pHeap, const VfxQueueSetName* pName);
GUEST_CALL(job_list_capacity) void SetJobListCapacity(u32* pEntryLimit, s32 count, sead::Heap* pHeap);

}  // namespace gsys
