#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_RenderTarget.h"
#include "engine/engine_Boundary.h"
#include "agl/agl_WindowBlit.h"
#include "nn/types.h"
#include "sead/sead_Framework.h"
#include "sead/sead_Thread.h"

namespace agl {

/// What submits the frame's commands, when it is one (a sead delegate held in the frame, its +0x250)
struct GUEST_CLASS(vt_frame_submit_delegate) FrameSubmitter {
    /// The commands submitted to the queue (+0x0)
    GUEST_VIRTUAL(0x0) void Invoke(void* pQueue, u64* pCommandHandle);
    /// Whether it is one (+0x10: the engine's is)
    GUEST_VIRTUAL(0x10) bool IsNoDummy() const;

    const void* pVtable = nullptr;       // +0x00
    engine::GuestCode function{};        // +0x08
};

/// The frame's draw/present/wait controller (the class at the game's frame vtable: sead's game framework)
struct GUEST_CLASS(vt_display_frame) DisplayFrame : sead::Framework {
    enum class PresentMode : u32 {
        None = 0,
        Window = 2,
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

    static constexpr u8 Flag_Suspended = 3;

    void* pVtable = nullptr;                                // +0x000
    u8 reserved008[0x040 - 0x008] = {};
    sead::TaskBase* pDrawTree = nullptr;                    // +0x040: cast to its root task (sead's run-time cast)
    u8 reserved048[0x050 - 0x048] = {};
    PresentMode presentMode = PresentMode::None;            // +0x050
    u8 reserved054[0x080 - 0x054] = {};
    engine::GuestCode drawBoundaryCallback{};               // +0x080: called with 1 before the draw, 0 after (none: 0)
    u32 vsyncWaitEnabled = 0;                               // +0x088
    u8 reserved08c[0x0ab - 0x08c] = {};
    u8 isFenceBeforeAcquire = 0;                            // +0x0ab: 1 = wait GPU fence before window acquire
    u8 reserved0ac[0x0fc - 0x0ac] = {};
    s32 targetFps = 0;                                      // +0x0fc
    u8 reserved100[0x108 - 0x100] = {};
    s64 frameStartTick = 0;                                 // +0x108
    RenderBuffer* pFrameBuffer = nullptr;                   // +0x110: sead's frame buffer the draw is bound to
    u8 reserved118[0x140 - 0x118] = {};
    s64 maxFrameTicks = 0;                                  // +0x140: max(callbackTicks, gpuElapsedTicks)
    s64 callbackTicks = 0;                                  // +0x148: accumulated sync callback ticks
    s64 gpuElapsedTicks = 0;                                // +0x150: GPU timestamp end - frameStartTick
    s64 acquireStartTick = 0;                               // +0x158
    s64 acquireEndTick = 0;                                 // +0x160
    s64 gateEndTick = 0;                                    // +0x168
    s64 gpuThresholdLow = 0;                                // +0x170
    s64 gpuThresholdHigh = 0;                               // +0x178
    BlitWindow* pWindow = nullptr;                          // +0x180
    engine::GuestCode syncCallback{};                       // +0x188: frame_end_callback, with 0 or 1 (none: 0)
    engine::GuestCode presentCallback{};                    // +0x190: before the present (none: 0)
    u8 reserved198[0x1a0 - 0x198] = {};
    RenderBuffer* pWindowBlit = nullptr;                    // +0x1a0: an agl::WindowBlit, copied to the window instead of the frame buffer (null: none)
    u8 reserved1a8[0x1b8 - 0x1a8] = {};
    sead::Thread* pPresentThread = nullptr;                 // +0x1b8: told to submit the frame when waitsGpuEvent
    u8 reserved1c0[0x1c8 - 0x1c0] = {};
    u8 vsyncEvent[0x30] = {};                               // +0x1c8: nn::os::SystemEventType
    u8 presentDoneEvent[0x28] = {};                         // +0x1f8: nn::os::EventType
    s64 gpuTime = 0;                                        // +0x220
    u8 waitsGpuEvent = 0;                                   // +0x228: 1 = poll primary gate event on submit
    u8 isPresented = 0;                                     // +0x229
    u8 reserved22a[0x230 - 0x22a] = {};
    u8 vsyncFreeRun = 0;                                    // +0x230: 1 = no targetFps clamping in WaitVsync
    u8 reserved231[2] = {};
    u8 hdrAllowed = 0;                                      // +0x233
    u8 hdrEnabled = 0;                                      // +0x234
    u8 hdrScrgb = 0;                                        // +0x235
    u8 reserved236[0x248 - 0x236] = {};
    State state = State::Active;                            // +0x248
    StateRequest stateRequest = StateRequest::None;         // +0x24c
    ActiveTextureMode activeTextureMode = ActiveTextureMode::Double;   // +0x24d
    u8 reserved24e = 0;
    u8 suspendFlags = 0;                                    // +0x24f: Flag_Suspended
    FrameSubmitter submitter;                     // +0x250

    bool IsRunning() const { return (static_cast<u32>(state) & ~2u) == 0; }
    bool IsSuspended() const { return (suspendFlags & Flag_Suspended) == Flag_Suspended; }
    bool CanPresentWindow() const {
        return presentMode == PresentMode::Window && pWindow != nullptr && pWindow->isDrawn == 1;
    }

    /// Its virtual functions the frame's loop calls: the present submitted (+0xf8, SubmitPresent's), queued (+0x100,
    /// Present's), the frame buffer cleared (+0x108; flags 3: color and depth), the GPU's time read (+0x118,
    /// ReadGpuTimestamps')
    GUEST_VIRTUAL(0xf8) void SubmitFrame();
    GUEST_VIRTUAL(0x100) void QueuePresent();
    GUEST_VIRTUAL(0x108) void ClearFrameBuffer(s32 flags);
    GUEST_VIRTUAL(0x118) void UpdateGpuTime();
    /// The frame's callbacks (code the game registered)
    GUEST_CODE(frame_end_callback) static void CallSyncCallback(engine::GuestCode code, u32 phase);
    GUEST_CODE() static void CallDrawBoundaryCallback(engine::GuestCode code, u32 phase);
    GUEST_CODE() static void CallPresentCallback(engine::GuestCode code);

    GUEST_REPLACE(frame_queue_present) GUEST_REPLACE(frame_present_b) void Present();
    GUEST_REPLACE(frame_timestamps_a) GUEST_REPLACE(frame_timestamps_b) void ReadGpuTimestamps();
    GUEST_REPLACE(frame_present_submit) void SubmitPresent();
    GUEST_REPLACE(frame_end_wait_and_gate) void EndWaitAndGate();
    GUEST_REPLACE(frame_wait_present_acquire) void WaitPresentAcquire();
    void WaitVsync();                                       // frame_wait_vsync
    void WaitFrameDone();                                   // (test-only, frozen: the frame's present and GPU work)
    GUEST_REPLACE(frame_proc_draw) void ProcDraw();
};
static_assert(NN_OFFSETOF(DisplayFrame, pDrawTree) == 0x040);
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
