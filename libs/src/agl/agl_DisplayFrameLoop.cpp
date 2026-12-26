// sead's game framework's frame on the frame object (agl::DisplayFrame's procFrame and its body): the frame's steps in
// the game's order, its ticks and its suspend request (docs/direct/frame-loop.md)
#include "agl/agl_DisplayFrame.h"

#include <atomic>
#include <cmath>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Tick.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/vi/vi_Display.h"
#include "ounce/ounce_FrameTime.h"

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

constexpr f32 kTimeUnits = 60.0f;          // (the controller's times: 60ths of a second)
constexpr s32 kRefreshBase = 60;           // (the fixed rate: 60 / its interval)
constexpr s32 kVrrSlowRate = 40;           // (under VRR the rates from it up are the display's own)
constexpr s32 kVrrSlowFramesFloor = 5;

// A frame's ticks in 60ths of a second, with the margin
f32 FrameTime(s64 ticks, f32 margin) {
    return static_cast<f32>(ticks) * kTimeUnits / static_cast<f32>(TickFrequency()) + margin;
}

// The index past the last of the sorted rates at most the value (0 when there are none)
s32 FindRateEnd(const sead::Buffer<s32>& rates, s32 value) {
    const s32 count = rates.size();
    if (count == 0) return 0;
    s32 low = 0;
    if (count >= 2) {
        s32 high = count - 1;
        do {
            const u32 middle = static_cast<u32>(high + low) >> 1;
            if (rates[static_cast<s32>(middle)] > value) high = static_cast<s32>(middle) - 1;
            else low = static_cast<s32>(middle) + 1;
        } while (low < high);
    }
    return rates[low] <= value ? low + 1 : low;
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

void DisplayFrame::UpdateRefreshRate() {
    if (nn::vi::QueryDisplayCurrentRefreshRate(&refreshRate, &vsyncFreeRun, pDisplay) != 0) {
        vsyncFreeRun = 0;
        refreshRate = kDefaultRefreshRate;
    }
}

void DisplayFrame::RunFrame() {
    UpdateRefreshRate();
    if (nn::vi::QueryDisplayVrrSupported(&vrrSupported, pDisplay) != 0) vrrSupported = 0;
    UpdateFrameRate();
    // (the host's step in place of the quotient: the frame's seconds above a 60 cap, 0 while the world is frozen)
    s_GlobalStep = engine::GlobalStep(kStepBase, kStepBase / static_cast<f32>(rateController.rate));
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
    ounce::SetDisplayFrame(*this);
    callbackTicks = nn::os::GetSystemTick() - frameStartTick;   // (the frame's CPU time until its end wait)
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

void DisplayFrame::UpdateFrameRateOwn() {
    if ((suspendFlags & DisplayFrameSuspendFlag::Both) == DisplayFrameSuspendFlag::Suspended) return;
    if (vrrSupported == 1 && (vrrEnabled & 1) != 0) rateController.UpdateVariable(*this);
    else rateController.UpdateFixed(*this);
}

s32 DisplayFrame::GetSlowFramesFloor(s32 rate) const {
    if (vrrEnabled == 1 && (vrrSupported & 1) != 0 && rate < kVrrSlowRate && targetFps >= kVrrSlowRate) {
        return kVrrSlowFramesFloor;
    }
    return 0;
}

bool DisplayFrame::RequestRefreshRate(s32* pOut, s32 rate) {
    if (rate <= 0) {
        if (pOut != nullptr) *pOut = 1;
        return false;
    }
    // DEVIATION(frame-pace-rate): the game's rates end at 60, the frames' pace does not
    rate = ounce::FrameTime::GetLimit(rate, ounce::GetPace());
    if (vrrEnabled == 1 && rate >= kVrrSlowRate && (vrrSupported & 1) != 0) {
        nn::vi::SetDisplayVrrCapability(pDisplay, true);
        targetFps = rate;
        nn::vi::SetLayerExtendedSwapInterval(pLayer, 1, rate);
        UpdateRefreshRate();
        return true;
    }
    const s32 interval = kRefreshBase / rate;
    if (interval * rate != kRefreshBase) {
        if (pOut != nullptr) *pOut = kRefreshBase / static_cast<s32>(std::ceil(static_cast<f32>(kRefreshBase) / static_cast<f32>(rate)));
        return false;
    }
    nn::vi::SetDisplayVrrCapability(pDisplay, false);
    nn::vi::ClearLayerExtendedSwapInterval(pLayer);
    pWindow->SetPresentInterval(static_cast<u8>(interval));
    targetFps = kRefreshBase / interval;
    UpdateRefreshRate();
    return true;
}

void DisplayFrame::SetPresentInterval(s32 interval) {
    pWindow->SetPresentInterval(static_cast<u8>(interval));
    targetFps = static_cast<s32>(interval != 0 ? static_cast<u32>(kRefreshBase) / static_cast<u32>(interval)
                                               : static_cast<u32>(kRefreshBase));
}

void FrameRateController::UpdateVariable(DisplayFrame& frame) {
    s32 newRate = rate;
    if ((isLocked & 1) == 0 && frame.maxFrameTicks > 0) {
        const f32 cpuTime = FrameTime(frame.callbackTicks, variableCpuMargin);
        const f32 gpuTime = FrameTime(frame.gpuElapsedTicks, variableGpuMargin);
        const s32 fits = static_cast<s32>(kTimeUnits / (cpuTime > gpuTime ? cpuTime : gpuTime));
        const s32 target = minRate > fits ? minRate : (fits < maxRate ? fits : maxRate);

        // Slower after the slow frames: the step below the target, the one above it to come back to
        if (target < newRate) {
            s32 lower = 0;
            s32 upper = 0;
            if (rates.data() == nullptr) {
                lower = FloorRate(target);
                upper = lower + rateStep < maxRate ? lower + rateStep : maxRate;
            } else {
                const s32 end = FindRateEnd(rates, target);
                const s32 last = rates.size() - 1;
                lower = rates.get(end - 1);
                upper = rates.get(end < last ? end : last);
            }
            const s32 floor = frame.GetSlowFramesFloor(lower);
            const s32 slowFrames = variableSlowFrames > floor ? variableSlowFrames : floor;
            if (slowCount < slowFrames) {
                slowCount = slowCount + 1;
            } else {
                slowCount = 0;
                nextRate = upper;
                newRate = lower;
                cooldown = variableCooldown;
            }
        } else {
            slowCount = 0;
        }

        // Faster a step at a time, cooldown frames apart, unless an observer keeps the rate
        if (cooldown != 0) {
            if (cooldown >= 1 && target >= nextRate) cooldown = cooldown - 1;
        } else if (nextRate > rate && NotifyChange(true)) {
            const s32 next = nextRate;
            if (next < maxRate) {
                cooldown = variableCooldown;
                nextRate = GetNextRate(next);
            }
            newRate = next;
        }
        rate = newRate;
    }
    ApplyRate(frame);
}

void FrameRateController::UpdateFixed(DisplayFrame& frame) {
    if ((isLocked & 1) == 0 && frame.maxFrameTicks >= 1) {
        const f32 cpuTime = FrameTime(frame.callbackTicks, fixedCpuMargin);
        const f32 gpuTime = FrameTime(frame.gpuElapsedTicks, fixedGpuMargin);
        const s32 needed = static_cast<s32>(cpuTime > gpuTime ? cpuTime : gpuTime) + 1;
        const s32 target = needed < minInterval ? minInterval : (needed < maxInterval ? needed : maxInterval);

        // Longer after the slow frames, the interval below it to come back to
        const s32 current = interval;
        s32 newInterval = current;
        if (target > current) {
            if (slowCount < fixedSlowFrames) {
                slowCount = slowCount + 1;
            } else {
                slowCount = 0;
                newInterval = target;
                cooldown = fixedCooldown;
                nextInterval = target - 1 > minInterval ? target - 1 : minInterval;
            }
        } else {
            slowCount = 0;
        }

        // Shorter an interval at a time, cooldown frames apart, unless an observer keeps it
        if (cooldown != 0) {
            if (target < newInterval && cooldown >= 1) cooldown = cooldown - 1;
        } else if (nextInterval < current && NotifyChange(false)) {
            const s32 next = nextInterval;
            if (next > minInterval) {
                cooldown = fixedCooldown;
                nextInterval = next - 1;
            }
            newInterval = next;
        }

        interval = newInterval;
        s32 newRate = nn::util::DivideOrZero(kRefreshBase, newInterval);
        rate = newRate;
        if (newRate < maxRate) newRate = GetNextRate(newRate);
        nextRate = newRate;
    }
    ApplyRate(frame);
    frame.SetPresentInterval(interval);
}

void FrameRateController::SetLocked(bool isOn) {
    if (isLocked == static_cast<u8>(isOn)) return;
    isLocked = static_cast<u8>(isOn);
    if (isOn) return;
    if (minInterval < interval) {
        nextInterval = interval - 1;
        cooldown = fixedCooldown;
    }
    if (rate < maxRate) {
        nextRate = GetNextRate(rate);
        cooldown = fixedCooldown;
    }
}

void FrameRateController::SetInterval(s32 newInterval) {
    constexpr s32 kDisplayRate = 60;
    interval = nextInterval = newInterval;
    slowCount = cooldown = 0;
    rate = nextRate = newInterval != 0 ? kDisplayRate / newInterval : 0;
}

s32 FrameRateController::SetRate(s32 value) {
    rate = nextRate = FloorRate(value < minRate ? minRate : value < maxRate ? value : maxRate);
    slowCount = cooldown = 0;
    return rate;
}

s32 FrameRateController::GetNextRate(s32 current) const {
    if (rates.data() == nullptr) return current + rateStep < maxRate ? current + rateStep : maxRate;
    return rates.get(FindRateEnd(rates, current));
}

void FrameRateController::ApplyRate(DisplayFrame& frame) {
    s32 asked = rate;
    s32 given = 0;
    while (!frame.RequestRefreshRate(&given, asked) && given >= minRate) asked = FloorRate(given);
    rate = asked;
}

s32 FrameRateController::FloorRate(s32 value) const {
    if (rates.data() == nullptr) return minRate + nn::util::DivideOrZero(value - minRate, rateStep) * rateStep;
    return rates.get(FindRateEnd(rates, value) - 1);
}

bool FrameRateController::NotifyChange(bool isVariable) {
    FrameRateChange change;
    change.nextInterval = nextInterval;
    change.interval = interval;
    change.nextRate = nextRate;
    change.rate = rate;
    change.pController = this;
    change.isCancelled = 0;
    change.isVariable = isVariable ? 1 : 0;
    // (each node's next read before its observer is told)
    for (sead::ListNode* pNode : observers.robust()) {
        static_cast<sead::TListNode<FrameRateObserver*>*>(pNode)->data->callback.Invoke(&change);
    }
    return (change.isCancelled & 1) == 0;
}

}  // namespace agl
