#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_LayerList.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureFormat.h"
#include "agl/agl_TextureSampling.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_Camera.h"
#include "sead/sead_JobQueue.h"
#include "sead/sead_Projection.h"
#include "sead/sead_MemberFunction.h"
#include "sead/sead_PtrArray.h"

// The layers a display draws, each in steps recorded by worker threads. A gsys 3D layer is one of them, and what the
// views are drawn from (their camera, projection, viewport and order)

namespace gsys {
class RenderPipeline;
struct LayerJob;
}

namespace sead {
class Heap;
}

namespace agl {

class RenderBuffer;
struct TextureSamplerData;
struct Viewport;

namespace lyr {

struct Layer;

/// A camera and projection used instead of the layer's own
/// A camera and projection that take the place of a layer's own (LayerFlag::AttachmentOn)
struct LayerAttachment {
    u8 reserved000[0x8] = {};
    u8 camera[0x8] = {};                      // +0x008: its sead::Camera starts here (GetCamera; view is its matrix)
    nn::util::MatrixRowMajor4x3f view = {};   // +0x010
    u8 reserved040[0x148 - 0x40] = {};
    f32 nearZ = 0.0f;                         // +0x148: of the camera the layer follows
    u8 reserved14c[0x160 - 0x14c] = {};
    sead::ProjectionRoot* pProjection = nullptr;  // +0x160

    const sead::Camera& GetCamera() const { return reinterpret_cast<const sead::Camera&>(camera); }
};
static_assert(sizeof(LayerAttachment) == 0x168);
static_assert(NN_OFFSETOF(LayerAttachment, view) == 0x10);
static_assert(NN_OFFSETOF(LayerAttachment, pProjection) == 0x160);

/// What a layer's functions are given while it is drawn
struct LayerStep {
    static constexpr s32 Step_None = -1;   // outside the steps

    s32 step = Step_None;                    // +0x00
    s32 part = 0;                            // +0x04: 0: the whole step
    u8 displayIndex = 0;                     // +0x08
    u8 reserved09[7] = {};
    void* pDisplayTarget = nullptr;          // +0x10
    RenderBuffer* pTarget = nullptr;         // +0x18: the display's render buffer
    RenderBuffer* pOwnTarget = nullptr;      // +0x20: drawn into instead (null: none)
    Layer* pLayer = nullptr;                 // +0x28
    s32 priority = 0;                        // +0x30
    u8 reserved34[4] = {};
    const void* pCamera = nullptr;           // +0x38
    const void* pProjection = nullptr;       // +0x40
    Viewport* pViewport = nullptr;           // +0x48
    bool flag50 = false;                     // +0x50: the layer's LayerState::Unk15 without Unk2
    u8 reserved51[7] = {};
    DrawHolder* pHolder = nullptr;           // +0x58

    RenderBuffer* GetTarget() const { return pOwnTarget != nullptr ? pOwnTarget : pTarget; }
};
static_assert(NN_OFFSETOF(LayerStep, displayIndex) == 0x8);
static_assert(NN_OFFSETOF(LayerStep, pTarget) == 0x18);
static_assert(NN_OFFSETOF(LayerStep, pLayer) == 0x28);
static_assert(NN_OFFSETOF(LayerStep, pCamera) == 0x38);
static_assert(NN_OFFSETOF(LayerStep, pViewport) == 0x48);
static_assert(NN_OFFSETOF(LayerStep, pHolder) == 0x58);

/// A layer item's call: an object's method bound to it (a sead delegate)
struct GUEST_CLASS(vt_layer_item_delegate) LayerItemCall {
    /// The call with the step (+0x0): the delegate's own, InvokeMethod, calls the method
    GUEST_VIRTUAL_DEFAULT(0x0, InvokeMethod) void Invoke(LayerStep& step);
    /// The method called on its object (the 3D layer's draw method is translated)
    GUEST_REPLACE() void InvokeMethod(LayerStep& step);
    /// The "Perf" item's delegate (its class's +0x0): the same call, gsys::DrawGpuTimesItem in place of the method it holds
    GUEST_REPLACE() void InvokeGpuTimesItem(LayerStep& step);
    /// A method of an object: the game's code the delegate holds
    GUEST_CODE(gsys::DrawLayer3D) static void CallMethod(engine::GuestCode code, void* pObject, LayerStep& step);

    const void* pVirtuals = nullptr;   // +0x00
    u8* pObject = nullptr;             // +0x08
    sead::MemberFunction method;       // +0x10: the object's method
};
static_assert(sizeof(LayerItemCall) == 0x20);

/// LayerItem::flags
enum class LayerItemFlag : u8 {
    None = 0,
    On = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(LayerItemFlag)

/// Something that draws in a layer's step: an object's method (a sead::IDisposer first, 0x58 bytes)
struct LayerItem {
    const void* pVirtuals = nullptr;     // +0x00: the item's class's (engine::pLayerItemVtable)
    sead::Heap* pDisposerHeap = nullptr; // +0x08: the heap that holds it (sead::IDisposer's)
    void* pDisposerLinks[2] = {};        // +0x10: its links in that heap's disposers
    const char* pName = nullptr;         // +0x20
    s64 count = 0;                       // +0x28: 1 (meaning of the number unknown)
    LayerItemFlag flags = LayerItemFlag::None;                        // +0x30: Flag_*
    u8 reserved31[7] = {};
    LayerItemCall call;                  // +0x38

