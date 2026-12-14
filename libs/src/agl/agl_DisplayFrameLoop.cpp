// sead's game framework's frame on the frame object (agl::DisplayFrame's procFrame and its body): the frame's steps in
// the game's order, its ticks and its suspend request (docs/direct/frame-loop.md)
#include "agl/agl_DisplayFrame.h"

#include <atomic>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Tick.h"
#include "nn/vi/vi_Display.h"

namespace agl {

namespace {

constexpr f32 kStepBase = 60.0f;          // (the global step: 60 / the game's rate)
constexpr s32 kDefaultRefreshRate = 60;   // (a display whose rate the query cannot give)

// The tick frequency's static, as the game's frame body makes it in two uses whose values the code drops: once each
// time, only the first making it
void MakeTickFrequency() {
    const u8 guard = std::atomic_ref<u8>(*reinterpret_cast<u8*>(&s_TickFrequencyGuard)).load(std::memory_order_acquire);
    if ((guard & 1) == 0 && engine::cxa_guard_acquire(&s_TickFrequencyGuard) != 0) {
        s_TickFrequency = nn::os::GetSystemTickFrequency();
        engine::cxa_guard_release(&s_TickFrequencyGuard);
    }
}

// The tick frequency, its static made at the first use (the game's tick_frequency)
s64 TickFrequency() {
    MakeTickFrequency();
    return s_TickFrequency;
}

}  // namespace

void DisplayFrame::RunGame() {
    WaitStartup();
    frameStartTick = nn::os::GetSystemTick();
    MainLoop();
}

void DisplayFrame::WaitStartupTasks() {
    for (;;) {
        GetGraphicsDevice().LockDrawContext();
        pTaskMgr->StepStartup();
        pTaskMgr->BeforeFrame();
        GetGraphicsDevice().UnlockDrawContext();
        if (pTaskMgr->pRootTask != nullptr || presentMode != PresentMode::None) break;
        nn::os::SleepThread(nn::os::ConvertToTimeSpan(TickFrequency() / 100));   // (sead's Thread::sleep: 10 ms)
    }
    pMethodTreeMgr->PauseAll(false);
    if (presentMode == PresentMode::None) presentMode = PresentMode::Starting;
}

void DisplayFrame::RunFrame() {
    if (nn::vi::QueryDisplayCurrentRefreshRate(&refreshRate, &vsyncFreeRun, pDisplay) != 0) {
        vsyncFreeRun = 0;
        refreshRate = kDefaultRefreshRate;
    }
    if (nn::vi::QueryDisplayVrrSupported(&vrrSupported, pDisplay) != 0) vrrSupported = 0;
    UpdateFrameRate();
    // (the host's step in place of the quotient: the frame's seconds above a 60 cap, 0 while the world is frozen)
    s_GlobalStep = engine::GlobalStep(kStepBase, kStepBase / static_cast<f32>(frameRate));
    HandleAppMessages(appMessages);
    RunFrameBody();
}

void DisplayFrame::RunFrameBody() {
    const u64 meter = s_FrameMeter;
    if ((suspendFlags & DisplayFrameSuspendFlag::Both) != DisplayFrameSuspendFlag::Suspended && presentMode == PresentMode::Starting) presentMode = PresentMode::Window;
    if (hdrEnabled == 1) {
        u32 format = 0;
        nn::vi::QueryDisplayHdrStatus(&hdrAllowed, &format, &hdrMaxNits, pDisplay);
        hdrNits = hdrMaxNits < hdrMaxNitsLimit ? hdrMaxNits : hdrMaxNitsLimit;
        u16 paperWhite = 0;
        nn::vi::QueryDisplayHdrPaperWhite(&paperWhite, pDisplay);
        hdrPaperWhite = paperWhite;
        hdrPaperWhiteScaled = static_cast<u16>(static_cast<s32>(hdrPaperWhiteScale * static_cast<f32>(paperWhite)));
    } else {
        hdrAllowed = 0;
    }

    pTaskMgr->BeforeFrame();
    ProcCalc();
    ProcReset();
    WaitPresentAcquire();
    ProcDraw();
    callbackTicks = engine::FrameEndTick(this) - frameStartTick;   // (the frame's CPU time until its end wait)
    EndWaitAndGate();

    const s64 endTick = nn::os::GetSystemTick();
    if (!NN_UTIL_HAS_ALL(suspendFlags, DisplayFrameSuspendFlag::Both)) {
        if (meter != 0) {
            const u8 isLate = endTick - frameStartTick < frameTicksLimit ? 0 : lateFlag;
            if ((isLate & 1) == 0 && (vsyncFreeRun & 1) == 0) {
                MakeTickFrequency();
                MakeTickFrequency();
            }
        }
        frameTicks = nn::os::GetSystemTick() - frameStartTick;
        frameStartTick = nn::os::GetSystemTick();
    }

    switch (suspendRequest) {
    case SuspendRequest::Resume:
        if (NN_UTIL_HAS_ANY(suspendFlags, DisplayFrameSuspendFlag::Suspended)) {
            suspendFlags = suspendFlags & ~DisplayFrameSuspendFlag::Both;
            suspendRequest = SuspendRequest::None;
            return;
        }
        suspendRequest = SuspendRequest::None;
        break;
    case SuspendRequest::None:
        break;
    case SuspendRequest::Suspend:
        if (!NN_UTIL_HAS_ANY(suspendFlags, DisplayFrameSuspendFlag::Suspended)) {
            suspendFlags = suspendFlags | DisplayFrameSuspendFlag::Both;
            suspendRequest = SuspendRequest::None;
            return;
        }
        suspendRequest = SuspendRequest::None;
        break;
    default:
        suspendRequest = SuspendRequest::None;
        break;
    }
    if (NN_UTIL_HAS_ANY(suspendFlags, DisplayFrameSuspendFlag::Suspended)) {
        suspendFlags = suspendFlags ^ DisplayFrameSuspendFlag::SkipsFrame;
    }
}

}  // namespace agl
