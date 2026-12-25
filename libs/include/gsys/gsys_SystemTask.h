#pragma once
// gsys's system task (a sead task): its prepare makes the graphics systems at boot, agl's first (dta_create), then the
// layers, the settings and the scene's singletons

#include "agl/agl_GraphicsSettings.h"
#include "engine/engine_Boundary.h"
#include "gsys/gsys_DisplaySettings.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Framework.h"
#include "sead/sead_OffsetList.h"

namespace agl::lyr {
struct LayerProfiler;
struct LayerRenderer;
}  // namespace agl::lyr

namespace gsys {

struct GpuTimes;
struct ModelGroup;
struct LayerJob;
struct PictureSettings;
class RenderPipeline;
struct RenderPipelineManager;
struct SceneViewLayout;
struct SetupAllocContext;

/// The world's unit scale (1, the system task's +0x610 at its prepare): sizes in the world are multiplied by it
__attribute__((weak)) extern f32 s_UnitScale;

/// The system's settings (0x518 bytes, the system task's +0xd0; what the "Perf" item reads of it: GpuTimesItemOwner's)
/// The system settings' flags (+0x8)
enum class SystemSettingsFlag : u32 {
    Bit6 = 1u << 6,   // cleared at the system task's prepare (meaning unknown)
};
NN_UTIL_ENUM_FLAGS(SystemSettingsFlag)

struct SystemSettings {
    u8 reserved000[8];
    SystemSettingsFlag flags;           // +0x008
    u8 reserved00c[0x4d8 - 0xc];
    s32 lateLayerWorker;                // +0x4d8: the worker that takes the first layers last (the system task's)
    s32 firstLayersTaken;               // +0x4dc
    s32 secondLayersTaken;              // +0x4e0
    u8 reserved4e4[4];
    s32 firstLayerCount;                // +0x4e8
    u8 reserved4ec[4];
    LayerJob* const* ppFirstLayers;     // +0x4f0
    s32 secondLayerCount;               // +0x4f8
    u8 reserved4fc[4];
    LayerJob* const* ppSecondLayers;    // +0x500
    u8 reserved508[0x518 - 0x508];

    /// The frame's layers (two lists), recorded until both are empty: each thread takes the next one until none is left
    void RunLayerJobs();
    void RunFirstLayerJobs();
    void RunSecondLayerJobs();

