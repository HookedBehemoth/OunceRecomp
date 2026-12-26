#include "gsys/gsys_WorldMgr.h"

#include "gsys/gsys_Env.h"
#include "host/host_Log.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_MinMax.h"
#include "ounce/ounce_WorldFreeze.h"

namespace gsys {

namespace {

/// The longest name; a longer one counts as empty
constexpr s32 kNameLengthMax = 0x400000;

s32 GetNameLength(const char* pName) {
    s32 length = 0;
    while (pName[length] != '\0') {
        if (length == kNameLengthMax) return 0;
        ++length;
    }
    return length;
}

/// Whether the world is of the first type (its parameter is held while it is read)
bool IsOfFirstType(GameBancParamResource* pResource) {
    if (pResource == nullptr) return false;
    nn::os::AtomicRef<u32>(pResource->refCount).fetch_add(1, nn::os::MemoryOrder_Relaxed);
    const bool isFirst = reinterpret_cast<const WorldParam*>(pResource->pParam)->WorldType() == 0;
    ReleaseStageResource(pResource, s_pReleaseQueue);
    return isFirst;
}

}  // namespace

void WorldTimeEvents::PassNext(s32 time) {
    nn::os::LockMutex(&mutex);
    if (next < count) {
        ppEvents[next]->Pass(time);
        ++next;
    } else {
        next = 0;
    }
    nn::os::UnlockMutex(&mutex);
}

void WorldMgr::Update(const WorldMgrFrame& frame) {
    ounce::WorldFreeze& freeze = ounce::GetWorldFreeze();
    if (freeze.TakeWorldReset()) {
        const s32 before = pClock->time;
        freeze.SetResetting(true);
        Step(frame, 0.0f);   // (no time passes in it)
        freeze.SetResetting(false);
        host::Log("freeze early: the WorldMgr's one update, a reset: time of day %d s (%d before), EV %.6f", pClock->time, before, static_cast<double>(pWorld->env.exposure));
    } else if (!freeze.HoldsWorld()) {
        Step(frame, stepScale);
    }
}

void WorldMgr::Step(const WorldMgrFrame& frame, f32 scale) {
    pTimeEvents->TakeChanges();
    if (!nn::os::TryLockMutex(&mutex)) return;
    request = nextRequest;
    nextRequest = WorldMgrRequest::None;
    pStageWorldName[stageWorldNameSize - 1] = '\0';
    const bool isEventsWorld = SelectWorldParam(pStageWorldName);
    const bool isFirstType = IsOfFirstType(pParam);
    if (!NN_UTIL_HAS_ANY(flags, WorldMgrFlag::HasStarted) && NN_UTIL_HAS_ANY(flags, WorldMgrFlag::HasNewWorld) &&
        (isFirstType || NN_UTIL_HAS_ANY(flags, WorldMgrFlag::StartsAnyType))) {
        StartNewWorld(isEventsWorld);
    }
    if (frame.pHolds->Holds(engine::HoldGroup::WorldApplied)) LoseApplied();
    if (NN_UTIL_HAS_ANY(request, WorldMgrRequest::IgnoresHold) || !frame.pHolds->Holds(engine::HoldGroup::World)) {
        const WorldEnvOverride& override = TakeOverride();
        StepClock(override, frame.frames * scale);

        const bool isTimeSet = NN_UTIL_HAS_ANY(pClock->flags, WorldClockFlag::TimeSet | WorldClockFlag::TimeWasSet);
        WorldFrame windFrame = MakeWorldFrame(frame.frames);
        if (isTimeSet) windFrame.isReset = 1;
        pWorld->UpdateWind(windFrame, override);
        if (NN_UTIL_HAS_ANY(pClock->flags, WorldClockFlag::TimePassed | WorldClockFlag::TimeHadPassed)) {
            pWorld->OnTimePassed();
            if (s_pWorldTimeListeners != nullptr) s_pWorldTimeListeners->OnTimePassed();
        }
        WorldFrame envFrame = MakeWorldFrame(frame.frames);
        envFrame.isTimeSet = isTimeSet;
        pWorld->UpdateEnv(envFrame, override);
        if (NN_UTIL_HAS_ANY(flags, WorldMgrFlag::AppliesToScene)) pWorld->Apply(override);
        pTimeEvents->PassNext(pClock->GetTime());
    }
    nn::os::UnlockMutex(&mutex);
}

void WorldMgr::StartNewWorld(bool isEventsWorld) {
    if (pWorld->pParam != nullptr && pWorld->pParam->pParam != nullptr && pWorld->pParam->pParam->WorldType() != 0) {
        pClock->flags = pClock->flags & ~WorldClockFlag::OfFirstType;
    }
    pWorld->Start(isEventsWorld);
    request = request | WorldMgrRequest::ResetsWorld | WorldMgrRequest::IgnoresHold | WorldMgrRequest::Started;
    flags = flags | WorldMgrFlag::HasStarted;
}

void WorldMgr::LoseApplied() {
    request = request | WorldMgrRequest::ResetsWorld | WorldMgrRequest::IgnoresHold | WorldMgrRequest::Lost;
    pWorld->env.ForgetApplied();
    pWorld->OnAppliedLost();
    s_pFoliageModule->flags = s_pFoliageModule->flags | FoliageModuleFlag::WorldLost;
}

/// What the game wrote since the last frame. It writes the other one from here on, which begins as a copy without what was asked for
/// one frame
const WorldEnvOverride& WorldMgr::TakeOverride() {
    nn::os::LockMutex(&overrideMutex);
    const u32 taken = overrideIndex;
    overrideIndex = 1 - taken;
    const WorldEnvOverride& override = overrides[taken < 2 ? taken : 0];
    WorldEnvOverride& nextOverride = overrides[overrideIndex < 2 ? overrideIndex : 0];
    nextOverride = override;
    nextOverride.flags = nextOverride.flags & ~WorldEnvOverrideFlag::ForOneFrame;
    nn::os::UnlockMutex(&overrideMutex);
    return override;
}

void WorldMgr::StepClock(const WorldEnvOverride& override, f32 step) {
    flags = flags & ~(WorldMgrFlag::HasGivenPosition | WorldMgrFlag::TimeStands);
    if (NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::HasPosition)) flags = flags | WorldMgrFlag::HasGivenPosition;
    frames = step;
    WorldClock::Steps steps;
    steps.world = timeScale * step;
    const bool stands = NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::TimeStands) || NN_UTIL_HAS_ANY(flags, WorldMgrFlag::HoldsTime);
    steps.time = stands ? 0.0f : steps.world;
    timeFrames = steps.time;
    if (steps.time <= 0.0f) flags = flags | WorldMgrFlag::TimeStands;
    pClock->Update(steps, override);
    if (event.startHour >= 0) {
        pClock->SetTime(event.startHour * 3600, false, -1);
        flags = flags | WorldMgrFlag::HoldsTime;
        event.startHour = -1;
    }
}