    /// The method called with the step
    void Draw(LayerStep& step) { call.Invoke(step); }
};
static_assert(NN_OFFSETOF(LayerItem, pName) == 0x20);
static_assert(NN_OFFSETOF(LayerItem, flags) == 0x30);
static_assert(NN_OFFSETOF(LayerItem, call) == 0x38);
static_assert(sizeof(LayerItem) == 0x58);

/// LayerStepItems::flags
enum class LayerStepItemsFlag : u8 {
    None = 0,
    On = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(LayerStepItemsFlag)

/// A step of a layer
struct LayerStepItems {
    u8 reserved000[8] = {};
    s32 count = 0;                  // +0x008
    u8 reserved00c[4] = {};
    LayerItem** ppItems = nullptr;  // +0x010
    u8 reserved018[0x818 - 0x18] = {};
    LayerStepItemsFlag flags = LayerStepItemsFlag::None;                   // +0x818: Flag_*
    u8 reserved819[7] = {};
};
static_assert(NN_OFFSETOF(LayerStepItems, flags) == 0x818);
static_assert(sizeof(LayerStepItems) == 0x820);

/// Who the profiler tells of its sections: the profiler itself (LayerProfilerFlag::Own), or the one it holds
struct GUEST_CLASS(vt_layer_profiler_listener) LayerProfilerListener {
    /// A worker's section began: its name (a string object's) and its colour
    GUEST_VIRTUAL(0x0) void BeginWorkerSection(s32 worker, const char* const* ppName, const f32* pColor);
    /// A worker's section ended (+0x8: the layer's step, worker: the thread's worker index)
    GUEST_VIRTUAL(0x8) void EndWorkerSection(s32 worker);
    /// A section began: its name and its colour (+0x10: the main screen's draw)
    GUEST_VIRTUAL(0x10) void BeginSection(const char* const* ppName, const f32* pColor);
    /// A section ended (+0x18: the main screen's draw)
    GUEST_VIRTUAL(0x18) void EndSection();
};

/// LayerProfiler::flags
enum class LayerProfilerFlag : u8 {
    None = 0,
    Focus = 1u << 0,   // LayerProfiler::pFocus is shown
    On = 1u << 1,
    Own = 1u << 3,
};
NN_UTIL_ENUM_FLAGS(LayerProfilerFlag)

/// What shows how long the layers take
struct LayerProfiler {
    static constexpr u32 State_Stopped = 1;
    static constexpr s32 LogCount = 8;
    static constexpr u32 SectionLimit = 0x4000;

    /// A thread's sections in the order they end, by name (nothing in the game writes one)
    struct Log {
        const char* pName;
        u8 reserved08[0x1400];
    };
    struct LongLog {
        const char* pName;
        u8 reserved08[0x140000];   // (its name's text after it)
    };
    static_assert(sizeof(Log) == 0x1408);
    static_assert(sizeof(LongLog) == 0x140008);

    const void* pVirtuals = nullptr;     // +0x00: the image's
    Log* pLogs[LogCount] = {};           // +0x08: (only made)
    sead::Buffer<const char*> sections;      // +0x48: the frame's sections' names, with a debug heap
    sead::Buffer<const char*> lastSections;  // +0x58: the last frame's
    u32 sectionCount = 0;                // +0x68
    u32 lastSectionCount = 0;            // +0x6c
    const char* pFocus = nullptr;        // +0x70: the section picked out, the others drawn faded (null: none)
    u8 shades[8] = {};                   // +0x78: each core's colour row, turned at each section's begin
    u32 state = 0;                       // +0x80
    u8 reserved84[4] = {};
    LayerProfilerListener* pListener = nullptr;   // +0x88
    LayerProfilerFlag flags = LayerProfilerFlag::None;                        // +0x90: Flag_*

    /// A section of the thread's core: named in the frame's sections, its listener told with the colour's shade, the two
    /// shades in turn
    GUEST_REPLACE() void Begin(const char* const* ppName, u32 color);

