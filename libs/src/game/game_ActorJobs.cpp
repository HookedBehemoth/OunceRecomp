#include "game/game_ActorJobs.h"

#include "game/game_ActorJudge.h"
#include "game/game_ActorModelCalc.h"
#include "game/game_ActorPost.h"
#include "game/game_ActorRandom.h"
#include "game/game_ProcLink.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"

namespace game {

namespace {

/// ActorFadeOwner::flags464: the steps it goes without
enum NoStep : u32 {
    NoStep_PreCalc = 1u << 2,
    NoStep_Calc = 1u << 3,
    NoStep_PostCalc = 1u << 4,
    NoStep_LateCalc = 1u << 5,
};
/// ActorFadeOwner::flags518: the steps it has had
enum Ran : u8 {
    Ran_PreCalc = 1u << 0,
    Ran_Calc = 1u << 1,
    Ran_PostCalc = 1u << 2,
    Ran_LateCalc = 1u << 3,
};
constexpr u8 AskedToSleep = 1u << 0;   // flags519
constexpr u8 HasBodyStart = 1u << 1;

/// ActorFadeOwner::request: what its presence is not looked at for
constexpr u32 RequestLeavesPresence = 0xc00;
constexpr u32 RequestLeavesMark = 0x3c0;

constexpr s32 KindFar = 3;    // of a request to sleep or to go away: too far from what it is measured from
constexpr s32 KindUnit = 6;   // of one to go away: the part of the map it belongs to leaves

Proc& AsProc(ActorFadeOwner& actor) { return reinterpret_cast<Proc&>(actor); }

ActorCalcArgs MakeArgs(const ActorCalcArgs& frame, f32 rate, engine::TaskContext* pContext) {
    return {rate * frame.altStep, rate * frame.rate, frame.pFlags, pContext};
}

bool IsStopped(const ActorFadeOwner& actor, const ActorCalcFlags& flags) {
    return flags.Test(actor.pauseFlag) || flags.Test(actor.stopFlag);
}

/// Whether a model unit keeps the actor from its step before the calc
bool IsPreCalcHeld(const ActorFadeOwner& actor) {
    const ActorFadeModelHolder* pHolder = actor.pModelHolder;
    if (pHolder == nullptr) return false;
    return (pHolder->pUnitA != nullptr && nn::util::HasAny(pHolder->pUnitA->flags, ActorUnitFlag::LodHeld)) ||
           (pHolder->pUnitB != nullptr && nn::util::HasAny(pHolder->pUnitB->flags, ActorUnitBFlag::NoPreCalc));
}

void SetStamp(ActorFadeOwner& actor, u32 frame, bool isMarked) {
    actor.stamp.Set(frame, isMarked);
    if (ActorSlotStamp* pStamp = actor.pSlot->pStamp) pStamp->stamp.Set(frame, isMarked);
}

/// Whether the actor stands where it was placed, turned as it was
bool IsAtStart(const ActorFadeOwner& actor) {
    constexpr f32 MaxDistance2 = 0.01f;
    constexpr f32 MinCosine = 0.9848078f;   // 10 degrees
    const nn::util::Float3* pStart = &actor.startPosition;
    if ((actor.flags519 & HasBodyStart) != 0 && actor.pModelHolder != nullptr) {
        const ActorBodyOwner* pBody = actor.pModelHolder->pBodyOwner;
        if (pBody != nullptr && pBody->pBodies != nullptr && pBody->pBodies->pStart != nullptr) pStart = &pBody->pBodies->pStart->position;
    }
    const f32 x = pStart->x - actor.position.x;
    const f32 y = pStart->y - actor.position.y;
    const f32 z = pStart->z - actor.position.z;
    if (nn::util::math::fma(z, z, nn::util::math::fma(y, y, x * x)) > MaxDistance2) return false;
    const f32 cosine = nn::util::math::fma(actor.rotation[2].x, actor.startRotation[2].x,
                                           nn::util::math::fma(actor.rotation[1].x, actor.startRotation[1].x,
                                                               actor.rotation[0].x * actor.startRotation[0].x));
    return !(cosine < MinCosine);
}

/// Whether the part of the map the actor was placed with leaves
bool IsStageUnitLeaving(const ActorFadeOwner& actor) {
    const u32 id = actor.pSlot->stageUnitId;
    if (id == ActorSlot::NoUnit || id == ActorSlot::NoUnit2) return false;
    using Unit = gsys::StageParamOwner::Unit;
    const Unit* pUnit = gsys::s_pStageOwner->FindUnit(id);
    return pUnit != nullptr && (pUnit->flags & Unit::StateMask) == Unit::State_Leaving;
}

}  // namespace

void RequestActorSleep(ActorFadeOwner& actor) {
    s32 kind = 0;
    if (!actor.GetRequestB(&kind)) return;
    if (kind == KindFar) actor.flags519 |= AskedToSleep;
    if (!nn::util::HasAny(actor.stateFlags, ActorStateFlag::Sleeping) && actor.IsAwake() && actor.state == ActorState::Active &&
        (actor.flags464 & NoStep_LateCalc) == 0) {
        RequestActorD(actor, kind);
    } else {
        RequestActorB(actor, kind);
    }
}

void UpdateActorStamp(ActorFadeOwner& actor) {
    const u32 frame = s_pGameFrame->frame;
    const bool canMark = (actor.request & RequestLeavesMark) == 0 && s_pActorWatchers != nullptr;
    SetStamp(actor, frame, canMark && actor.IsStampMarked());
}

bool UpdateActorPresence(ActorFadeOwner& actor) {
    constexpr u32 IsLookedAt = 1u << 16;   // flags4a8
    constexpr u32 NoSecondLook = 1u << 20;
    const bool isFirst = (nn::os::AtomicRef<u32>(actor.flags4a8).fetch_or(IsLookedAt) & IsLookedAt) == 0;
    if (isFirst && IsStageUnitLeaving(actor) && RequestActorA(actor, KindUnit)) return true;
    if ((actor.flags4a8 & NoSecondLook) == 0 && (actor.request & RequestLeavesPresence) == 0) UpdateActorStamp(actor);

    s32 kind = 0;
    if (!actor.GetRequestA(&kind)) return false;
    if (kind == KindFar && IsAtStart(actor) && (actor.pSlot->stateFlags & ActorSlotState::CollectMask) == ActorSlotState::CollectValue) {
        return RequestActorA(actor, kind);   // (its pre-actor takes its place)
    }
    return RequestActorAUnused(actor, kind);
}

ActorJobNode* ActorJobList::Take() {
    nn::os::AtomicRef<ActorJobNode*> next(pNext);
    ActorJobNode* pNode = next.load(nn::os::MemoryOrder_Relaxed);
    do {
        if (pNode == nullptr) return nullptr;
    } while (!next.compare_exchange_weak(pNode, pNode->pNext != pEnd ? pNode->pNext : nullptr));
    return pNode;
}

void RunActorJobs(ActorJobList& list, engine::TaskContext* pContext) {
    for (s32 i = 0; i < list.count; ++i) {
        const ActorJobNode* pNode = list.Take();
        if (pNode == nullptr) return;
        ActorJob& job = *pNode->pJob;
        if (!job.IsDue(list.frame)) {
            job.unk10 = -1;
            job.flags &= ~ActorJobFlag::Due;
            continue;
        }
        job.flags |= ActorJobFlag::Due;
        job.Run(pContext);
    }
}

void ActorFrameStamp::Set(u32 frame, bool isMarked) {
    constexpr u64 FrameMask = 0xffff;
    constexpr u64 KeptMask = 0xffff0000;
    constexpr u64 WasMarked = u64{1} << 32;
    constexpr u64 Marked = u64{1} << 33;
    nn::os::AtomicRef<u64> stamp(bits);
    u64 old = stamp.load(nn::os::MemoryOrder_Relaxed);
    u64 next = 0;
    do {
        if (((old ^ frame) & FrameMask) == 0) {
            next = isMarked ? old : old & ~Marked;
        } else {
            next = (old & KeptMask) | (frame & FrameMask) | (isMarked ? Marked : 0) | (old >> 1 & WasMarked);
        }
    } while (!stamp.compare_exchange_weak(old, next));
}

void RunActorPreCalc(ActorJob& job, engine::TaskContext* pContext) {
    ActorFadeOwner& actor = *job.pActor;
    ActorCalcArgs args = MakeArgs(*job.pArgs, 1.0f, pContext);
    const ProcJobScope running(AsProc(actor));
    const ActorRandomScope prepareRandom(actor, 0x190);
    actor.PrepareCalc(args);
    if (IsPreCalcHeld(actor)) return;
    RequestActorSleep(actor);
    if ((actor.flags464 & NoStep_PreCalc) != 0 || IsStopped(actor, *args.pFlags)) return;
    const gsys::TimeGroupScope group(actor.GetTimeGroup());
    actor.timeRate = group.GetRate();
    {
        const ActorRandomScope random(actor, 0x198);
        actor.PreCalc(MakeArgs(args, group.GetRate(), args.pContext));
    }
    actor.flags518 |= Ran_PreCalc;
}

void RunActorCalc(ActorJob& job, engine::TaskContext* pContext) {
    constexpr u32 SkippedClears = 1u << 4 | 1u << 6;   // flags4a8
    ActorFadeOwner& actor = *job.pActor;
    const ActorCalcArgs& args = *job.pArgs;
    const ProcJobScope running(AsProc(actor));
    const ActorRandomScope presenceRandom(actor, ActorRandomScope::Step_Calc);
    if ((actor.flags464 & NoStep_Calc) != 0) {
        if (actor.pSlot->pStamp != nullptr) SetStamp(actor, s_pGameFrame->frame, false);
        actor.OnCalcSkipped();
        nn::os::AtomicRef<u32>(actor.flags4a8).fetch_and(~SkippedClears);
        return;
    }
    if (args.pFlags->Test(actor.pauseFlag)) {
        if ((actor.request & RequestLeavesPresence) == 0) UpdateActorStamp(actor);
        UpdateActorPresence(actor);
        return;
    }
    if (args.pFlags->Test(actor.stopFlag)) return;
    const gsys::TimeGroupScope group(actor.GetTimeGroup());
    actor.timeRate = group.GetRate();
    {
        const ActorRandomScope random(actor, 0x1a0);
        actor.Calc(MakeArgs(args, group.GetRate(), pContext));
    }
    actor.flags518 |= Ran_Calc;
}

void RunActorPostCalc(ActorJob& job, engine::TaskContext* pContext) {
    ActorFadeOwner& actor = *job.pActor;
    const ActorCalcArgs& args = *job.pArgs;
    const ProcJobScope running(AsProc(actor));
    if ((actor.flags464 & NoStep_PostCalc) != 0 || IsStopped(actor, *args.pFlags)) return;
    const gsys::TimeGroupScope group(actor.GetTimeGroup());
    actor.timeRate = group.GetRate();
    {
        const ActorRandomScope random(actor, 0x1a8);
        actor.PostCalc(MakeArgs(args, group.GetRate(), pContext));
    }
    actor.flags518 |= Ran_PostCalc;
}

void RunActorLateCalc(ActorJob& job, engine::TaskContext* pContext) {
    ActorFadeOwner& actor = *job.pActor;
    const ActorCalcArgs args = MakeArgs(*job.pArgs, 1.0f, pContext);
    const auto calcBetween = [&] {
        if (!actor.IsAnyJobSkipped() || args.pFlags->Test(actor.stopFlag)) return;
        const ActorRandomScope random(actor, 0x1c0);
        actor.CalcBetween(args);
    };
    const ProcJobScope running(AsProc(actor));
    if ((actor.flags464 & NoStep_LateCalc) != 0) {
        calcBetween();
        return;
    }
    const gsys::TimeGroupScope group(actor.GetTimeGroup());
    actor.timeRate = group.GetRate();
    {
        const ActorRandomScope random(actor, ActorRandomScope::Step_LateCalc);
        actor.LateCalc(MakeArgs(args, group.GetRate(), pContext));
    }
    calcBetween();
    actor.flags518 |= Ran_LateCalc;
}

}  // namespace game
