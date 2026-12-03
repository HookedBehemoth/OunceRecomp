#pragma once

#include "agl/agl_LayerList.h"
#include "agl/agl_OcclusionDepth.h"
#include "nn/types.h"

// The layers a display draws, each in steps recorded by worker threads. A gsys 3D layer is one of them
// (gsys_ViewCameraHolder.h is the same object as the views use it)

namespace gsys {
class RenderPipeline;
}

namespace gsys {
struct DisplaySettings;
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
    void* pTarget = nullptr;                 // +0x18: the display's render buffer
    void* pOwnTarget = nullptr;              // +0x20: drawn into instead (null: none)
    Layer* pLayer = nullptr;                 // +0x28
    s32 priority = 0;                        // +0x30
    u8 reserved34[4] = {};
    const void* pCamera = nullptr;           // +0x38
    const void* pProjection = nullptr;       // +0x40
    void* pViewport = nullptr;               // +0x48
    bool flag50 = false;                     // +0x50: the layer's Flag88_Unk15 without Flag88_Unk2
    u8 reserved51[7] = {};
    DrawHolder* pHolder = nullptr;           // +0x58

    void* GetTarget() const { return pOwnTarget != nullptr ? pOwnTarget : pTarget; }
};
static_assert(NN_OFFSETOF(LayerStep, displayIndex) == 0x8);
static_assert(NN_OFFSETOF(LayerStep, pTarget) == 0x18);
static_assert(NN_OFFSETOF(LayerStep, pLayer) == 0x28);
static_assert(NN_OFFSETOF(LayerStep, pCamera) == 0x38);
static_assert(NN_OFFSETOF(LayerStep, pViewport) == 0x48);
static_assert(NN_OFFSETOF(LayerStep, pHolder) == 0x58);

/// Something that draws in a layer's step: an object's method
struct LayerItem {
    static constexpr u8 Flag_On = 1u << 0;

    u8 reserved00[0x30] = {};
    u8 flags = 0;                    // +0x30: Flag_*
    u8 reserved31[7] = {};
    void* const* pCallTable = nullptr;   // +0x38: the call object's virtual functions; the first calls the method
    u8* pObject = nullptr;           // +0x40
    u64 method = 0;                  // +0x48: a code pointer, or an offset in the object's virtual functions
    s64 adjustment = 0;              // +0x50: bit 0: the method is virtual; above: bytes added to the object

    /// The method called with the step (the 3D layer's is translated)
    void Draw(LayerStep& step);
};
static_assert(NN_OFFSETOF(LayerItem, flags) == 0x30);
static_assert(NN_OFFSETOF(LayerItem, pObject) == 0x40);
static_assert(NN_OFFSETOF(LayerItem, adjustment) == 0x50);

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

/// What shows how long the layers take
struct LayerProfiler {
    static constexpr u32 State_Stopped = 1;
    static constexpr u8 Flag_On = 1u << 1;
    static constexpr u8 Flag_Own = 1u << 3;

    u8 reserved00[0x80] = {};
    u32 state = 0;                       // +0x80
    u8 reserved84[4] = {};
    void* pListener = nullptr;           // +0x88
    u8 flags = 0;                        // +0x90: Flag_*
};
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
    u8 renderBuffer[0x528 - 0x18] = {};  // +0x018
    u8 windowBlit[0x798 - 0x528] = {};   // +0x528: begins with an agl::WindowBlit
    ListRecorder* pRecorder = nullptr;   // +0x798
    u8 reserved7a0[8] = {};
    u8 viewport[0x28] = {};              // +0x7a8: an agl::Viewport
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

    void Begin();
};
static_assert(NN_OFFSETOF(TargetBegin, isBegun) == 0x18);

/// Calls the displays' lists in the draw phase (its first part)
struct LayerRenderer {
    static constexpr u32 Flag_Restart = 1u << 6;
    static constexpr u32 Flag_Unk7 = 1u << 7;
    static constexpr u32 Flag_SortLists = 1u << 8;

    u8 reserved000[0x10] = {};
    u32 displayCount = 0;                // +0x010
    u8 reserved014[4] = {};
    LayerDisplay** ppDisplays = nullptr; // +0x018
    u8 reserved020[0xd8 - 0x20] = {};
    const gsys::DisplaySettings* pDisplaySettings = nullptr;   // +0x0d8
    u8 reserved0E0[0x1d4 - 0xe0] = {};
    u32 flags = 0;                       // +0x1d4: Flag_*
    u8 recordsLists = 0;                 // +0x1d8: 1
    u8 reserved1d9[0x501 - 0x1d9] = {};
    u8 frame = 0;                        // +0x501
    u8 frameInterval = 0;                // +0x502: the lists are called each time the frame is a multiple of it

