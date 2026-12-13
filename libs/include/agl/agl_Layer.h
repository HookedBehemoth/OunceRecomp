#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_LayerList.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_TextureSampling.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

// The layers a display draws, each in steps recorded by worker threads. A gsys 3D layer is one of them
// (gsys_ViewCameraHolder.h is the same object as the views use it)

namespace gsys {
class RenderPipeline;
}

namespace gsys {
struct DisplaySettings;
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
struct LayerAttachment {
    u8 reserved000[8] = {};
    u8 camera[0x158] = {};        // +0x008
    void* pProjection = nullptr;  // +0x160
};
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
    bool flag50 = false;                     // +0x50: the layer's Flag88_Unk15 without Flag88_Unk2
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
    /// The call with the step (+0x0): the delegate's own (layer_3d_delegate_invoke) calls the method, InvokeMethod
    GUEST_VIRTUAL_DEFAULT(0x0, layer_3d_delegate_invoke, InvokeMethod) void Invoke(LayerStep& step);
    /// The method called on its object (the 3D layer's draw method is translated)
    GUEST_REPLACE(layer_3d_delegate_invoke) void InvokeMethod(LayerStep& step);
    /// The "Perf" item's delegate (its class's +0x0): the same call, gsys::DrawGpuTimesItem in place of the method it holds
    GUEST_REPLACE(dynres_gpu_timestamps) void InvokeGpuTimesItem(LayerStep& step);
    /// A method of an object: the game's code the delegate holds
    GUEST_CODE(layer_3d_draw_method) static void CallMethod(engine::GuestCode code, void* pObject, LayerStep& step);

    const void* pVirtuals = nullptr;   // +0x00
    u8* pObject = nullptr;             // +0x08
    u64 method = 0;                    // +0x10: a code pointer, or an offset in the object's virtual functions
    s64 adjustment = 0;                // +0x18: bit 0: the method is virtual; above: bytes added to the object
};
static_assert(sizeof(LayerItemCall) == 0x20);

/// Something that draws in a layer's step: an object's method (a sead::IDisposer first, 0x58 bytes)
struct LayerItem {
    static constexpr u8 Flag_On = 1u << 0;

    const void* pVirtuals = nullptr;     // +0x00: the item's class's (engine::pLayerItemVtable)
    sead::Heap* pDisposerHeap = nullptr; // +0x08: the heap that holds it (sead::IDisposer's)
    void* pDisposerLinks[2] = {};        // +0x10: its links in that heap's disposers
    const char* pName = nullptr;         // +0x20
    s64 count = 0;                       // +0x28: 1 (meaning of the number unknown)
    u8 flags = 0;                        // +0x30: Flag_*
    u8 reserved31[7] = {};
    LayerItemCall call;                  // +0x38

    /// The method called with the step
    void Draw(LayerStep& step) { call.Invoke(step); }
};
static_assert(NN_OFFSETOF(LayerItem, pName) == 0x20);
static_assert(NN_OFFSETOF(LayerItem, flags) == 0x30);
static_assert(NN_OFFSETOF(LayerItem, call) == 0x38);
static_assert(sizeof(LayerItem) == 0x58);

/// A step of a layer
struct LayerStepItems {
    static constexpr u8 Flag_On = 1u << 0;

    u8 reserved000[8] = {};
    s32 count = 0;                  // +0x008
    u8 reserved00c[4] = {};
    LayerItem** ppItems = nullptr;  // +0x010
    u8 reserved018[0x818 - 0x18] = {};
    u8 flags = 0;                   // +0x818: Flag_*
    u8 reserved819[7] = {};
};
static_assert(NN_OFFSETOF(LayerStepItems, flags) == 0x818);
static_assert(sizeof(LayerStepItems) == 0x820);

/// Who the profiler tells of its sections: the profiler itself (LayerProfiler::Flag_Own), or the one it holds
struct GUEST_CLASS(vt_layer_profiler_listener) LayerProfilerListener {
    /// A worker's section ended (+0x8: the layer's step, worker: the thread's worker index)
    GUEST_VIRTUAL(0x8) void EndWorkerSection(s32 worker);
    /// A section began: its name and its colour (+0x10: the main screen's draw)
    GUEST_VIRTUAL(0x10) void BeginSection(const char* const* ppName, const f32* pColor);
    /// A section ended (+0x18: the main screen's draw)
    GUEST_VIRTUAL(0x18) void EndSection();
};