    /// Who is told: the profiler itself (LayerProfilerFlag::Own), else its listener
    LayerProfilerListener* GetListener() {
        return NN_UTIL_HAS_ANY(flags, LayerProfilerFlag::Own) ? reinterpret_cast<LayerProfilerListener*>(this) : pListener;
    }
};
static_assert(NN_OFFSETOF(LayerProfiler, pFocus) == 0x70);
static_assert(NN_OFFSETOF(LayerProfiler, shades) == 0x78);
static_assert(NN_OFFSETOF(LayerProfiler, state) == 0x80);
static_assert(NN_OFFSETOF(LayerProfiler, flags) == 0x90);
/// The engine's (gsys's system task sets it up)
extern LayerProfiler* s_pLayerProfiler;
/// The sections' colours, two shades each
extern const f32 s_ProfilerColors[][2][4];

/// A display's flags (LayerDisplay::flags)
enum class LayerDisplayFlag : u32 {
    None = 0,
    DebugDraw = 1u << 2 | 1u << 4,       // (both bits)
    ProfiledSteps = 1u << 5,             // the steps the profiler shows are not left out
    Resized = 1u << 6,                   // screenSize changed
    VirtualResized = 1u << 7,            // virtualSize changed
    OwnWindowBlit = 1u << 10,            // the picture goes to the window through windowBlit
    ListPerStep = 1u << 11,
    ListPerStepOrProfiled = ListPerStep | ProfiledSteps,
    FinishEachList = 1u << 12,
    FinishLists = 1u << 13,
    SubmitsLists = 1u << 15,             // its lists are submitted (CommandListFlag::Submitted), not called
    CallTogether = 1u << 16,
    SplitLists = 1u << 17,
    SubmitBefore = 1u << 18,             // with SubmitsLists
    SubmitAlways = 1u << 19,
    SplitAtLateList = 1u << 21,
};
NN_UTIL_ENUM_FLAGS(LayerDisplayFlag)

/// What a display clears of its target before the layers (LayerDisplay::clearFlags)
enum class LayerDisplayClear : u32 {
    None = 0,
    Color = 1u << 0,
    Depth = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(LayerDisplayClear)

/// A display's layer drawing, as the recording uses it
struct LayerDisplay {
    static constexpr s32 SortKey_Begin = 0;         // before every layer's lists
    static constexpr s32 SortKey_End = 0x201ff;     // after them

    const void* pVirtuals = nullptr;     // +0x000: the image's
    u8 index = 0;                        // +0x008
    u8 reserved009[7] = {};
    void* pTarget = nullptr;             // +0x010
    RenderBuffer renderBuffer;           // +0x018
    DynamicTexture* pColorMemory = nullptr;   // +0x080: whose memory the own textures lie in, unless another display's
    DynamicTexture* pDepthMemory = nullptr;   // +0x088
    TextureData ownColorTexture;         // +0x090
    TextureData ownDepthTexture;         // +0x150
    RenderTargetDepth ownColorTarget;    // +0x210: (a color target of this size)
    RenderTargetDepth ownDepthTarget;    // +0x318
    RenderTargetDepth blitSource;        // +0x420: windowBlit's source (a color target)
    u8 windowBlit[0x70] = {};            // +0x528: an agl::WindowBlit
    void* pReserved598 = nullptr;
    const TextureData* pBlitMemory = nullptr;   // +0x5a0: what blitTarget draws to
    TextureData blitTexture;             // +0x5a8
    RenderTargetDepth blitTarget;        // +0x668: (a color target)
    f32 screenSize[2] = {};              // +0x770: the size of pTargetBuffer's area (SetSize)
    s32 size[2] = {};                    // +0x778
    s32 virtualSize[2] = {};             // +0x780: (SetSize)
    u64 reserved788 = 0;
    f32 virtualScale[2] = {};            // +0x790: the last change of the virtual size, new / old
    ListRecorder* pRecorder = nullptr;   // +0x798
    sead::FrameBuffer* pTargetBuffer = nullptr;   // +0x7a0: the frame buffer it draws to (the window's for display 0)
    Viewport viewport;                   // +0x7a8: an agl::Viewport
    LayerDisplayFlag flags = LayerDisplayFlag::None;   // +0x7d0
    u8 reserved7d4[4] = {};
    sead::PtrArray<Layer> layers{};      // +0x7d8: the frame's (layer_display_update)
    sead::Buffer<gsys::LayerJob> endJobs{};   // +0x7e8: one: its lists before and after the layers
    LayerDisplayClear clearFlags = LayerDisplayClear::None;   // +0x7f8
    f32 clearColor[4] = {};              // +0x7fc
    f32 clearDepth = 0.0f;               // +0x80c
    u32 clearStencil = 0;                // +0x810
    u8 isBlitFlipped = 0;                // +0x814: the window blit's
    u8 reserved815[3] = {};
    void* pReserved818[2] = {};
    s32 sortedCount = 0;                 // +0x828
    s32 sortedCapacity = 0;              // +0x82c
    LayerList** ppSorted = nullptr;      // +0x830: the lists of the layers with LayerState::Sorted

    u32 calledLimit = 0;                 // +0x838: an index at or past it takes list 0
    u8 reserved83c[4] = {};
    LayerList* pCalled = nullptr;        // +0x840: the lists called, copies of the sorted ones
    s32 calledCount = 0;                 // +0x848
    s32 calledCapacity = 0;              // +0x84c
    LayerList** ppCalled = nullptr;      // +0x850
    LayerItem* pBeginItem = nullptr;     // +0x858: drawn before the layers
    LayerItem* pEndItem = nullptr;       // +0x860: drawn after them

