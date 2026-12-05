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
    u8 reserved0ac[0x108 - 0x0ac] = {};
    s64 frameStartTick = 0;                         // +0x108
    u8 reserved110[0x140 - 0x110] = {};
    s64 maxTick140 = 0;                             // +0x140
    s64 tick148 = 0;                                // +0x148
    s64 deltaTick150 = 0;                           // +0x150
    u8 reserved158[0x180 - 0x158] = {};
    BlitWindow* pWindow = nullptr;                  // +0x180
    u8 reserved188[0x190 - 0x188] = {};
    void (*pPresentCallback)() = nullptr;           // +0x190
    u8 reserved198[0x228 - 0x198] = {};
    u8 waitEventFlag = 0;                           // +0x228
    u8 isPresented = 0;                             // +0x229

    void Present();                                 // frame_queue_present / f_8348c9b0
    void ReadGpuTimestamps();                       // f_8348cb20 / f_83b6eb50
};
static_assert(NN_OFFSETOF(DisplayFrame, presentMode) == 0x050);
static_assert(NN_OFFSETOF(DisplayFrame, pFrameDrawCallback) == 0x080);
static_assert(NN_OFFSETOF(DisplayFrame, waitOrderFlag) == 0x0ab);
static_assert(NN_OFFSETOF(DisplayFrame, frameStartTick) == 0x108);
static_assert(NN_OFFSETOF(DisplayFrame, maxTick140) == 0x140);
static_assert(NN_OFFSETOF(DisplayFrame, tick148) == 0x148);
static_assert(NN_OFFSETOF(DisplayFrame, deltaTick150) == 0x150);
static_assert(NN_OFFSETOF(DisplayFrame, pWindow) == 0x180);
static_assert(NN_OFFSETOF(DisplayFrame, pPresentCallback) == 0x190);
static_assert(NN_OFFSETOF(DisplayFrame, waitEventFlag) == 0x228);
static_assert(NN_OFFSETOF(DisplayFrame, isPresented) == 0x229);

}  // namespace agl