    /// Constructed in place (gsys_system_settings_construct)
    GUEST_CALL(gsys_system_settings_construct) void Construct();
    /// Read from its parameters, on the heap
    GUEST_CALL(gsys_system_settings_init) void Initialize(sead::Heap* pHeap);
};
static_assert(NN_OFFSETOF(SystemSettings, flags) == 0x8);
static_assert(NN_OFFSETOF(SystemSettings, lateLayerWorker) == 0x4d8);
static_assert(NN_OFFSETOF(SystemSettings, firstLayerCount) == 0x4e8);
static_assert(NN_OFFSETOF(SystemSettings, ppFirstLayers) == 0x4f0);
static_assert(NN_OFFSETOF(SystemSettings, secondLayerCount) == 0x4f8);
static_assert(NN_OFFSETOF(SystemSettings, ppSecondLayers) == 0x500);
static_assert(sizeof(SystemSettings) == 0x518);

/// The display's configuration as the system task holds it (its +0x708; DisplaySettings' set-up reads it)
struct DisplayConfig {
    u8 reserved000[8];
    DisplaySize displaySizes[16];       // +0x008: the layer renderer's display sizes, by display
    DisplaySize virtualSizes[16];       // +0x088: and its virtual sizes
    u8 reserved108[0x368 - 0x108];
};
static_assert(NN_OFFSETOF(DisplayConfig, virtualSizes) == 0x88);

/// The system task's flags (+0x61c)
enum class SystemTaskFlag : u8 {
    SceneSystems = 1u << 0,     // the scene's singletons (the arenas, the layouts, the pipelines)
    ProfilerOption = 1u << 6,   // the layer profiler's set-up's option
};
NN_UTIL_ENUM_FLAGS(SystemTaskFlag)

/// The system task's host PC link's flags (+0x61d)
enum class SystemTaskHostPc : u8 {
    Enabled = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(SystemTaskHostPc)

/// gsys's system task: the set-up arguments of the systems it makes at boot
struct GUEST_CLASS(vt_gsys_system_task) SystemTask : sead::TaskBase {
    u8 reserved0b0[0xd0 - 0xb0];
    SystemSettings* pSettings;          // +0x0d0
    DisplaySettings* pDisplaySettings;  // +0x0d8
    u8 reserved0e0[0x590 - 0xe0];
    sead::Heap* pSetupHeap;             // +0x590: agl's (InitArg::pHeap)
    sead::Heap* pDebugHeap;             // +0x598
    u8 reserved5a0[8];
    u64 workHeapSize;                   // +0x5a8: InitArg's fields of the same names
    u64 frameHeapSize;                  // +0x5b0
    u64 textureMemorySizes[2];          // +0x5b8: [0] the render targets' pool (the host scales it with the output)
    u64 uniformRingSize;                // +0x5c8
    u32 uniformRingBlockCount;          // +0x5d0
    u8 reserved5d4[4];
    u64 dynamicBlockSize;               // +0x5d8
    u32 dynamicBlockCount;              // +0x5e0
    u32 queryPoolCounts[4];             // +0x5e4
    u32 textureCount;                   // +0x5f4
    u64 minPoolSize;                    // +0x5f8
    u8 reserved600[0x60c - 0x600];
    u32 arenaSize;                      // +0x60c: the arenas' memory (Flag_SceneSystems)
    f32 unitScale;                      // +0x610: s_UnitScale
    u8 reserved614[4];
    s8 controllerIndex;                 // +0x618: the layer renderer's controller (-1: none)
    s8 lateLayerWorker;                 // +0x619: the worker that takes the first layers last (SystemSettings')
    u8 reserved61a[2];
    SystemTaskFlag flags;               // +0x61c
    SystemTaskHostPc hostPc;            // +0x61d
    u8 reserved61e[2];
    u16 layerListCount;                 // +0x620: the layer renderer's lists
    u8 reserved622[6];
    u64 layerCommandSize;               // +0x628: its lists' buffer's command memory
    s64 layerControlSize;               // +0x630: and control memory
    agl::RenderManagerArg renderManager;   // +0x638
    DisplayConfig displayConfig;        // +0x708
    void* pArenaMemory;                 // +0xa70: the arenas' memory (0x40 aligned)
    u8 reservedA78[0xaa8 - 0xa78];
    u8 secondDisplayBuffer;             // +0xaa8: the layer renderer's second display's frame buffer (an object; its size
                                        // unknown)

    /// The graphics systems made (sead's TaskBase::prepare, the task's +0x50): agl's, the layers', the settings', the
    /// scene's
    GUEST_REPLACE(dta_pool_config_read) void Prepare();
};
static_assert(NN_OFFSETOF(SystemTask, primaryHeap) == 0xa4);
static_assert(NN_OFFSETOF(SystemTask, pSettings) == 0xd0);
static_assert(NN_OFFSETOF(SystemTask, pSetupHeap) == 0x590);
static_assert(NN_OFFSETOF(SystemTask, workHeapSize) == 0x5a8);
static_assert(NN_OFFSETOF(SystemTask, queryPoolCounts) == 0x5e4);
static_assert(NN_OFFSETOF(SystemTask, minPoolSize) == 0x5f8);
static_assert(NN_OFFSETOF(SystemTask, arenaSize) == 0x60c);
static_assert(NN_OFFSETOF(SystemTask, controllerIndex) == 0x618);
static_assert(NN_OFFSETOF(SystemTask, flags) == 0x61c);
static_assert(NN_OFFSETOF(SystemTask, layerListCount) == 0x620);
static_assert(NN_OFFSETOF(SystemTask, renderManager) == 0x638);
static_assert(NN_OFFSETOF(SystemTask, displayConfig) == 0x708);
static_assert(NN_OFFSETOF(SystemTask, pArenaMemory) == 0xa70);
static_assert(NN_OFFSETOF(SystemTask, secondDisplayBuffer) == 0xaa8);
/// The engine's (the task's singleton)
__attribute__((weak)) extern SystemTask* const s_pSystemTask;

/// A singleton of nothing but its table (its class unknown)
struct EmptySystem {
    const void* pVirtuals = nullptr;   // +0x00: the image's
};
__attribute__((weak)) extern EmptySystem* s_pEmptySystem;

/// The models' shaders' programs, by name (the name a guess)
struct ResourcePrograms {
    const void* pVirtuals = nullptr;   // +0x00: the image's
    void* pPrograms = nullptr;         // +0x08: 0x901d8 bytes, made from an archive (f_80c75b70)
    void* pSource = nullptr;           // +0x10: gfx_graphics_init's, passed to their making
};
static_assert(sizeof(ResourcePrograms) == 0x18);
__attribute__((weak)) extern ResourcePrograms* s_pResourcePrograms;

/// A model on its own in the first pipeline, for a tool (f_8007a490, each frame; nothing in the game gives it a resource)
struct PreviewModel {
    struct Item;