    /// Made in its memory: no buffer, no lists
    void Construct();
    /// Its lists for the layers (jobCount for each) on the heap; it draws to the buffer
    void Initialize(s32 newIndex, const s32 (&newSize)[2], const s32 (&newVirtualSize)[2], sead::FrameBuffer* pBuffer, s32 layerCount,
                    s32 jobCount, sead::Heap* pHeap);
    /// The area and the virtual size of its buffer, the viewport and the render buffer after them
    GUEST_REPLACE() void SetSize(const f32 (&newSize)[2], const s32 (&newVirtualSize)[2]);
    static constexpr s32 NoTarget = -1;
    /// Its own color and depth targets (NoTarget: none) of its screen's size, in memory of the frame's allocator or in the
    /// other display's
    GUEST_REPLACE() void SetUpTargets(s32 samples, const LayerDisplay* pShared, TextureFormat colorFormat, s32 colorIndex,
                                      TextureFormat depthFormat, s32 depthIndex, bool hasZcullMemory);

    /// The lists before and after the layers: the display's own items, and its target cleared (a layer job of the kind Display)
    void RecordBeginEnd();

    /// The frame's lists in their order into the main thread's list (layer_lists_call_caller). sorts: they were recorded
    /// since, else last time's are called again
    void CallLists(DrawHolder& holder, bool sorts);

    /// After its lists: the window's blit takes the picture of its render buffer, with a colour target
    GUEST_REPLACE() void EndLists();

    /// A list that holds commands belongs to the layer; a sorted layer's is added to the display's
    void AddList(LayerList& list, Layer& layer);

private:
    LayerStep MakeItemStep(DrawHolder& holder, s32 step);
    void DrawItem(LayerItem* pItem, LayerStep& step);
    /// The display's target cleared, and what was in the display's begin item
    void DrawBegin(DrawHolder& holder);
    void EndList(DrawHolder& holder, s32 index);
    void AddSorted(LayerList& list);
    void CopySorted();
    void CallEachList(DrawHolder& holder, s32 split);
    void CallTogether(DrawHolder& holder, s32 split);
};
static_assert(NN_OFFSETOF(LayerDisplay, ownColorTexture) == 0x90);
static_assert(NN_OFFSETOF(LayerDisplay, ownColorTarget) == 0x210);
static_assert(NN_OFFSETOF(LayerDisplay, blitSource) == 0x420);
static_assert(NN_OFFSETOF(LayerDisplay, blitTexture) == 0x5a8);
static_assert(NN_OFFSETOF(LayerDisplay, screenSize) == 0x770);
static_assert(NN_OFFSETOF(LayerDisplay, viewport) == 0x7a8);
static_assert(NN_OFFSETOF(LayerDisplay, layers) == 0x7d8);
static_assert(NN_OFFSETOF(LayerDisplay, endJobs) == 0x7e8);
static_assert(sizeof(LayerDisplay) == 0x868);
static_assert(NN_OFFSETOF(LayerDisplay, clearFlags) == 0x7f8);
static_assert(NN_OFFSETOF(LayerDisplay, clearStencil) == 0x810);
static_assert(NN_OFFSETOF(LayerDisplay, pCalled) == 0x840);
static_assert(NN_OFFSETOF(LayerDisplay, ppCalled) == 0x850);
static_assert(NN_OFFSETOF(LayerDisplay, pBeginItem) == 0x858);

/// Begins a draw's target the first time it is asked for (agl::lyr::TargetBegin::Begin)
struct TargetBegin {
    u64 reserved00 = 0;
    DrawHolder* pHolder = nullptr;   // +0x08
    RenderBuffer* pBuffer = nullptr; // +0x10
    u8 isBegun = 0;                  // +0x18

    GUEST_REPLACE() void Begin();
};
static_assert(NN_OFFSETOF(TargetBegin, isBegun) == 0x18);

/// A layer renderer's flags (LayerRenderer::flags)
enum class LayerRendererFlag : u32 {
    None = 0,
    Draw = 1u << 1,       // the cameras' layers are drawn (the color copy's views)
    Bit4 = 1u << 4,       // set with a new colorFormat (what it asks of the displays' update unknown)
    Bit5 = 1u << 5,       // set: Bit4 in its place, at the system task's prepare (meaning unknown)
    Restart = 1u << 6,
    Unk7 = 1u << 7,   // cleared after the displays are drawn (no other use known)
    SortLists = 1u << 8,
    Bit15 = 1u << 15,     // unless the set-up's options have bit 1 (no reader found)
};
NN_UTIL_ENUM_FLAGS(LayerRendererFlag)

/// Calls the displays' lists in the draw phase (its first part)
struct LayerRenderer {
    /// Its set-up arguments (the system task's prepare makes them on its stack, 0xf8 bytes)
    struct InitArg {
        static constexpr s32 MaxDisplays = 8;
        struct Size {
            s32 width = 1280;
            s32 height = 720;
        };