WorldFrame WorldMgr::MakeWorldFrame(f32 step) const {
    WorldFrame frame;
    const bool isOther = NN_UTIL_HAS_ANY(flags, WorldMgrFlag::HasOtherPosition) && !NN_UTIL_HAS_ANY(flags, WorldMgrFlag::HasGivenPosition);
    frame.position = isOther ? otherPosition : playerPosition;
    frame.playerPosition = playerPosition;
    if (!isOther) frame.velocity = playerVelocity;
    frame.frames = frames;
    frame.timeFrames = timeFrames;
    frame.step = step;
    frame.windStep = step;
    frame.clockCount = pClock->count;
    frame.pEvent = &event;
    frame.passedFlag = NN_UTIL_HAS_ANY(flags, WorldMgrFlag::PassedToWorld);
    frame.isReset = NN_UTIL_HAS_ANY(flags, WorldMgrFlag::ResetsWorld) || NN_UTIL_HAS_ANY(request, WorldMgrRequest::ResetsWorld);
    return frame;
}

void WorldMgr::SetStageWorldName(const char* pName) {
    if (pStageWorldName == pName) return;
    const s32 length = nn::util::Min(GetNameLength(pName), stageWorldNameSize - 1);
    nn::util::CopyMemory(pStageWorldName, pName, static_cast<usize>(length));
    pStageWorldName[length] = '\0';
}

void WorldMgr::SelectStageWorld(const GameBancParamResource* const& stage) {
    nn::os::LockMutex(&mutex);
    pStageWorldName[0] = '\0';
    const char* pName = stage->pParam->WorldMgrName();
    if (pName[0] != '\0') {
        SetStageWorldName(pName);
        SelectWorldParam(pName);
    } else {
        ResourceNameBuffer resourceName;   // (read and not used)
        GetResourceName(*stage, resourceName);
        nn::os::LockMutex(&mutex);
        event.paletteSet = -1;
        ReloadEvent(event);
        isDefaultWorld = 1;
        pStageWorldName[0] = '\0';
        SelectWorldParam(DefaultWorldName);
        nn::os::UnlockMutex(&mutex);
    }
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