/// What shows how long the layers take
struct LayerProfiler {
    static constexpr u32 State_Stopped = 1;
    static constexpr u8 Flag_On = 1u << 1;
    static constexpr u8 Flag_Own = 1u << 3;

    u8 reserved00[0x70] = {};
    const char* pFocus = nullptr;        // +0x70: the section picked out, the others drawn faded (null: none)
    u8 shades[8] = {};                   // +0x78: each core's colour row, turned at each section's begin
    u32 state = 0;                       // +0x80
    u8 reserved84[4] = {};
    LayerProfilerListener* pListener = nullptr;   // +0x88
    u8 flags = 0;                        // +0x90: Flag_*

    /// Who is told: the profiler itself (Flag_Own), else its listener
    LayerProfilerListener* GetListener() {
        return (flags & Flag_Own) != 0 ? reinterpret_cast<LayerProfilerListener*>(this) : pListener;
    }
};
static_assert(NN_OFFSETOF(LayerProfiler, pFocus) == 0x70);
static_assert(NN_OFFSETOF(LayerProfiler, shades) == 0x78);
static_assert(NN_OFFSETOF(LayerProfiler, state) == 0x80);
static_assert(NN_OFFSETOF(LayerProfiler, flags) == 0x90);

/// A display's layer drawing, as the recording uses it
struct LayerDisplay {
    static constexpr u32 Flag_DebugDraw = 1u << 2 | 1u << 4;
    static constexpr u32 Flag_ProfiledSteps = 1u << 5;        // the steps the profiler shows are not left out
    static constexpr u32 Flag_OwnWindowBlit = 1u << 10;       // the picture goes to the window through windowBlit
    static constexpr u32 Flag_ListPerStep = 1u << 11;
    static constexpr u32 Flag_ListPerStepOr5 = Flag_ListPerStep | Flag_ProfiledSteps;
    static constexpr u32 Flag_FinishEachList = 1u << 12;
    static constexpr u32 Flag_FinishLists = 1u << 13;
    static constexpr u32 Flag_ListKind = 1u << 15;
    static constexpr u32 Flag_CallTogether = 1u << 16;
    static constexpr u32 Flag_SplitLists = 1u << 17;
    static constexpr u32 Flag_SubmitBefore = 1u << 18;        // with Flag_ListKind
    static constexpr u32 Flag_SubmitAlways = 1u << 19;
    static constexpr u32 Flag_SplitAtLateList = 1u << 21;
    static constexpr u32 Clear_Color = 1u << 0;
    static constexpr u32 Clear_Depth = 1u << 1;
    static constexpr s32 SortKey_Begin = 0;         // before every layer's lists
    static constexpr s32 SortKey_End = 0x201ff;     // after them

    u8 reserved000[8] = {};
    u8 index = 0;                        // +0x008
    u8 reserved009[7] = {};
    void* pTarget = nullptr;             // +0x010
    RenderBuffer renderBuffer;           // +0x018
    u8 reservedRenderBuffer[0x528 - 0x18 - sizeof(RenderBuffer)] = {};
    u8 windowBlit[0x798 - 0x528] = {};   // +0x528: begins with an agl::WindowBlit
    ListRecorder* pRecorder = nullptr;   // +0x798
    u8 reserved7a0[8] = {};
    Viewport viewport;                   // +0x7a8: an agl::Viewport
    u32 flags = 0;                       // +0x7d0: Flag_*
    u8 reserved7d4[0x7f8 - 0x7d4] = {};
    u32 clearFlags = 0;                  // +0x7f8: Clear_*
    f32 clearColor[4] = {};              // +0x7fc
    f32 clearDepth = 0.0f;               // +0x80c
    u32 clearStencil = 0;                // +0x810
    u8 reserved814[4] = {};
    u64 commandBytes = 0;                // +0x818: of the lists called
    u64 maxCommandBytes = 0;             // +0x820
    s32 sortedCount = 0;                 // +0x828
    s32 sortedCapacity = 0;              // +0x82c
    LayerList** ppSorted = nullptr;      // +0x830: the lists of the layers with Flag88_Sorted