        const void* pVirtuals = nullptr;          // +0x00: the arguments' class's (engine::pLayerRendererArgVtable)
        Size displaySizes[MaxDisplays];           // +0x08
        Size virtualSizes[MaxDisplays];           // +0x48
        s32 displayCount = 1;                     // +0x88
        s32 layerCount = 0x20;                    // +0x8c: the layers' slots
        s32 jobCount = 0x20;                      // +0x90: kept in a byte (+0x1da)
        u8 reserved94[4] = {};
        u64 commandSize = 0;                      // +0x98: the lists' buffer's command memory (0: none)
        s64 controlSize = 0;                      // +0xa0: and its control memory
        s32 listCount = 0x100;                    // +0xa8
        u32 copyCount = 2;                        // +0xac: 0: no lists' buffer
        u32 options = 0;                          // +0xb0: bit 1 clears the renderer's flag bit 15
        s32 renderer08 = 0;                       // +0xb4: to the renderer's +0x8
        sead::FrameBuffer* pDisplayBuffers[MaxDisplays] = {};  // +0xb8: each display's frame buffer

        /// A display's sizes (sead's SafeArray: past the end, the first)
        Size& DisplaySize(s32 index) { return displaySizes[static_cast<u32>(index) < MaxDisplays ? index : 0]; }
        Size& VirtualSize(s32 index) { return virtualSizes[static_cast<u32>(index) < MaxDisplays ? index : 0]; }
    };

    const void* pVirtuals = nullptr;     // +0x000: the image's
    s32 option8 = 0;                     // +0x008: the argument's renderer08
    u8 reserved00c[4] = {};
    u32 displayCount = 0;                // +0x010
    u8 reserved014[4] = {};
    LayerDisplay** ppDisplays = nullptr; // +0x018
    u32 layerCount = 0;                  // +0x020: the layers' slots
    u8 reserved024[4] = {};
    Layer** ppLayers = nullptr;          // +0x028: by id (layer_register; null: a free slot)
    sead::Buffer<gsys::LayerJob> drawJobs{};      // +0x030: a layer slot's each: its draw,
    sead::Buffer<gsys::LayerJob> subDrawJobs{};   // +0x040: its profiled steps
    sead::Buffer<gsys::LayerJob> gpuCalcJobs{};   // +0x050: and its GPU calc (LayerJob::Kind::SkippedSteps)
    ListRecorder recorder;               // +0x060: the displays' lists
    TextureFormat colorFormat = TextureFormat::Invalid;   // +0x1b8: the displays' pictures' (a word in the game)
    u8 reserved1b9[3] = {};
    TextureFormat depthFormat = TextureFormat::Invalid;   // +0x1bc: (the same)
    u8 reserved1bd[3] = {};
    u8 formats[10] = {};                 // +0x1c0: the formats of the target drawn to (layer_display_update; f_8114b220)
    u8 lastFormats[10] = {};             // +0x1ca
    LayerRendererFlag flags = LayerRendererFlag::None;   // +0x1d4
    u8 recordsLists = 0;                 // +0x1d8: 1 (else the 3D views keep their cameras' flags)
    u8 updateParts = 0;                  // +0x1d9: bits that layer_display_update reads (15 when made)
    u8 jobCount = 0;                     // +0x1da: the lists a layer may have, for the displays
    u8 reserved1db[5] = {};
    u64 reserved1e0[2] = {};
    sead::JobQueue queues[4];            // +0x1f0: the last for "RenderDisplay::calcGPU" (f_836d2380)
    sead::PtrArray<gsys::LayerJob> frameJobs{};        // +0x490: the frame's layers' jobs (f_80072ac0)
    sead::PtrArray<gsys::LayerJob> frameGpuCalcJobs{}; // +0x4a0
    s32 reserved4b0 = 0;
    s32 count4b4 = 0;                    // +0x4b4: 10 (meaning of the number unknown)
    s32 count4b8 = 0;                    // +0x4b8: (f_80072ac0 reads it beside count4b4; meaning unknown)
    u8 reserved4bc[4] = {};
    nn::os::MutexType mutex;             // +0x4c0: of the layers' slots
    s32 stepRequest = 0;                 // +0x4e0: f_83563d00's (a frame at a time: gsys_system_task_precalc reads it)
    s32 stepCount = 0;                   // +0x4e4
    void* pController = nullptr;         // +0x4e8: the system task's controller (sead's ControllerMgr's), else null
    s32 lastStepRequest = 0;             // +0x4f0
    f32 reserved4f4 = 0.0f;              // (1; no reader in the game)
    u64 reserved4f8 = 0;
    u8 stepFlags = 0;                    // +0x500: (f_83563d00, layer_display_update)
    u8 frame = 0;                        // +0x501
    u8 frameInterval = 0;                // +0x502: the lists are called each time the frame is a multiple of it
    u8 turnsLists = 0;                   // +0x503: the recorder's reset turns its bank
    u8 option504 = 0;                    // +0x504: layer_display_update's: the depth format as the target's,
    u8 option505 = 0;                    // +0x505: and the colour format

