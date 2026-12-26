#pragma once
// gsys's system task (a sead task): its prepare makes the graphics systems at boot, agl's first
// (agl::InitializeSystems), then the layers, the settings and the scene's singletons

#include "agl/agl_GraphicsSettings.h"
#include "engine/engine_Boundary.h"
#include "gsys/gsys_DisplaySettings.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Framework.h"
#include "sead/sead_JobQueue.h"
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
extern f32 s_UnitScale;
/// The frame's time in 60 Hz frames (RmRoot::Step)
extern f32 s_FrameTime60;

/// The system's settings (0x518 bytes, the system task's +0xd0; what the "Perf" item reads of it: GpuTimesItemOwner's)
/// The system settings' flags (+0x8)
enum class SystemSettingsFlag : u32 {
    TellsPhases = 1u << 0 | 1u << 1,   // the phases run on pWorkers and tell pPhaseListener (f_836d2380), with both there
    ListsOwnJobs = 1u << 2,            // the layers' own jobs are listed beside the GPU calc's (layer_jobs_build), with
    ListsJobs = 1u << 3,               // this, set by module_system_prepare
    Bit6 = 1u << 6,                    // cleared at the system task's prepare; f_80672260 reads it (meaning unknown)
};
NN_UTIL_ENUM_FLAGS(SystemSettingsFlag)

/// A part of the frame's work (job_scheduler_virtual does the parts whose bits are set: FramePart)
struct FrameJob {
    const void* pVirtuals;              // +0x00: the image's
    const char* pName;                  // +0x08
    u32 parts;                          // +0x10
    u8 reserved14[4];
};
static_assert(sizeof(FrameJob) == 0x18);

struct SystemSettings {
    static constexpr s32 PhaseCount = 8;
    static constexpr s32 ThreadCount = 6;

    /// Where a job is run from
    struct JobSlot {
        FrameJob* pJob;                 // +0x00
        s32 thread;                     // +0x08: -1: any (nothing in the game reads it)
        u8 isRecording;                 // +0x0c: the recording phase's (nothing in the game reads it)
        u8 reserved0d[3];
    };
    static_assert(sizeof(JobSlot) == 0x10);

    const void* pVirtuals;              // +0x000: the image's
    SystemSettingsFlag flags;           // +0x008
    u8 reserved00c[4];
    void* pWorkers;                     // +0x010: null: each thread runs its jobs itself (f_836d2130)
    void* pPhaseListener;               // +0x018: or null
    JobSlot threadJobs[PhaseCount][ThreadCount];   // +0x020: a phase's, one a thread
    JobSlot endJobs[PhaseCount][2];     // +0x320: a phase's first and last, on one thread
    sead::JobQueue queue;               // +0x420: the phase's jobs, for pWorkers
    void* pPhaseWorkers;                // +0x4c8: this phase's pWorkers
    u8 isAdvancing;                     // +0x4d0: whether the task's +0xa4c is 0 (gsys_system_task_precalc; the name a
                                        // guess): the binary check model's group is walked only then
    u8 reserved4d1[7];
    s32 lateLayerWorker;                // +0x4d8: the worker that takes the first layers last (the system task's)
    s32 firstLayersTaken;               // +0x4dc
    s32 secondLayersTaken;              // +0x4e0
    u8 reserved4e4[4];
    s32 firstLayerCount;                // +0x4e8
    s32 firstLayerCapacity;
    LayerJob** ppFirstLayers;           // +0x4f0
    s32 secondLayerCount;               // +0x4f8
    s32 secondLayerCapacity;
    LayerJob** ppSecondLayers;          // +0x500
    s32 thirdLayerCount;                // +0x508
    s32 thirdLayerCapacity;
    LayerJob** ppThirdLayers;           // +0x510

    /// The frame's layers (two lists), recorded until both are empty: each thread takes the next one until none is left
    void RunLayerJobs();
    void RunFirstLayerJobs();
    void RunSecondLayerJobs();

