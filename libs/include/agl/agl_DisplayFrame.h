#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_RenderTarget.h"
#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "agl/agl_WindowBlit.h"
#include "nn/types.h"
#include "sead/sead_Framework.h"
#include "sead/sead_Thread.h"

namespace nn::mem { struct SdkStandardAllocator; }
namespace nn::vi { struct Display; struct Layer; }

namespace agl {

/// What submits the frame's commands, when it is one (a sead delegate held in the frame, its +0x250)
struct GUEST_CLASS(vt_frame_submit_delegate) FrameSubmitter {
    /// The commands submitted to the queue (+0x0)
    GUEST_VIRTUAL(0x0) void Invoke(NvnQueueObject* pQueue, u64* pCommandHandle);
    /// Whether it is one (+0x10: the engine's is)
    GUEST_VIRTUAL(0x10) bool IsNoDummy() const;
    /// The engine's class's (sead::Delegate2Func's invoke): its function called with the queue and the handle, none
    GUEST_REPLACE(frame_submit_delegate_invoke) /// without one
    void InvokeFunction(NvnQueueObject* pQueue, u64* pCommandHandle);
    /// Its class's and another delegate's (sead's IsNoDummy of a delegate): true
    GUEST_REPLACE(sead_delegate_is_no_dummy) bool IsNoDummyOwn() const;
    /// The engine's function (driver::DriverQueues::SubmitWaitingAndHandle's)
    GUEST_CODE(submit_waiting_and_handle) static void CallFunction(engine::GuestCode code, NvnQueueObject* pQueue,
                                                                   u64* pCommandHandle);

    const void* pVtable = nullptr;       // +0x00
    engine::GuestCode function{};        // +0x08
};

/// The frame's suspension (DisplayFrame::suspendFlags): both bits set when it is suspended; the second flips after
/// each frame body while suspended, so every other frame runs as a suspended one
enum class DisplayFrameSuspendFlag : u8 {
    None = 0,
    Suspended = 1u << 0,
    SkipsFrame = 1u << 1,   // this frame is a suspended one (with Suspended)
    Both = Suspended | SkipsFrame,
};
NN_UTIL_ENUM_FLAGS(DisplayFrameSuspendFlag)

/// The present thread's messages (DisplayFrame::pPresentThread)
enum class PresentThreadMessage : s64 {
    Submit = 1,   // the frame's submit
};

/// The frame's draw/present/wait controller (the class at the game's frame vtable: sead's game framework)
struct GUEST_CLASS(vt_display_frame) DisplayFrame : sead::GameFramework {
    enum class PresentMode : u32 {
        None = 0,
        Starting = 1,   // (the startup tasks done: the window once the frame body sees the frame not suspended)
        Window = 2,
    };

    enum class SuspendRequest : u8 {
        None = 0,
        Resume = 1,
        Suspend = 2,
    };

    enum class State : u32 {
        Active = 0,
        Paused = 1,
        Stopping = 2,
        Resuming = 3,
    };

    enum class StateRequest : u8 {
        None = 0,
        Pause = 1,
        Resume = 2,
    };

    enum class ActiveTextureMode : u8 {
        Double = 0,
        Triple = 1,
        ForceDouble = 2,
        Auto = 0xff,
    };