    /// A display's lists of the frame (layer_lists_caller)
    void CallLists(DrawHolder& holder, u32 display);

    LayerDisplay& GetDisplay(u32 index) const { return *ppDisplays[index < displayCount ? index : 0u]; }
};
static_assert(NN_OFFSETOF(LayerRenderer, displayCount) == 0x10);
static_assert(NN_OFFSETOF(LayerRenderer, pDisplaySettings) == 0xd8);
static_assert(NN_OFFSETOF(LayerRenderer, flags) == 0x1d4);
static_assert(NN_OFFSETOF(LayerRenderer, recordsLists) == 0x1d8);
static_assert(NN_OFFSETOF(LayerRenderer, frame) == 0x501);
static_assert(NN_OFFSETOF(LayerDisplay, pEndItem) == 0x860);
static_assert(NN_OFFSETOF(LayerDisplay, renderBuffer) == 0x18);
static_assert(NN_OFFSETOF(LayerDisplay, windowBlit) == 0x528);
static_assert(NN_OFFSETOF(LayerDisplay, pRecorder) == 0x798);
static_assert(NN_OFFSETOF(LayerDisplay, flags) == 0x7d0);
static_assert(NN_OFFSETOF(LayerDisplay, sortedCount) == 0x828);
static_assert(NN_OFFSETOF(LayerDisplay, ppSorted) == 0x830);

struct Layer {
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

    /// The layer's virtual functions used here, by their index
    enum Virtual : u32 {
        Virtual_StepCount = 0x20 / 8,
        Virtual_StepName = 0x28 / 8,
        Virtual_PreDraw = 0x48 / 8,
        Virtual_BeginStep = 0x50 / 8,
        Virtual_BeginItem = 0x58 / 8,
        Virtual_EndItem = 0x60 / 8,
        Virtual_EndStep = 0x68 / 8,
        Virtual_PostDraw = 0x70 / 8,
        Virtual_IsStepSkipped = 0x78 / 8,
        Virtual_IsStepProfiled = 0x80 / 8,
        Virtual_KeepsTarget = 0x90 / 8,
        Virtual_StartTarget = 0xb0 / 8,
        Virtual_FinishTarget = 0xb8 / 8,
    };

    void* const* pVirtuals = nullptr;                // +0x000
    u8 reserved008[0x50 - 8] = {};
    u8 viewport[0x28] = {};                          // +0x050: an agl::Viewport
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
    u8 startSampler[0x330 - 0x230] = {};             // +0x230: a TextureSamplerData
    char* pTargetName = nullptr;                     // +0x330
    s32 targetNameSize = 0;                          // +0x338
    u8 reserved33c[0x360 - 0x33c] = {};
    void* pDither = nullptr;                         // +0x360
    u8 reserved368[8] = {};
    u8 ownTarget[8] = {};                            // +0x370: a RenderBuffer
    f32 ownTargetSize[2] = {};                       // +0x378
    u8 reserved380[0x878 - 0x380] = {};
    void* pPauseTexture = nullptr;                   // +0x878: the target's picture, kept while the layer is paused
    u32 dynamicTextureCount = 0;                     // +0x880: what the thread holds before the layer
    u16 flags884 = 0;                                // +0x884: Flag884_*
    u8 reserved886[2] = {};
    gsys::RenderPipeline* pPipeline = nullptr;       // +0x888: a 3D layer's
    u8 reserved890[0x8e8 - 0x890] = {};
    s8 view = 0;                                     // +0x8e8: a 3D layer's, in the pipeline
    u8 flags8e9 = 0;                                 // +0x8e9: Flag8e9_*

    /// One of the layer's steps: its items drawn (layer_item_step)
    void DrawStep(LayerStep& step);
    /// The whole layer: what comes before, the steps and what comes after, into the display's list `index`
    /// (layer_list_record_post). sortKey: of the first list
    static void Record(LayerDisplay& display, Layer& layer, s32 sortKey);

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
    void* GetCode(Virtual index) const { return pVirtuals[index]; }
    /// Whether the layer's function is agl::lyr::Layer's own, or the 3D layer's
    bool IsBaseCode(Virtual index) const;
    bool IsLayer3DCode(Virtual index) const;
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
static_assert(NN_OFFSETOF(Layer, ownTargetSize) == 0x378);
static_assert(NN_OFFSETOF(Layer, dynamicTextureCount) == 0x880);
static_assert(NN_OFFSETOF(Layer, flags884) == 0x884);
static_assert(NN_OFFSETOF(Layer, pPipeline) == 0x888);
static_assert(NN_OFFSETOF(Layer, view) == 0x8e8);

}  // namespace lyr
}  // namespace agl