    /// Made in its memory: no displays, no layers
    void Construct();

    /// A display's lists of the frame (layer_lists_caller)
    void CallLists(DrawHolder& holder, u32 display);
    /// Its displays, layers and lists' buffer made from the arguments on the heap (the lists' buffer's GPU memory on the
    /// debug heap)
    void Initialize(const InitArg& arg, sead::Heap* pHeap, sead::Heap* pDebugHeap);

    LayerDisplay& GetDisplay(u32 index) const { return *ppDisplays[index < displayCount ? index : 0u]; }
};
static_assert(NN_OFFSETOF(LayerRenderer, displayCount) == 0x10);
static_assert(NN_OFFSETOF(LayerRenderer, recorder) == 0x60);
static_assert(NN_OFFSETOF(LayerRenderer, formats) == 0x1c0);
static_assert(NN_OFFSETOF(LayerRenderer, jobCount) == 0x1da);
static_assert(NN_OFFSETOF(LayerRenderer, queues) == 0x1f0);
static_assert(NN_OFFSETOF(LayerRenderer, frameJobs) == 0x490);
static_assert(NN_OFFSETOF(LayerRenderer, mutex) == 0x4c0);
static_assert(NN_OFFSETOF(LayerRenderer, option505) == 0x505);
static_assert(sizeof(LayerRenderer) == 0x508);
static_assert(NN_OFFSETOF(LayerRenderer, ppLayers) == 0x28);
static_assert(NN_OFFSETOF(LayerRenderer, colorFormat) == 0x1b8);
static_assert(NN_OFFSETOF(LayerRenderer, flags) == 0x1d4);
static_assert(NN_OFFSETOF(LayerRenderer, recordsLists) == 0x1d8);
static_assert(NN_OFFSETOF(LayerRenderer, count4b4) == 0x4b4);
static_assert(NN_OFFSETOF(LayerRenderer, pController) == 0x4e8);
static_assert(NN_OFFSETOF(LayerRenderer::InitArg, displayCount) == 0x88);
static_assert(NN_OFFSETOF(LayerRenderer::InitArg, commandSize) == 0x98);
static_assert(NN_OFFSETOF(LayerRenderer::InitArg, pDisplayBuffers) == 0xb8);
static_assert(sizeof(LayerRenderer::InitArg) == 0xf8);
static_assert(NN_OFFSETOF(LayerRenderer, frame) == 0x501);
/// The layer system (the engine's object, which the system task makes; null: none yet)
/// agl::lyr's own singleton: nothing but its table
struct LayerSystem {
    const void* pVirtuals = nullptr;   // +0x00: the image's
};
extern LayerSystem* s_pLayerSystem;
/// The engine's (the system task makes it; the cameras' layers are bound into it)
extern LayerRenderer* s_pLayerRenderer;
/// It made on the heap (null: the thread's) when there is none (agl_layer_renderer_create)
LayerRenderer* CreateLayerRenderer(sead::Heap* pHeap);
static_assert(NN_OFFSETOF(LayerDisplay, pEndItem) == 0x860);
static_assert(NN_OFFSETOF(LayerDisplay, renderBuffer) == 0x18);
static_assert(NN_OFFSETOF(LayerDisplay, windowBlit) == 0x528);
static_assert(NN_OFFSETOF(LayerDisplay, pRecorder) == 0x798);
static_assert(NN_OFFSETOF(LayerDisplay, flags) == 0x7d0);
static_assert(NN_OFFSETOF(LayerDisplay, sortedCount) == 0x828);
static_assert(NN_OFFSETOF(LayerDisplay, ppSorted) == 0x830);

/// A layer's state (Layer::state)
enum class LayerState : u16 {
    None = 0,
    Enabled = 1u << 0,      // (layer_enable_set, under the renderer's mutex)
    Unk1 = 1u << 1,         // with Enabled: the display lists the layer, and the scene's probes and focus follow its view
    Unk2 = 1u << 2,   // (with Unk15 it takes back LayerStep::flag50)
    Sorted = 1u << 10,
    Unk15 = 1u << 15,       // (copied from the display)
};
NN_UTIL_ENUM_FLAGS(LayerState)

/// A layer's flags at +0x8a (Layer::flags)
enum class LayerFlag : u16 {
    None = 0,
    Unk0 = 1u << 0,   // this or Unk5: the attachment is used
    AttachmentOn = 1u << 1,
    Unk5 = 1u << 5,   // (as Unk0)
};
NN_UTIL_ENUM_FLAGS(LayerFlag)

/// What a layer does with its target before its steps (Layer::targetFlags)
enum class LayerTargetFlag : u16 {
    None = 0,
    KeepsColor = 1u << 1,                   // the view starts with the colour drawn before
    MakePauseTexture = 1u << 2 | 1u << 9,   // both bits
    FreePauseTexture = 1u << 3,
    PauseOnce = 1u << 2 | 1u << 3,          // asked for anew each time
    StartTexture = 1u << 4,                 // the start texture is copied in (a 3D layer with one does not draw)
};
NN_UTIL_ENUM_FLAGS(LayerTargetFlag)

/// A 3D layer's flags (Layer::layer3DFlags)
enum class Layer3DFlag : u8 {
    None = 0,
    LowestPriority = 1u << 0,   // the view sorts below every priority (a model scene's layer; the env's walks stop at it)
    OptionalStep2 = 1u << 1,    // step 2 is left out of the recording while the pipeline has not asked for it
    Suspended = 1u << 3,        // (gsys::SceneLayers::ApplyRequests) only step 2 is drawn; the view's frame work (clusters, foliage
                                // compute, the sun shadow's resizing) is not done
    Unk4 = 1u << 4,             // into the view record's Flag_Unk3
};
NN_UTIL_ENUM_FLAGS(Layer3DFlag)

/// A layer (agl::lyr::Layer, the layers' root: vt_layer; the 3D layer's vt_layer_3d)
struct GUEST_CLASS(vt_layer, vt_layer_3d) Layer {
    /// The layer as the class of the type object (a guarded static of the game's: the cast compares its address), that
    /// class or one derived from it, else null (+0x10)
    GUEST_VIRTUAL(0x10) void* Cast(const void* pType) const;