    u32 calledLimit = 0;                 // +0x838: an index at or past it takes list 0
    u8 reserved83c[4] = {};
    LayerList* pCalled = nullptr;        // +0x840: the lists called, copies of the sorted ones
    s32 calledCount = 0;                 // +0x848
    s32 calledCapacity = 0;              // +0x84c
    LayerList** ppCalled = nullptr;      // +0x850
    LayerItem* pBeginItem = nullptr;     // +0x858: drawn before the layers
    LayerItem* pEndItem = nullptr;       // +0x860: drawn after them

    /// The lists before and after the layers: the display's own items, and its target cleared (a layer job of the kind Display)
    void RecordBeginEnd();

    /// The frame's lists in their order into the main thread's list (layer_lists_call_caller). sorts: they were recorded
    /// since, else last time's are called again
    void CallLists(DrawHolder& holder, bool sorts);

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
static_assert(NN_OFFSETOF(LayerDisplay, viewport) == 0x7a8);
static_assert(NN_OFFSETOF(LayerDisplay, clearFlags) == 0x7f8);
static_assert(NN_OFFSETOF(LayerDisplay, clearStencil) == 0x810);
static_assert(NN_OFFSETOF(LayerDisplay, commandBytes) == 0x818);
static_assert(NN_OFFSETOF(LayerDisplay, pCalled) == 0x840);
static_assert(NN_OFFSETOF(LayerDisplay, ppCalled) == 0x850);
static_assert(NN_OFFSETOF(LayerDisplay, pBeginItem) == 0x858);

/// Begins a draw's target the first time it is asked for (pass_ui_layer_b)
struct TargetBegin {
    u64 unk00 = 0;
    DrawHolder* pHolder = nullptr;   // +0x08
    RenderBuffer* pBuffer = nullptr; // +0x10
    u8 isBegun = 0;                  // +0x18

    GUEST_REPLACE(pass_ui_layer_b) void Begin();
};
static_assert(NN_OFFSETOF(TargetBegin, isBegun) == 0x18);

/// The layer renderer's flags (+0x1d4)
enum class LayerRendererFlag : u32 {
    Bit4 = 1u << 4,
    Bit5 = 1u << 5,       // set: Bit4 in its place, at the system task's prepare (meanings of both unknown)
    Restart = 1u << 6,
    Unk7 = 1u << 7,
    SortLists = 1u << 8,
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
        u32 options = 0;                          // +0xb0: bit 1 sets the renderer's flag bit 15
        s32 renderer08 = 0;                       // +0xb4: to the renderer's +0x8
        void* pDisplayBuffers[MaxDisplays] = {};  // +0xb8: each display's frame buffer

        /// A display's sizes (sead's SafeArray: past the end, the first)
        Size& DisplaySize(s32 index) { return displaySizes[static_cast<u32>(index) < MaxDisplays ? index : 0]; }
        Size& VirtualSize(s32 index) { return virtualSizes[static_cast<u32>(index) < MaxDisplays ? index : 0]; }
    };

    u8 reserved000[0x10] = {};
    u32 displayCount = 0;                // +0x010
    u8 reserved014[4] = {};
    LayerDisplay** ppDisplays = nullptr; // +0x018
    u8 reserved020[0xd8 - 0x20] = {};
    const gsys::DisplaySettings* pDisplaySettings = nullptr;   // +0x0d8
    u8 reserved0E0[0x1d4 - 0xe0] = {};
    LayerRendererFlag flags{};           // +0x1d4
    u8 recordsLists = 0;                 // +0x1d8: 1
    u8 reserved1d9[0x4b4 - 0x1d9] = {};
    s32 count4b4 = 0;                    // +0x4b4: 10 (meaning of the number unknown)
    u8 reserved4b8[0x4e8 - 0x4b8] = {};
    void* pController = nullptr;         // +0x4e8: the system task's controller (sead's ControllerMgr's), else null
    u8 reserved4f0[0x501 - 0x4f0] = {};
    u8 frame = 0;                        // +0x501
    u8 frameInterval = 0;                // +0x502: the lists are called each time the frame is a multiple of it