    PresentMode presentMode = PresentMode::None;            // +0x050
    u8 reserved054[0x080 - 0x054] = {};
    engine::GuestCode drawBoundaryCallback{};               // +0x080: called with 1 before the draw, 0 after (none: 0)
    u32 vsyncWaitEnabled = 0;                               // +0x088
    u8 reserved08c[0x09c - 0x08c] = {};
    u32 width = 0;                                          // +0x09c: the display's (the window's textures)
    u32 height = 0;                                         // +0x0a0
    u8 hasWindowFrameBuffer = 0;                            // +0x0a4: 1 = the window's frame buffer made (+0x110)
    u8 hdrRequested = 0;                                    // +0x0a5: hdrEnabled's at boot, the queue argument's +0x36
    u8 prefersRgba16f = 0;                                  // +0x0a6: hdrScrgb's at boot, the queue argument's
    u8 reserved0a7 = 0;
    u16 hdrMaxNitsDefault = 0;                              // +0x0a8: hdrMaxNitsLimit's at boot
    u8 lateFlag = 0;                                        // +0x0aa: (bit 0) a frame past frameTicksLimit counts as late
    u8 isFenceBeforeAcquire = 0;                            // +0x0ab: 1 = wait GPU fence before window acquire
    u8 queueFlag34 = 0;                                     // +0x0ac: the queue argument's +0x34
    u8 allows120Hz = 0;                                     // +0x0ad: the display's 120 Hz capability
    u8 nvnDebug = 0;                                        // +0x0ae: 1 = NVN's debug layer (its level nvnDebugLevel)
    u8 nvnDebugCallback = 0;                                // +0x0af: (bit 0) NVN's debug callback without the layer
    u8 reserved0b0[0x0bc - 0x0b0] = {};
    u32 primaryCommandSize = 0;                             // +0x0bc: the queue argument's
    u32 primaryControlSize = 0;                             // +0x0c0
    u32 scratchMemoryScale = 0;                             // +0x0c4
    u8 reserved0c8[4] = {};
    u32 devtoolsMemorySize = 0;                             // +0x0cc: the developer tools' allocator's (0: none)
    s32 computeMemorySize = 0;                              // +0x0d0: the queue argument's
    s32 commandMemorySize = 0;                              // +0x0d4
    s32 controlMemorySize = 0;                              // +0x0d8
    u8 queueReserved0c[4] = {};                             // +0x0dc: the queue argument's +0x0c
    u32 nvnDebugLevel = 0;                                  // +0x0e0: 1 to 4 (else 0)
    s32 textureCount = 0;                                   // +0x0e4: the device's texture pool's
    s32 presentThreadPriority = 0;                          // +0x0e8
    u32 presentThreadCores = 0;                             // +0x0ec
    u8 queueReserved28[4] = {};                             // +0x0f0: the queue argument's +0x28
    u8 reserved0f4[4] = {};
    u32 depthMode = 0;                                      // +0x0f8: the device's (sead::DepthMode)
    s32 targetFps = 0;                                      // +0x0fc
    s64 frameTicks = 0;                                     // +0x100: the last frame's ticks, start to start
    s64 frameStartTick = 0;                                 // +0x108
    RenderBuffer* pFrameBuffer = nullptr;                   // +0x110: sead's frame buffer the draw is bound to
    u8 reserved118[0x120 - 0x118] = {};
    f32 virtualSize[2] = {};                                // +0x120: the boot's virtual frame buffer size
    f32 virtualOrigin[2] = {};                              // +0x128
    f32 displaySize[2] = {};                                // +0x130: width and height
    s64 frameTicksLimit = 0;                                // +0x138
    s64 maxFrameTicks = 0;                                  // +0x140: max(callbackTicks, gpuElapsedTicks)
    s64 callbackTicks = 0;                                  // +0x148: the frame's ticks until its end wait, and the sync callback's
    s64 gpuElapsedTicks = 0;                                // +0x150: GPU timestamp end - frameStartTick
    s64 acquireStartTick = 0;                               // +0x158
    s64 acquireEndTick = 0;                                 // +0x160
    s64 gateEndTick = 0;                                    // +0x168
    s64 gpuThresholdLow = 0;                                // +0x170
    s64 gpuThresholdHigh = 0;                               // +0x178
    BlitWindow* pWindow = nullptr;                          // +0x180
    engine::GuestCode syncCallback{};                       // +0x188: frame_end_callback, with 0 or 1 (none: 0)
    engine::GuestCode presentCallback{};                    // +0x190: before the present (none: 0)
    nn::mem::SdkStandardAllocator* pDevtoolsAllocator = nullptr;   // +0x198
    RenderBuffer* pWindowBlit = nullptr;                    // +0x1a0: an agl::WindowBlit, copied to the window instead of the frame buffer (null: none)
    nn::vi::Display* pDisplay = nullptr;                    // +0x1a8
    nn::vi::Layer* pLayer = nullptr;                        // +0x1b0
    sead::Thread* pPresentThread = nullptr;                 // +0x1b8: told to submit the frame when waitsGpuEvent
    u8 reserved1c0[0x1c8 - 0x1c0] = {};
    u8 vsyncEvent[0x30] = {};                               // +0x1c8: nn::os::SystemEventType
    u8 presentDoneEvent[0x28] = {};                         // +0x1f8: nn::os::EventType
    s64 gpuTime = 0;                                        // +0x220
    u8 waitsGpuEvent = 0;                                   // +0x228: 1 = poll primary gate event on submit
    u8 isPresented = 0;                                     // +0x229
    u8 reserved22a[0x22c - 0x22a] = {};
    s32 refreshRate = 0;                                    // +0x22c: the display's (60 when the query fails)
    u8 vsyncFreeRun = 0;                                    // +0x230: 1 = no targetFps clamping in WaitVsync (the refresh rate query's flag)
    u8 vrrEnabled = 0;                                      // +0x231
    u8 vrrSupported = 0;                                    // +0x232
    u8 hdrAllowed = 0;                                      // +0x233
    u8 hdrEnabled = 0;                                      // +0x234
    u8 hdrScrgb = 0;                                        // +0x235
    u16 hdrMaxNits = 0;                                     // +0x236
    u16 hdrMaxNitsLimit = 0;                                // +0x238
    u16 hdrPaperWhite = 0;                                  // +0x23a
    u16 hdrNits = 0;                                        // +0x23c: min(hdrMaxNits, hdrMaxNitsLimit)
    u16 hdrPaperWhiteScaled = 0;                            // +0x23e: hdrPaperWhite x hdrPaperWhiteScale
    f32 hdrPaperWhiteScale = 0.0f;                          // +0x240
    u32 hdrGamutChoice = 1;                                 // +0x244: the layer's HDR content gamut: 0 when it is set, else 1
    State state = State::Active;                            // +0x248
    StateRequest stateRequest = StateRequest::None;         // +0x24c
    ActiveTextureMode activeTextureMode = ActiveTextureMode::Double;   // +0x24d
    SuspendRequest suspendRequest = SuspendRequest::None;   // +0x24e: taken at the end of the frame body
    DisplayFrameSuspendFlag suspendFlags = DisplayFrameSuspendFlag::None;   // +0x24f
    FrameSubmitter submitter;                               // +0x250
    u8 reserved260[0x2c8 - 0x260] = {};
    s32 frameRate = 0;                                      // +0x2c8: the game's rate in frames a second (60, 30; the fixed step's host writes 60: frame_rate.c)
    u8 reserved2cc[0x2f8 - 0x2cc] = {};
    u8 appMessages[0x38] = {};                              // +0x2f8: the system's messages' state (frame_app_messages; its known part)