    const void* pVirtuals = nullptr;       // +0x000: the image's
    RenderPipeline* pPipeline = nullptr;   // +0x008
    u8 isOn = 0;                           // +0x010
    u8 reserved011[7] = {};
    const char* pChoiceNames[2] = {};      // +0x018
    u8 reserved028[0x810 - 0x28] = {};
    u32 reserved810 = 0;
    u8 reserved814[4] = {};
    void* reserved818 = nullptr;           // (no reader in the game)
    sead::OffsetList<Item> items{};        // +0x820 (f_81003be0)
    void* pNewResource = nullptr;          // +0x838: made a group of at the next frame
    ModelGroup* pGroup = nullptr;          // +0x840
};
static_assert(NN_OFFSETOF(PreviewModel, items) == 0x820);
static_assert(sizeof(PreviewModel) == 0x848);
__attribute__((weak)) extern PreviewModel* s_pPreviewModel;

namespace detail {

/// The picture settings' set-up arguments: the allocation context
struct PictureSettingsArg {
    const SetupAllocContext* pContext;   // +0x00
    u64 reserved08;
};

// What the prepare calls: the singletons' createInstance (each made once, on the heap) and their set-ups
/// The layer renderer (agl::lyr::s_pLayerRenderer)
GUEST_CALL(agl_layer_renderer_create) agl::lyr::LayerRenderer* CreateLayerRenderer(sead::Heap* pHeap);
/// The display settings constructed in place
void ConstructDisplaySettings(DisplaySettings* pSettings);
/// And set up from the display's configuration, with the framework's window
GUEST_CALL(display_size_setup) void InitializeDisplaySettings(DisplaySettings* pSettings, const DisplayConfig* pConfig,
                                                              sead::Framework* pFramework, sead::Heap* pHeap,
                                                              sead::Heap* pDebugHeap);
/// The GPU's timer (engine::pGpuTimes) and its timestamps on the heap
void CreateGpuTimes(sead::Heap* pHeap);
void InitializeGpuTimes(GpuTimes* pTimes, sead::Heap* pHeap);
/// s_pEmptySystem and s_pResourcePrograms (gsys_singleton_28_create, gsys_singleton_38_create)
void CreateEmptySystem(sead::Heap* pHeap);
void CreateResourcePrograms(sead::Heap* pHeap);
/// The arenas (s_pArenaSlots)
void CreateArenas(sead::Heap* pHeap);
/// The scene views' shared layout (s_pSceneViewLayout), empty
void CreateSceneViewLayout(sead::Heap* pHeap);
/// The picture settings (s_pPictureSettings)
void CreatePictureSettings(sead::Heap* pHeap);
void InitializePictureSettings(PictureSettings* pSettings, const PictureSettingsArg* pArg);
/// The render pipelines' manager (s_pPipelineManager)
GUEST_CALL(gsys_pipeline_manager_create) void CreatePipelineManager(sead::Heap* pHeap);
void InitializePipelineManager(RenderPipelineManager* pManager, const SetupAllocContext* pContext);
/// gsys's system programs (hr_pSystemPrograms)
GUEST_CALL(gsys_system_programs_create) void CreateSystemPrograms(sead::Heap* pHeap);
/// The layer system (agl::lyr::s_pLayerSystem)
void CreateLayerSystem(sead::Heap* pHeap);
/// s_pPreviewModel (gsys_switch_set_create)
void CreatePreviewModel(sead::Heap* pHeap);
/// The layer profiler (agl::lyr::s_pLayerProfiler) and its set-up ("GSys(%d)")
void CreateLayerProfiler(sead::Heap* pHeap);
void InitializeLayerProfiler(agl::lyr::LayerProfiler* pProfiler, sead::Heap* pHeap, sead::Heap* pDebugHeap, bool perCore);

}  // namespace detail

}  // namespace gsys
