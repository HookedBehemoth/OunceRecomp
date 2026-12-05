#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_WindowBlit.h"
#include "nn/types.h"

namespace agl {

/// The frame's draw/present/wait controller (the class at the game's frame vtable)
struct DisplayFrame {
    void* pVtable = nullptr;                        // +0x000
    u8 reserved008[0x050 - 0x008] = {};
    u32 presentMode = 0;                            // +0x050: 2 = window present
    u8 reserved054[0x080 - 0x054] = {};
    void (*pFrameDrawCallback)(u32) = nullptr;      // +0x080
    u32 vsyncWaitEnabled = 0;                       // +0x088
    u8 reserved08c[0x0ab - 0x08c] = {};
    u8 waitOrderFlag = 0;                           // +0x0ab
    u8 reserved0ac[0x0fc - 0x0ac] = {};
    s32 targetFps = 0;                              // +0x0fc
    u8 reserved100[0x108 - 0x100] = {};
    s64 frameStartTick = 0;                         // +0x108
    u8 reserved110[0x140 - 0x110] = {};
    s64 maxTick140 = 0;                             // +0x140
    s64 tick148 = 0;                                // +0x148
    s64 deltaTick150 = 0;                           // +0x150
    s64 acquireStartTick = 0;                       // +0x158
    s64 acquireEndTick = 0;                         // +0x160
    s64 gateEndTick = 0;                            // +0x168
    s64 gpuThresholdLow = 0;                        // +0x170
    s64 gpuThresholdHigh = 0;                       // +0x178
    BlitWindow* pWindow = nullptr;                  // +0x180
    void* pFrameCallback = nullptr;                 // +0x188
    void* pPresentCallback = nullptr;               // +0x190
    u8 reserved198[0x1c8 - 0x198] = {};
    u8 vsyncEvent[0x30] = {};                       // +0x1c8: nn::os::SystemEventType
    u8 presentDoneEvent[0x28] = {};                 // +0x1f8: nn::os::EventType
    s64 gpuTime = 0;                                // +0x220
    u8 waitEventFlag = 0;                           // +0x228
    u8 isPresented = 0;                             // +0x229
    u8 reserved22a[0x230 - 0x22a] = {};
    u8 vsyncNoClamp = 0;                            // +0x230
    u8 reserved231[2] = {};
    u8 hdrAllowed = 0;                              // +0x233
    u8 hdrEnabled = 0;                              // +0x234
    u8 hdrScrgb = 0;                                // +0x235
    u8 reserved236[0x248 - 0x236] = {};
    u32 state = 0;                                  // +0x248
    u8 stateRequest = 0;                            // +0x24c
    u8 waitMode24d = 0;                             // +0x24d
    u8 reserved24e = 0;
    u8 flags24f = 0;                                // +0x24f
    void* pSubmitHandler = nullptr;                 // +0x250

    void Present();                                 // frame_queue_present / f_8348c9b0
    void ReadGpuTimestamps();                       // f_8348cb20 / f_83b6eb50
    void SubmitPresent();                           // frame_present_submit
    void EndWaitAndGate();                          // frame_end_wait_and_gate
    void WaitPresentAcquire();                      // frame_wait_present_acquire
    void WaitVsync();                               // frame_wait_vsync
};
static_assert(NN_OFFSETOF(DisplayFrame, presentMode) == 0x050);
static_assert(NN_OFFSETOF(DisplayFrame, pFrameDrawCallback) == 0x080);
static_assert(NN_OFFSETOF(DisplayFrame, waitOrderFlag) == 0x0ab);
static_assert(NN_OFFSETOF(DisplayFrame, targetFps) == 0x0fc);
static_assert(NN_OFFSETOF(DisplayFrame, frameStartTick) == 0x108);
static_assert(NN_OFFSETOF(DisplayFrame, maxTick140) == 0x140);
static_assert(NN_OFFSETOF(DisplayFrame, tick148) == 0x148);
static_assert(NN_OFFSETOF(DisplayFrame, deltaTick150) == 0x150);
static_assert(NN_OFFSETOF(DisplayFrame, acquireStartTick) == 0x158);
static_assert(NN_OFFSETOF(DisplayFrame, acquireEndTick) == 0x160);
static_assert(NN_OFFSETOF(DisplayFrame, gateEndTick) == 0x168);
static_assert(NN_OFFSETOF(DisplayFrame, gpuThresholdLow) == 0x170);
static_assert(NN_OFFSETOF(DisplayFrame, gpuThresholdHigh) == 0x178);
static_assert(NN_OFFSETOF(DisplayFrame, pWindow) == 0x180);
static_assert(NN_OFFSETOF(DisplayFrame, pFrameCallback) == 0x188);
static_assert(NN_OFFSETOF(DisplayFrame, pPresentCallback) == 0x190);
static_assert(NN_OFFSETOF(DisplayFrame, vsyncEvent) == 0x1c8);
static_assert(NN_OFFSETOF(DisplayFrame, presentDoneEvent) == 0x1f8);
static_assert(NN_OFFSETOF(DisplayFrame, gpuTime) == 0x220);
static_assert(NN_OFFSETOF(DisplayFrame, waitEventFlag) == 0x228);
static_assert(NN_OFFSETOF(DisplayFrame, isPresented) == 0x229);
static_assert(NN_OFFSETOF(DisplayFrame, vsyncNoClamp) == 0x230);
static_assert(NN_OFFSETOF(DisplayFrame, hdrAllowed) == 0x233);
static_assert(NN_OFFSETOF(DisplayFrame, hdrEnabled) == 0x234);
static_assert(NN_OFFSETOF(DisplayFrame, hdrScrgb) == 0x235);
static_assert(NN_OFFSETOF(DisplayFrame, state) == 0x248);
static_assert(NN_OFFSETOF(DisplayFrame, stateRequest) == 0x24c);
static_assert(NN_OFFSETOF(DisplayFrame, waitMode24d) == 0x24d);
static_assert(NN_OFFSETOF(DisplayFrame, flags24f) == 0x24f);
static_assert(NN_OFFSETOF(DisplayFrame, pSubmitHandler) == 0x250);

}  // namespace agl