    bool IsRunning() const { return (static_cast<u32>(state) & ~2u) == 0; }
    bool IsSuspended() const { return NN_UTIL_HAS_ALL(suspendFlags, DisplayFrameSuspendFlag::Both); }
    bool CanPresentWindow() const {
        return presentMode == PresentMode::Window && pWindow != nullptr && pWindow->isDrawn == 1;
    }

    /// Its virtual functions the frame's loop calls: the present submitted (+0xf8, SubmitPresent's), queued (+0x100,
    /// Present's), the frame buffer cleared (+0x108; flags 3: color and depth), the GPU's time read (+0x118,
    /// ReadGpuTimestamps')
    GUEST_VIRTUAL(0xf8) void SubmitFrame();
    GUEST_VIRTUAL(0x100) void QueuePresent();
    GUEST_VIRTUAL(0x108) void ClearFrameBuffer(sead::FrameBufferClear flags);
    GUEST_VIRTUAL(0x118) void UpdateGpuTime();
    /// The frame rate's controller stepped (+0x128: the variable rate's under VRR, else the fixed one's)
    GUEST_VIRTUAL(0x128) void UpdateFrameRate();
    /// The frame's callbacks (code the game registered)
    GUEST_CODE(frame_end_callback) static void CallSyncCallback(engine::GuestCode code, u32 phase);
    GUEST_CODE() static void CallDrawBoundaryCallback(engine::GuestCode code, u32 phase);
    GUEST_CODE() static void CallPresentCallback(engine::GuestCode code);