    void* const* pVirtuals = nullptr;                // +0x000
    u8 reserved008[0x20 - 8] = {};
    LayerRenderer* pRenderer = nullptr;              // +0x020: its mutex (+0x4c0) guards the state
    u8 reserved028[0x50 - 0x28] = {};
    Viewport viewport;                               // +0x050: an agl::Viewport
    const sead::Camera* pCamera = nullptr;           // +0x078: null: the default one
    sead::ProjectionRoot* pProjection = nullptr;     // +0x080: null: the default one
    LayerState state = LayerState::None;             // +0x088
    LayerFlag flags = LayerFlag::None;               // +0x08a
    u8 reserved08c[5] = {};
    u8 isDrawn = 0;                                  // +0x091: 0: the view does not draw
    u8 clearFlags = 0;                               // +0x092: bit 0: the color, 2: the depth (0: not cleared)
    u8 reserved093 = 0;
    s32 priority = 0;                                // +0x094
    u8 reserved098[4] = {};
    f32 clearColor[4] = {};                          // +0x09c
    f32 clearDepth = 0.0f;                           // +0x0ac
    u32 stepCount = 0;                               // +0x0b0: an index at or past it takes step 0
    u8 reserved0b4[4] = {};
    LayerStepItems* pSteps = nullptr;                // +0x0b8
    u32 reserved0c0 = 0;
    u8 reserved0c4[0xe0 - 0xc4] = {};
    char* pName = nullptr;                           // +0x0e0
    s32 nameSize = 0;                                // +0x0e8
    u8 reserved0ec[0x1f0 - 0xec] = {};
    LayerAttachment* pAttachment = nullptr;          // +0x1f0
    u8 reserved1f8[2] = {};
    u8 hasOwnTarget = 0;                             // +0x1fa
    u8 reserved1fb[0xd] = {};
    u8* pCapture = nullptr;                          // +0x208 (meaning of the object unknown: on with its +0x878, +0x879)
    void* pUnk210 = nullptr;                         // +0x210: null: the layer draws into its own target, else into pTargetLayer's
    Layer* pTargetLayer = nullptr;                   // +0x218: whose own target it draws into
    u8 reserved220[8] = {};
    void* pStartTexture = nullptr;                   // +0x228: copied into the target before the steps (LayerTargetFlag::StartTexture)
    TextureSamplerData startSampler;                 // +0x230
    u8 reserved328[8] = {};
    char* pTargetName = nullptr;                     // +0x330
    s32 targetNameSize = 0;                          // +0x338
    u8 reserved33c[0x360 - 0x33c] = {};
    void* pDither = nullptr;                         // +0x360
    u8 reserved368[8] = {};
    RenderBuffer ownTarget;                          // +0x370: a RenderBuffer
    u8 reserved3d8[0x878 - 0x370 - sizeof(RenderBuffer)] = {};
    void* pPauseTexture = nullptr;                   // +0x878: the target's picture, kept while the layer is paused
    u32 dynamicTextureCount = 0;                     // +0x880: what the thread holds before the layer
    LayerTargetFlag targetFlags = LayerTargetFlag::None;   // +0x884
    u8 reserved886[2] = {};
    gsys::RenderPipeline* pPipeline = nullptr;       // +0x888: a 3D layer's
    u8 reserved890[0x8e8 - 0x890] = {};
    s8 view = 0;                                     // +0x8e8: a 3D layer's, in the pipeline
    Layer3DFlag layer3DFlags = Layer3DFlag::None;    // +0x8e9

