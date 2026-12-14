#pragma once
// gsys's system task (a sead task): its prepare makes the graphics systems at boot, agl's first (dta_create), then the
// layers, the settings and the scene's singletons

#include "agl/agl_GraphicsSettings.h"
#include "engine/engine_Boundary.h"
#include "gsys/gsys_DisplaySettings.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Framework.h"


namespace agl::lyr {
struct LayerProfiler;
struct LayerRenderer;
}  // namespace agl::lyr

namespace gsys {

struct GpuTimes;
struct LayerJob;
struct PictureSettings;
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
GUEST_CALL(gsys_display_settings_construct) void ConstructDisplaySettings(DisplaySettings* pSettings);
/// And set up from the display's configuration, with the framework's window
GUEST_CALL(display_size_setup) void InitializeDisplaySettings(DisplaySettings* pSettings, const DisplayConfig* pConfig,
                                                              sead::Framework* pFramework, sead::Heap* pHeap,
                                                              sead::Heap* pDebugHeap);
/// The GPU's timer (engine::pGpuTimes) and its timestamps on the heap
GUEST_CALL(gsys_gpu_times_create) void CreateGpuTimes(sead::Heap* pHeap);
GUEST_CALL(gsys_gpu_times_init) void InitializeGpuTimes(GpuTimes* pTimes, sead::Heap* pHeap);
/// Two singletons of nothing but their table and their disposer (0x28 and 0x38 bytes; their classes unknown)
GUEST_CALL(gsys_singleton_28_create) void CreateSingleton28(sead::Heap* pHeap);
GUEST_CALL(gsys_singleton_38_create) void CreateSingleton38(sead::Heap* pHeap);
/// The arenas (s_pArenaSlots)
GUEST_CALL(gsys_arenas_create) void CreateArenas(sead::Heap* pHeap);
/// The scene views' shared layout (s_pSceneViewLayout) and its blocks' layouts
GUEST_CALL(gsys_scene_view_layout_create) void CreateSceneViewLayout(sead::Heap* pHeap);
GUEST_CALL(ubo_view_block_templates_init) void InitializeSceneViewLayout(SceneViewLayout* pLayout,
                                                                        const SetupAllocContext* pContext);
/// The picture settings (s_pPictureSettings)
GUEST_CALL(gsys_picture_settings_create) void CreatePictureSettings(sead::Heap* pHeap);
GUEST_CALL(gsys_picture_settings_init) void InitializePictureSettings(PictureSettings* pSettings,
                                                                    const PictureSettingsArg* pArg);
/// The render pipelines' manager (s_pPipelineManager)
GUEST_CALL(gsys_pipeline_manager_create) void CreatePipelineManager(sead::Heap* pHeap);
GUEST_CALL(gsys_pipeline_manager_init) void InitializePipelineManager(RenderPipelineManager* pManager,
                                                                     const SetupAllocContext* pContext);
/// gsys's system programs (hr_pSystemPrograms)
GUEST_CALL(gsys_system_programs_create) void CreateSystemPrograms(sead::Heap* pHeap);
/// The layer system (agl::lyr::s_pLayerSystem)
GUEST_CALL(agl_layer_system_create) void CreateLayerSystem(sead::Heap* pHeap);
/// A set of on / off switches ("0:off", "1:on"; 0x868 bytes)
GUEST_CALL(gsys_switch_set_create) void CreateSwitchSet(sead::Heap* pHeap);
/// The layer profiler (agl::lyr::s_pLayerProfiler) and its set-up ("GSys(%d)")
GUEST_CALL(agl_layer_profiler_create) void CreateLayerProfiler(sead::Heap* pHeap);
GUEST_CALL(agl_layer_profiler_init) void InitializeLayerProfiler(agl::lyr::LayerProfiler* pProfiler, sead::Heap* pHeap,
                                                                 sead::Heap* pDebugHeap, bool option);

}  // namespace detail

}  // namespace gsys