    /// Made in its memory: no jobs yet
    void Construct();
    /// The frame's jobs and their queue on the heap, the layers' lists (by the layer renderer's slots) on the thread's
    void Initialize(sead::Heap* pHeap);
};
static_assert(NN_OFFSETOF(SystemSettings, flags) == 0x8);
static_assert(NN_OFFSETOF(SystemSettings, endJobs) == 0x320);
static_assert(NN_OFFSETOF(SystemSettings, queue) == 0x420);
static_assert(NN_OFFSETOF(SystemSettings, isAdvancing) == 0x4d0);
static_assert(NN_OFFSETOF(SystemSettings, lateLayerWorker) == 0x4d8);
static_assert(NN_OFFSETOF(SystemSettings, firstLayerCount) == 0x4e8);
static_assert(NN_OFFSETOF(SystemSettings, ppFirstLayers) == 0x4f0);
static_assert(NN_OFFSETOF(SystemSettings, secondLayerCount) == 0x4f8);
static_assert(NN_OFFSETOF(SystemSettings, ppSecondLayers) == 0x500);
static_assert(sizeof(SystemSettings) == 0x518);

/// The display's configuration as the system task holds it (its +0x708; DisplaySettings' set-up reads it)
struct DisplayConfig {
    static constexpr s32 DisplayCount = 8;
    static constexpr s32 ProfileCount = 2;   // DisplaySettings::profiles

    /// A profile's DisplaySettings::Profile values of the same names
    struct Values {
        u16 valueMax;
        u8 outputFlags;                 // its first output's flags, but for the scRGB bit
        u8 reserved3;
        f32 valueScale;
    };

    u8 reserved000[8];
    DisplaySize displaySizes[ProfileCount][DisplayCount];   // +0x008: each profile's first output's; the first
                                                            // profile's: the layer renderer's display sizes, too
    DisplaySize virtualSizes[DisplayCount];                 // +0x088: the layer renderer's virtual sizes
    DisplaySettings::Scale scales[ProfileCount][3];         // +0x0c8: by the mode
    DisplaySize outputSizes[3][ProfileCount][DisplayCount]; // +0x0f8: the outputs 1 to 3
    Values values[ProfileCount];                            // +0x278
    u8 isTenBit;                                            // +0x288: DisplaySettingsState's bits
    u8 isFloat;                                             // +0x289
    u8 option28a;                                           // +0x28a: DisplaySettingsState::Unread5
    u8 isExactSize;                                         // +0x28b
    u8 cropsToLast;                                         // +0x28c
    u8 reserved28d[3];
    DisplaySize lastSizes[ProfileCount][DisplayCount];      // +0x290: the output 4's
};
static_assert(NN_OFFSETOF(DisplayConfig, virtualSizes) == 0x88);
static_assert(NN_OFFSETOF(DisplayConfig, scales) == 0xc8);
static_assert(NN_OFFSETOF(DisplayConfig, outputSizes) == 0xf8);
static_assert(NN_OFFSETOF(DisplayConfig, values) == 0x278);
static_assert(NN_OFFSETOF(DisplayConfig, cropsToLast) == 0x28c);
static_assert(NN_OFFSETOF(DisplayConfig, lastSizes) == 0x290);
static_assert(sizeof(DisplayConfig) == 0x310);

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

/// Which holds the game's module found this frame (engine::HoldGroup)
enum class SystemTaskHold : u32 {
    None = 0,
    C = 1,
    AOrB = 2,
};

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
    u8 reserveda18[0xa48 - 0xa18];
    SystemTaskHold heldBy;              // +0xa48: as the game's module says each frame
    u8 reserveda4c[0xa68 - 0xa4c];
    f32 step;                           // +0xa68: the frame's, for the scene's clocks (RmRoot::Step)
    u8 reserveda6c[4];
    void* pArenaMemory;                 // +0xa70: the arenas' memory (0x40 aligned)
    u8 reservedA78[0xaa8 - 0xa78];
    u8 secondDisplayBuffer;             // +0xaa8: the layer renderer's second display's frame buffer (an object; its size
                                        // unknown)

    /// The graphics systems made (sead's TaskBase::prepare, the task's +0x50): agl's, the layers', the settings', the
    /// scene's
    GUEST_REPLACE() void Prepare();
};
static_assert(NN_OFFSETOF(SystemTask, primaryHeap) == 0xa4);
static_assert(NN_OFFSETOF(SystemTask, heldBy) == 0xa48);
static_assert(NN_OFFSETOF(SystemTask, step) == 0xa68);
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
extern SystemTask* const s_pSystemTask;