    /// A display's lists of the frame (layer_lists_caller)
    void CallLists(DrawHolder& holder, u32 display);
    /// Its displays, layers and lists' buffer made from the arguments on the heap (the lists' buffer's GPU memory on the
    /// debug heap)
    GUEST_CALL(agl_layer_renderer_init) void Initialize(const InitArg& arg, sead::Heap* pHeap, sead::Heap* pDebugHeap);

    LayerDisplay& GetDisplay(u32 index) const { return *ppDisplays[index < displayCount ? index : 0u]; }
};
static_assert(NN_OFFSETOF(LayerRenderer, displayCount) == 0x10);
static_assert(NN_OFFSETOF(LayerRenderer, pDisplaySettings) == 0xd8);
static_assert(NN_OFFSETOF(LayerRenderer, flags) == 0x1d4);
static_assert(NN_OFFSETOF(LayerRenderer, recordsLists) == 0x1d8);
static_assert(NN_OFFSETOF(LayerRenderer, count4b4) == 0x4b4);
static_assert(NN_OFFSETOF(LayerRenderer, pController) == 0x4e8);
static_assert(NN_OFFSETOF(LayerRenderer::InitArg, displayCount) == 0x88);
static_assert(NN_OFFSETOF(LayerRenderer::InitArg, commandSize) == 0x98);
static_assert(NN_OFFSETOF(LayerRenderer::InitArg, pDisplayBuffers) == 0xb8);
static_assert(sizeof(LayerRenderer::InitArg) == 0xf8);
static_assert(NN_OFFSETOF(LayerRenderer, frame) == 0x501);
static_assert(NN_OFFSETOF(LayerDisplay, pEndItem) == 0x860);
static_assert(NN_OFFSETOF(LayerDisplay, renderBuffer) == 0x18);
static_assert(NN_OFFSETOF(LayerDisplay, windowBlit) == 0x528);
static_assert(NN_OFFSETOF(LayerDisplay, pRecorder) == 0x798);
static_assert(NN_OFFSETOF(LayerDisplay, flags) == 0x7d0);
static_assert(NN_OFFSETOF(LayerDisplay, sortedCount) == 0x828);
static_assert(NN_OFFSETOF(LayerDisplay, ppSorted) == 0x830);

/// A layer (agl::lyr::Layer, the layers' root: vt_layer; the 3D layer's vt_layer_3d)
struct GUEST_CLASS(vt_layer, vt_layer_3d) Layer {
    static constexpr u16 Flag88_Unk2 = 1u << 2;
    static constexpr u16 Flag88_Sorted = 1u << 10;
    static constexpr u16 Flag88_Unk15 = 1u << 15;
    static constexpr u16 Flag_Unk0 = 1u << 0;
    static constexpr u16 Flag_AttachmentOn = 1u << 1;
    static constexpr u16 Flag_Unk5 = 1u << 5;
    static constexpr u8 Flag8e9_OptionalStep2 = 1u << 1;
    static constexpr u8 Flag8e9_OnlyStep2 = 1u << 3;
    static constexpr u16 Flag884_MakePauseTexture = 1u << 2 | 1u << 9;   // both bits
    static constexpr u16 Flag884_FreePauseTexture = 1u << 3;
    static constexpr u16 Flag884_PauseOnce = 1u << 2 | 1u << 3;          // asked for anew each time
    static constexpr u16 Flag884_StartTexture = 1u << 4;

    /// The layer as the class of the type object (a guarded static of the game's: the cast compares its address), that
    /// class or one derived from it, else null (+0x10)
    GUEST_VIRTUAL(0x10) void* Cast(const void* pType) const;