    /// One of the layer's steps: its items drawn
    GUEST_REPLACE() void DrawStep(LayerStep& step);
    /// The whole layer: what comes before, the steps and what comes after, into the display's list `index`
    ///. sortKey: of the first list
    GUEST_REPLACE() static void Record(LayerDisplay& display, Layer& layer, s32 sortKey);

    /// The steps the profiler shows, each in a list of its own or all in one
    GUEST_REPLACE() static void RecordProfiledSteps(LayerDisplay& display, Layer& layer, s32 sortKey);

    /// The steps left out of the layer's own recording, in one list before it
    GUEST_REPLACE() static void RecordSkippedSteps(LayerDisplay& display, Layer& layer, s32 sortKey);

    /// Before the steps (pass_pause_texture)
    void PreDraw(LayerStep& step);

    /// The attachment when it is in use, else null
    const LayerAttachment* GetUsedAttachment() const {
        // (the test in int, as the views make it)
        const u16 bits = static_cast<u16>(flags);
        const bool isUsed = (bits & (static_cast<u16>(LayerFlag::Unk0) | static_cast<u16>(LayerFlag::Unk5))) != 0 &&
                            (bits & static_cast<u16>(LayerFlag::AttachmentOn)) != 0;
        return isUsed ? pAttachment : nullptr;
    }

    LayerStep MakeStep(LayerDisplay& display, DrawHolder& holder, s32 step);
    s32 GetStepCount() const;
    /// Whether what is in the target stays (else the layer clears it)
    bool KeepsTarget() const;
    bool IsStepSkipped(s32 step) const;
    bool IsStepProfiled(s32 step) const;

private:
    bool Is3D() const;
    const char* GetStepName(s32 step) const;
    void BeginStep(LayerStep& step);
    void EndStep(LayerStep& step);
    void ClearTarget(LayerStep& step);
    u32 CountDynamicTextures() const;
    void CopyToTarget(LayerStep& step, TextureSamplerData& sampler, const Viewport& area);
    void MakePauseTexture(LayerStep& step, const void* pTexture, const Viewport& area);
    void RecordSteps(LayerDisplay& display, DrawHolder& holder, s32& list, s32 sortKey, LayerDisplayFlag flags);
    void PostDraw(LayerStep& step);
    void CheckDynamicTextures();
};
static_assert(NN_OFFSETOF(Layer, viewport) == 0x50);
static_assert(NN_OFFSETOF(Layer, pCamera) == 0x78);
static_assert(NN_OFFSETOF(Layer, pRenderer) == 0x20);
static_assert(NN_OFFSETOF(Layer, state) == 0x88);
static_assert(NN_OFFSETOF(Layer, isDrawn) == 0x91);
static_assert(NN_OFFSETOF(Layer, clearFlags) == 0x92);
static_assert(NN_OFFSETOF(Layer, priority) == 0x94);
static_assert(NN_OFFSETOF(Layer, clearColor) == 0x9c);
static_assert(NN_OFFSETOF(Layer, stepCount) == 0xb0);
static_assert(NN_OFFSETOF(Layer, pAttachment) == 0x1f0);
static_assert(NN_OFFSETOF(Layer, hasOwnTarget) == 0x1fa);
static_assert(NN_OFFSETOF(Layer, pCapture) == 0x208);
static_assert(NN_OFFSETOF(Layer, pTargetLayer) == 0x218);
static_assert(NN_OFFSETOF(Layer, pName) == 0xe0);
static_assert(NN_OFFSETOF(Layer, pStartTexture) == 0x228);
static_assert(NN_OFFSETOF(Layer, startSampler) == 0x230);
static_assert(NN_OFFSETOF(Layer, pPauseTexture) == 0x878);
static_assert(NN_OFFSETOF(Layer, pTargetName) == 0x330);
static_assert(NN_OFFSETOF(Layer, pDither) == 0x360);
static_assert(NN_OFFSETOF(Layer, ownTarget) == 0x370);
static_assert(NN_OFFSETOF(Layer, ownTarget) == 0x370);
static_assert(NN_OFFSETOF(Layer, dynamicTextureCount) == 0x880);
static_assert(NN_OFFSETOF(Layer, targetFlags) == 0x884);
static_assert(NN_OFFSETOF(Layer, pPipeline) == 0x888);
static_assert(NN_OFFSETOF(Layer, view) == 0x8e8);
static_assert(NN_OFFSETOF(Layer, layer3DFlags) == 0x8e9);
static_assert(sizeof(Layer) == 0x8f0);

/// The layer of that number (LayerRenderer::ppLayers, 0 past the end) as a 3D layer; null: it is none
Layer* FindLayer3D(s32 layer);

}  // namespace lyr
}  // namespace agl