/// The singleton g_84ea2830, named by its address: nothing but its table, and only its destructors load the instance,
/// so nothing in the game says what it is
struct Singleton84ea2830 {
    const void* pVirtuals = nullptr;   // +0x00: the image's
};
extern Singleton84ea2830* s_pSingleton84ea2830;

/// The programs of gsys_minimum.bfsha, which f_80c75be0 loads for +0x08 from the archive gfx_graphics_init sets; a model
/// resource's own shader archive falls back on them (model_resource_ctor). The class's name is a guess from the file's
struct MinimumPrograms {
    const void* pVirtuals = nullptr;   // +0x00: the image's
    void* pPrograms = nullptr;         // +0x08: 0x901d8 bytes (f_80c75b70)
    void* pArchive = nullptr;          // +0x10: gfx_graphics_init's
};
static_assert(sizeof(MinimumPrograms) == 0x18);
extern MinimumPrograms* s_pMinimumPrograms;

/// A model on its own in the first pipeline: f_8007a490 makes the group of a new resource each frame there is one, with
/// the name "バイナリチェックモデル" (binary check model), which this class's name is from. Nothing in the game gives it a
/// resource
struct BinaryCheckModel {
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
static_assert(NN_OFFSETOF(BinaryCheckModel, items) == 0x820);
static_assert(sizeof(BinaryCheckModel) == 0x848);
extern BinaryCheckModel* s_pBinaryCheckModel;

namespace detail {

/// The picture settings' set-up arguments: the allocation context
struct PictureSettingsArg {
    const SetupAllocContext* pContext;   // +0x00
    u64 reserved08;
};

// What the prepare calls: the singletons' createInstance (each made once, on the heap) and their set-ups
/// The GPU's timer (engine::pGpuTimes) and its timestamps on the heap
void CreateGpuTimes(sead::Heap* pHeap);
void InitializeGpuTimes(GpuTimes* pTimes, sead::Heap* pHeap);
/// s_pSingleton84ea2830 and s_pMinimumPrograms (gsys_singleton_28_create, gsys_singleton_38_create)
void CreateSingleton84ea2830(sead::Heap* pHeap);
void CreateMinimumPrograms(sead::Heap* pHeap);
/// The arenas (s_pArenaSlots)
void CreateArenas(sead::Heap* pHeap);
/// The scene views' shared layout (s_pSceneViewLayout), empty
void CreateSceneViewLayout(sead::Heap* pHeap);
/// The picture settings (s_pPictureSettings)
void CreatePictureSettings(sead::Heap* pHeap);
void InitializePictureSettings(PictureSettings* pSettings, const PictureSettingsArg* pArg);
/// The render pipelines' manager (s_pPipelineManager)
void CreatePipelineManager(sead::Heap* pHeap);
void InitializePipelineManager(RenderPipelineManager* pManager, const SetupAllocContext* pContext);
/// gsys's system programs (s_pSystemPrograms)
void CreateSystemPrograms(sead::Heap* pHeap);
/// The layer system (agl::lyr::s_pLayerSystem)
void CreateLayerSystem(sead::Heap* pHeap);
/// s_pBinaryCheckModel (gsys_switch_set_create)
void CreateBinaryCheckModel(sead::Heap* pHeap);
/// The layer profiler (agl::lyr::s_pLayerProfiler) and its set-up ("GSys(%d)")
void CreateLayerProfiler(sead::Heap* pHeap);
void InitializeLayerProfiler(agl::lyr::LayerProfiler* pProfiler, sead::Heap* pHeap, sead::Heap* pDebugHeap, bool perCore);

}  // namespace detail

}  // namespace gsys