    GUEST_REPLACE(frame_queue_present) GUEST_REPLACE(frame_present_b) void Present();
    GUEST_REPLACE(frame_timestamps_a) GUEST_REPLACE(frame_timestamps_b) void ReadGpuTimestamps();
    GUEST_REPLACE(frame_present_submit) void SubmitPresent();
    /// The Presentation Thread's member function, run on each message: the present submitted (SubmitFrame)
    GUEST_REPLACE(frame_present_thread_proc) void RunPresentThread(sead::Thread* pThread, s64 message);
    GUEST_REPLACE(frame_end_wait_and_gate) void EndWaitAndGate();
    GUEST_REPLACE(frame_wait_present_acquire) void WaitPresentAcquire();
    void WaitVsync();                                       // frame_wait_vsync
    void WaitFrameDone();                                   // (test-only, frozen: the frame's present and GPU work)
    GUEST_REPLACE(frame_proc_draw) void ProcDraw();

    /// runImpl_ (+0x60, both frameworks'): the startup tasks waited for (+0xc0), the frame's start tick, then the main
    /// loop (+0xd8), which never returns
    GUEST_REPLACE(sead_game_framework_run_impl) void RunGame();
    /// The startup tasks waited for (+0xc0, both frameworks'): under the draw context's lock the task manager's startup
    /// step and its pre-frame requests, polled every 10 ms until the root task is made or the present mode is set;
    /// then the method trees resumed and the present mode Starting when it is none
    GUEST_REPLACE(frame_startup_loop) void WaitStartupTasks();
    /// procFrame (+0xe0): the display's refresh rate and VRR, the rate controller, the global step, the system's
    /// messages, then the body (agl_DisplayFrameLoop.cpp)
    GUEST_REPLACE(frame_global_step) void RunFrame();
    /// The body (sead's GameFrameworkNx procFrame): the HDR state, the task manager, calc, reset, the present's wait,
    /// draw, the frame end; the frame's ticks and the suspend request
    GUEST_REPLACE(frame_body) void RunFrameBody();
    /// The graphics at boot (sead's GameFrameworkNx initializeGraphicsSystem, sead_framework_graphics_init): NVIDIA's
    /// library's allocators; the display, its layer and its vsync event; NVN's device (its debug layer when asked),
    /// the game's NVN procs for it, the graphics device and its primary queue; the window's frame buffer when asked;
    /// the Presentation Thread, started. A device NVN does not make, or of another API version, ends it early
    GUEST_REPLACE(sead_framework_graphics_init) void InitializeGraphicsSystem(sead::Heap* pHeap, sead::Heap* pDevtoolsHeap,
                                                                            sead::Heap* pAllocatorHeap,
                                                                            const f32* pVirtualSize);
    /// The frame's calc (procCalc, +0xf0) and reset requests (procReset, +0x70)
    GUEST_CALL(frame_proc_calc) void ProcCalc();
    GUEST_CALL(frame_proc_reset) void ProcReset();
};

/// The system's notification messages taken (nn::oe: focus, operation and performance mode, graphics scale)
GUEST_CALL(frame_app_messages) void HandleAppMessages(void* pMessages);

// (the frame body's globals: a sead singleton it reads at its start, ? its use not read; the tick frequency's static
// and its guard; the global step the engine reads)
__attribute__((weak)) extern u64 s_FrameMeter;
__attribute__((weak)) extern s64 s_TickFrequency;
__attribute__((weak)) extern u64 s_TickFrequencyGuard;
__attribute__((weak)) extern f32 s_GlobalStep;
static_assert(NN_OFFSETOF(DisplayFrame, width) == 0x09c);
static_assert(NN_OFFSETOF(DisplayFrame, hdrMaxNitsDefault) == 0x0a8);
static_assert(NN_OFFSETOF(DisplayFrame, lateFlag) == 0x0aa);
static_assert(NN_OFFSETOF(DisplayFrame, nvnDebug) == 0x0ae);
static_assert(NN_OFFSETOF(DisplayFrame, primaryCommandSize) == 0x0bc);
static_assert(NN_OFFSETOF(DisplayFrame, devtoolsMemorySize) == 0x0cc);
static_assert(NN_OFFSETOF(DisplayFrame, computeMemorySize) == 0x0d0);
static_assert(NN_OFFSETOF(DisplayFrame, nvnDebugLevel) == 0x0e0);
static_assert(NN_OFFSETOF(DisplayFrame, depthMode) == 0x0f8);
static_assert(NN_OFFSETOF(DisplayFrame, virtualSize) == 0x120);
static_assert(NN_OFFSETOF(DisplayFrame, displaySize) == 0x130);
static_assert(NN_OFFSETOF(DisplayFrame, pDevtoolsAllocator) == 0x198);
static_assert(NN_OFFSETOF(DisplayFrame, pLayer) == 0x1b0);
static_assert(NN_OFFSETOF(DisplayFrame, frameTicks) == 0x100);
static_assert(NN_OFFSETOF(DisplayFrame, frameTicksLimit) == 0x138);
static_assert(NN_OFFSETOF(DisplayFrame, pDisplay) == 0x1a8);
static_assert(NN_OFFSETOF(DisplayFrame, refreshRate) == 0x22c);
static_assert(NN_OFFSETOF(DisplayFrame, vrrSupported) == 0x232);
static_assert(NN_OFFSETOF(DisplayFrame, hdrMaxNits) == 0x236);
static_assert(NN_OFFSETOF(DisplayFrame, hdrPaperWhiteScale) == 0x240);
static_assert(NN_OFFSETOF(DisplayFrame, suspendRequest) == 0x24e);
static_assert(NN_OFFSETOF(DisplayFrame, frameRate) == 0x2c8);
static_assert(NN_OFFSETOF(DisplayFrame, appMessages) == 0x2f8);
static_assert(NN_OFFSETOF(DisplayFrame, presentMode) == 0x050);
static_assert(NN_OFFSETOF(DisplayFrame, drawBoundaryCallback) == 0x080);
static_assert(NN_OFFSETOF(DisplayFrame, isFenceBeforeAcquire) == 0x0ab);
static_assert(NN_OFFSETOF(DisplayFrame, targetFps) == 0x0fc);
static_assert(NN_OFFSETOF(DisplayFrame, frameStartTick) == 0x108);
static_assert(NN_OFFSETOF(DisplayFrame, pFrameBuffer) == 0x110);
static_assert(NN_OFFSETOF(DisplayFrame, maxFrameTicks) == 0x140);
static_assert(NN_OFFSETOF(DisplayFrame, callbackTicks) == 0x148);
static_assert(NN_OFFSETOF(DisplayFrame, gpuElapsedTicks) == 0x150);
static_assert(NN_OFFSETOF(DisplayFrame, acquireStartTick) == 0x158);
static_assert(NN_OFFSETOF(DisplayFrame, acquireEndTick) == 0x160);
static_assert(NN_OFFSETOF(DisplayFrame, gateEndTick) == 0x168);
static_assert(NN_OFFSETOF(DisplayFrame, gpuThresholdLow) == 0x170);
static_assert(NN_OFFSETOF(DisplayFrame, gpuThresholdHigh) == 0x178);
static_assert(NN_OFFSETOF(DisplayFrame, pWindow) == 0x180);
static_assert(NN_OFFSETOF(DisplayFrame, syncCallback) == 0x188);
static_assert(NN_OFFSETOF(DisplayFrame, presentCallback) == 0x190);
static_assert(NN_OFFSETOF(DisplayFrame, pWindowBlit) == 0x1a0);
static_assert(NN_OFFSETOF(DisplayFrame, pPresentThread) == 0x1b8);
static_assert(NN_OFFSETOF(DisplayFrame, vsyncEvent) == 0x1c8);
static_assert(NN_OFFSETOF(DisplayFrame, presentDoneEvent) == 0x1f8);
static_assert(NN_OFFSETOF(DisplayFrame, gpuTime) == 0x220);
static_assert(NN_OFFSETOF(DisplayFrame, waitsGpuEvent) == 0x228);
static_assert(NN_OFFSETOF(DisplayFrame, isPresented) == 0x229);
static_assert(NN_OFFSETOF(DisplayFrame, vsyncFreeRun) == 0x230);
static_assert(NN_OFFSETOF(DisplayFrame, hdrAllowed) == 0x233);
static_assert(NN_OFFSETOF(DisplayFrame, hdrEnabled) == 0x234);
static_assert(NN_OFFSETOF(DisplayFrame, hdrScrgb) == 0x235);
static_assert(NN_OFFSETOF(DisplayFrame, state) == 0x248);
static_assert(NN_OFFSETOF(DisplayFrame, stateRequest) == 0x24c);
static_assert(NN_OFFSETOF(DisplayFrame, activeTextureMode) == 0x24d);
static_assert(NN_OFFSETOF(DisplayFrame, suspendFlags) == 0x24f);
static_assert(NN_OFFSETOF(DisplayFrame, submitter) == 0x250);

}  // namespace agl
