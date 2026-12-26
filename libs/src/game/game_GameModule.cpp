#include "game/game_GameModule.h"

#include "agl/agl_DisplayFrame.h"
#include "game/game_ActorModelCalc.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_SystemTask.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_LightEvent.h"
#include "ounce/ounce_FrameTime.h"
#include "ounce/ounce_WorldFreeze.h"

namespace game {

using engine::HoldGroup;

void LateSwitch::Apply() {
    constexpr u8 kIsAsked = 3;
    if (pTarget != nullptr && (request & kIsAsked) != 0) pTarget->Switch((request & 1) != 0);
    request = 0;
}

/// A display that changed between a fixed and a variable rate takes the module's rate of that kind
void GameModule::FollowDisplay(agl::DisplayFrame& displayFrame) {
    if (wasFreeRunning == displayFrame.vsyncFreeRun) return;
    wasFreeRunning = displayFrame.vsyncFreeRun;
    agl::FrameRateController& controller = displayFrame.rateController;
    if (!NN_UTIL_HAS_ANY(flags, ModuleFlag::FixesRate)) return controller.SetLocked(false);
    if ((controller.isLocked & 1) == 0) controller.isLocked = 1;
    if (displayFrame.vsyncFreeRun != 0) {
        fixedRate = controller.SetRate(fixedRate);
    } else {
        controller.SetInterval(fixedInterval);
    }
}

f32 GameModule::CalcStep(const agl::DisplayFrame& displayFrame) {
    const bool isSuspended = NN_UTIL_HAS_ANY(displayFrame.suspendFlags, agl::DisplayFrameSuspendFlag::Suspended);
    const f32 base = isSuspended ? 30.0f : 60.0f;
    ounce::SetGameClock(&clock);
    return ounce::GetWorldFreeze().Step(base, base / static_cast<f32>(displayFrame.rateController.rate));
}

void GameModule::SignalFrame() { nn::os::SignalLightEvent(const_cast<nn::os::LightEventType*>(&s_pGameFrame->event)); }

void GameModule::BeginFrame(f32 step) {
    clock = nn::os::AtomicRef<u32>(frame).fetch_add(1) == ~0u ? 0.0 : clock + f64{step};
    gsys::FrameTimer& timer = *gsys::s_pFrameTimer;
    gsys::SetFrameStep(&timer, step);
    // (the set was handed on since the last frame's end)
    if (ounce::GetWorldFreeze().IsFrozen()) holds.Hold(HoldGroup::Physics);
    SetPhysicsStep(s_pPhysicsSystem, &holds, timer.stepRatio);
    SetPhysicsRate(s_pPhysicsSystem, &holds, timer.groupScale * timer.groupRates[0].rate);
    TakeHolds(s_pHoldsTaker, &holds);
    nn::os::LockMutex(&mutex);
    s_pModuleListener->OnFrame(&holds);
    nn::os::UnlockMutex(&mutex);
    pStep->seconds = gsys::GetFrameSeconds();
    pStep->step = gsys::GetFrameStep();
}

void GameModule::RunGraph(const JobGraphDesc& desc) {
    BuildJobGraph(pGraphPool, pGraph, &desc);
    RunJobGraph(pGraphPool);
}

/// The set anew, from the requests as they are
void GameModule::CollectHolds() {
    u32 bits[4] = {};
    for (s32 i = 0; i < holdRequestCount; ++i) {
        const HoldRequest& request = pHoldRequests[i];
        if (request.isSet == 0) continue;
        for (s32 word = 0; word < 4; ++word) bits[word] |= request.bits[word];
    }
    for (s32 word = 0; word < 4; ++word) holds.bits[word] = bits[word];
    // (a step of 0 is no pause to Havok: the worlds went on with 1 / step = inf, and the first step after the freeze crashed in the solver)
    if (ounce::GetWorldFreeze().IsFrozen()) holds.Hold(HoldGroup::Physics);
}

void GameModule::Calc() {
    agl::DisplayFrame& displayFrame = *pTaskArg->pFrame;
    FollowDisplay(displayFrame);
    SignalFrame();
    const f32 step = CalcStep(displayFrame);

    nn::os::AtomicRef<ModuleFlag> state(flags);
    const auto clear = [&](ModuleFlag flag) { return state.fetch_and(~flag); };
    const ModuleFlag before = clear(ModuleFlag::IsLogicBuilt);
    const bool isLogicBuilt = NN_UTIL_HAS_ANY(before, ModuleFlag::IsLogicBuilt);
    if (NN_UTIL_HAS_ANY(before, ModuleFlag::LogicLast)) {
        if (!isLogicBuilt) {
            state.fetch_or(ModuleFlag::RunsGraphs);
            BuildJobGraph(pGraphPool, pGraph, pLogic);
        }
        RunJobGraph(pGraphPool);
        clear(ModuleFlag::RunsGraphs);
        s_pLateSwitch->Apply();
        CollectHolds();
        BeginFrame(step);
        state.fetch_or(ModuleFlag::RunsGraphs);
        RunGraph(*pBefore);
        clear(ModuleFlag::RunsGraphs);
    } else {
        if (isLogicBuilt) {
            RunJobGraph(pGraphPool);
            clear(ModuleFlag::RunsGraphs);
            SignalFrame();
        }
        BeginFrame(step);
        state.fetch_or(ModuleFlag::RunsGraphs);
        RunGraph(*pBefore);
        RunGraph(*pLogic);
        clear(ModuleFlag::RunsGraphs);
        s_pLateSwitch->Apply();
        CollectHolds();
    }

    using HeldBy = gsys::SystemTaskHold;
    gsys::s_pSystemTask->heldBy = holds.Holds(HoldGroup::TaskA) || holds.Holds(HoldGroup::TaskB) ? HeldBy::AOrB
                                : holds.Holds(HoldGroup::TaskC)                                   ? HeldBy::C
                                                                                                         : HeldBy::None;
    RunGraph(*pAfter);
}

}  // namespace game