    void* const* pVirtuals = nullptr;                // +0x000
    u8 reserved008[0x50 - 8] = {};
    Viewport viewport;                               // +0x050: an agl::Viewport
    const void* pCamera = nullptr;                   // +0x078: null: the default one
    const void* pProjection = nullptr;               // +0x080: null: the default one
    u16 flags88 = 0;                                 // +0x088: Flag88_*
    u16 flags = 0;                                   // +0x08a: Flag_*
    u8 reserved08c[6] = {};
    u8 clearFlags = 0;                               // +0x092: bit 0: the color, 2: the depth (0: not cleared)
    u8 reserved093 = 0;
    s32 priority = 0;                                // +0x094
    u8 reserved098[4] = {};
    f32 clearColor[4] = {};                          // +0x09c
    f32 clearDepth = 0.0f;                           // +0x0ac
    u32 stepCount = 0;                               // +0x0b0: an index at or past it takes step 0
    u8 reserved0b4[4] = {};
    LayerStepItems* pSteps = nullptr;                // +0x0b8
    u32 largestList = 0;                             // +0x0c0: bytes of command memory
    u8 reserved0c4[0xe0 - 0xc4] = {};
    char* pName = nullptr;                           // +0x0e0
    s32 nameSize = 0;                                // +0x0e8
    u8 reserved0ec[0x1f0 - 0xec] = {};
    LayerAttachment* pAttachment = nullptr;          // +0x1f0
    u8 reserved1f8[2] = {};
    u8 hasOwnTarget = 0;                             // +0x1fa
    u8 reserved1fb[0xd] = {};
    u8* pCapture = nullptr;                          // +0x208 (meaning of the object unknown: on with its +0x878, +0x879)
    void* pUnk210 = nullptr;                         // +0x210
    Layer* pTargetLayer = nullptr;                   // +0x218: whose own target it draws into
    u8 reserved220[8] = {};
    void* pStartTexture = nullptr;                   // +0x228: copied into the target before the steps (Flag884_StartTexture)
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
    u16 flags884 = 0;                                // +0x884: Flag884_*
    u8 reserved886[2] = {};
    gsys::RenderPipeline* pPipeline = nullptr;       // +0x888: a 3D layer's
    u8 reserved890[0x8e8 - 0x890] = {};
    s8 view = 0;                                     // +0x8e8: a 3D layer's, in the pipeline
    u8 flags8e9 = 0;                                 // +0x8e9: Flag8e9_*

    /// One of the layer's steps: its items drawn (layer_item_step)
    GUEST_REPLACE(layer_item_step) void DrawStep(LayerStep& step);
    /// The whole layer: what comes before, the steps and what comes after, into the display's list `index`
    /// (layer_list_record_post). sortKey: of the first list
    GUEST_REPLACE(layer_list_record_post) static void Record(LayerDisplay& display, Layer& layer, s32 sortKey);

    /// The steps the profiler shows, each in a list of its own or all in one (layer_gpu_cull_graphics)
    static void RecordProfiledSteps(LayerDisplay& display, Layer& layer, s32 sortKey);

    /// The steps left out of the layer's own recording, in one list before it (layer_list_begin_unused)
    static void RecordSkippedSteps(LayerDisplay& display, Layer& layer, s32 sortKey);

    /// Before the steps (pass_pause_texture)
    void PreDraw(LayerStep& step);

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
    void RecordSteps(LayerDisplay& display, DrawHolder& holder, s32& list, s32 sortKey, u32 flags);
    void PostDraw(LayerStep& step);
    void CheckDynamicTextures();
};
static_assert(NN_OFFSETOF(Layer, viewport) == 0x50);
static_assert(NN_OFFSETOF(Layer, pCamera) == 0x78);
static_assert(NN_OFFSETOF(Layer, flags88) == 0x88);
static_assert(NN_OFFSETOF(Layer, clearFlags) == 0x92);
static_assert(NN_OFFSETOF(Layer, priority) == 0x94);
static_assert(NN_OFFSETOF(Layer, clearColor) == 0x9c);
static_assert(NN_OFFSETOF(Layer, stepCount) == 0xb0);
static_assert(NN_OFFSETOF(Layer, largestList) == 0xc0);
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
static_assert(NN_OFFSETOF(Layer, flags884) == 0x884);
static_assert(NN_OFFSETOF(Layer, pPipeline) == 0x888);
static_assert(NN_OFFSETOF(Layer, view) == 0x8e8);

}  // namespace lyr
}  // namespace agl
