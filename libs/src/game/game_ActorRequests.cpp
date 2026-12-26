// What an actor is asked for from outside: its requests, its events, its model's shown state
#include <cstring>

#include "engine/engine_Calls.h"
#include "game/game_ActorJudge.h"
#include "game/game_ActorModelCalc.h"
#include "game/game_ActorModelUnits.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_LocalShadow.h"
#include "nn/os/os_Atomic.h"

namespace game {

namespace {

constexpr s32 KindCount = 9;
/// Of each kind of request A the use of the actor that refuses it (ProcLinkHolder::useCounts), or none
constexpr s32 NoUse = -1;
constexpr s32 RefusingUses[KindCount] = {2, NoUse, NoUse, 3, 4, NoUse, 6, NoUse, 5};

constexpr u32 EventShowModel = 0xb0225ef5;
constexpr u32 EventSwitchEffects = 0x964538b0;
constexpr u32 ActorEventsChanged = 1u << 12;   // flags4a8
constexpr u32 LinkedUnitOne = 1u << 12;        // request: the count of its linked model units
constexpr u32 LinkedUnitMask = 0xf000;

Proc& AsProc(ActorFadeOwner& actor) { return reinterpret_cast<Proc&>(actor); }
bool IsGoingAway(const ActorFadeOwner& actor) {
    return !IsProcAlive(reinterpret_cast<const Proc*>(&actor)) || nn::util::HasAny(actor.stateFlags, ActorStateFlag::Deleting);
}
nn::os::AtomicRef<u32> GetStateFlags(ActorFadeOwner& actor) { return nn::os::AtomicRef<u32>(AsProc(actor).stateFlags); }

/// How a request to sleep or to stop is kept
struct RequestKind {
    ActorState lastState;     // the state it leads to
    ActorStateFlag kinds;     // the bits of its reasons
    ActorStateFlag asked;     // with the first reason
    ActorStateFlag undone;    // the opposite request's, taken back
};
constexpr RequestKind SleepRequest = {ActorState::Sleeping, ActorStateFlag::SleepKinds, ActorStateFlag::Sleeping, ActorStateFlag::Unk19};
constexpr RequestKind StopRequest = {ActorState::Deleting, ActorStateFlag::StopKinds, ActorStateFlag::Stopping, ActorStateFlag::Unk21};

/// The reason's bit set: false when it was set, else *pIsFirst tells whether it is the first
bool AddRequest(ActorFadeOwner& actor, const RequestKind& request, u32 bit, bool* pIsFirst) {
    nn::os::AtomicRef<u32> flags = GetStateFlags(actor);
    const u32 kinds = nn::util::ToUnderlying(request.kinds);
    const u32 asked = nn::util::ToUnderlying(request.asked);
    const bool isInState = actor.state == request.lastState;
    u32 old = flags.load(nn::os::MemoryOrder_Relaxed);
    u32 next = 0;
    do {
        if ((old & bit) != 0) return false;
        next = old | bit;
        if ((old & kinds) == 0) next = (next & ~nn::util::ToUnderlying(request.undone)) | (isInState ? 0 : asked);
    } while (!flags.compare_exchange_weak(old, next));
    *pIsFirst = (old & kinds) == 0;
    if (*pIsFirst && actor.state != request.lastState && (old & asked) == 0) QueueProcState(AsProc(actor));
    return true;
}

/// The model shown again, unless the actor has none to show
void ShowActorModel(ActorFadeModel& model) {
    ActorFadeModelHolder* pHolder = model.pActor->pModelHolder;
    if (pHolder == nullptr) return;
    bool hasModel = false;
    if (pHolder->pComponent2f0 != nullptr) {
        const u8 flags = pHolder->pComponent2f0->flags;
        if ((flags >> 5 & 1) != 0) return;
        hasModel = (flags >> 3 & 1) != 0;
    }
    if (pHolder->pModelSource != nullptr) {
        hasModel |= pHolder->pModelSource->GetGroup() != nullptr;
        if ((pHolder = model.pActor->pModelHolder) == nullptr) return;
    }
    if (const ActorWalkList* pWalkList = pHolder->pWalkList) {
        for (s32 i = 0; i < pWalkList->count; ++i) hasModel |= pWalkList->pEntries[i].pGroup != nullptr;
    }
    if (!hasModel) return;
    pHolder->pBody->requestFlags &= ~ActorCalcRequestFlag::Unk4;
    const bool isKept = nn::util::HasAny(model.state, ActorFadeModelState::Unk1);
    model.state &= ~(isKept ? ActorFadeModelState::NoShownStep : ActorFadeModelState::NoShownStep | ActorFadeModelState::Unk1);
    if (isKept) model.state |= ActorFadeModelState::Busy;
    if (model.shownMax != 1.0f) {
        model.shownMax = 1.0f;
        model.flags |= ActorFadeModelFlag::ShownMaxChanged;
    }
    if (model.unk84 != 1.0f) {
        model.unk84 = 1.0f;
        model.flags |= ActorFadeModelFlag::ShownChanged;
    }
}

enum class DeferredRequest { NotDeferred, Refused, Left };
/// The request left in the request word of an active actor whose body defers requests; refused while one is there
DeferredRequest DeferRequest(ActorFadeOwner& actor, s32 kind, u32 function) {
    constexpr u32 KindShift = 2;
    constexpr u32 RequestMask = 0x3f;
    ActorCalcBody* pBody = actor.pModelHolder != nullptr ? actor.pModelHolder->pBody : nullptr;
    if (actor.state != ActorState::Active || pBody == nullptr || !nn::util::HasAny(pBody->requestFlags, ActorCalcRequestFlag::Defers)) {
        return DeferredRequest::NotDeferred;
    }
    nn::os::AtomicRef<u32> request(actor.request);
    u32 old = request.load(nn::os::MemoryOrder_Relaxed);
    do {
        if ((old & RequestMask) != 0) return DeferredRequest::Refused;
    } while (!request.compare_exchange_weak(old, old | static_cast<u32>(kind) << KindShift | function));
    if (nn::util::HasAny(pBody->requestFlags, ActorCalcRequestFlag::Defers)) pBody->requestFlags |= ActorCalcRequestFlag::Deferred;
    return DeferredRequest::Left;
}

}  // namespace

bool RequestActorA(ActorFadeOwner& actor, s32 kind) {
    constexpr s32 KindOwner = 2;
    if (IsGoingAway(actor)) return false;
    if (static_cast<u32>(kind) < KindCount && RefusingUses[kind] != NoUse && AsProc(actor).pHolder->IsUsed(RefusingUses[kind])) {
        actor.OnDeleteRefused();
        return false;
    }
    const ProcStateLock lock;
    if (lock.IsTaken() && IsGoingAway(actor)) return false;
    nn::os::AtomicRef<u32> flags = GetStateFlags(actor);
    constexpr u32 Deleting = nn::util::ToUnderlying(ActorStateFlag::Deleting);
    if ((flags.fetch_or(Deleting) & Deleting) == 0) {
        QueueProcState(AsProc(actor));
        actor.OnDeleteRequested(kind);
    }
    constexpr u32 DeletingKind2 = nn::util::ToUnderlying(ActorStateFlag::DeletingKind2);
    if (kind == KindOwner && (flags.fetch_or(DeletingKind2) & DeletingKind2) == 0) QueueProcState(AsProc(actor));
    return true;
}

bool RequestActorAUnused(ActorFadeOwner& actor, s32 kind) {
    constexpr u32 FunctionMask = 3;
    constexpr u32 FunctionA = 1;
    constexpr u32 KindShift = 2;
    constexpr u32 RequestMask = 0x3f;
    constexpr u64 ActorLinkGone = 1u << 1;   // ActorSlot::actor
    ProcLinkHolder* const pHolder = AsProc(actor).pHolder;
    if (pHolder != nullptr && static_cast<u32>(kind) < KindCount && RefusingUses[kind] != NoUse && !pHolder->EndUse(RefusingUses[kind])) return false;
    ActorCalcBody* pBody = actor.pModelHolder != nullptr ? actor.pModelHolder->pBody : nullptr;
    if (actor.state != ActorState::Active || pBody == nullptr || !nn::util::HasAny(pBody->requestFlags, ActorCalcRequestFlag::Defers)) {
        return RequestActorA(actor, kind);
    }
    nn::os::AtomicRef<u32> request(actor.request);
    u32 old = request.load(nn::os::MemoryOrder_Relaxed);
    do {
        if ((old & RequestMask) == 0) continue;
        return (old & FunctionMask) != FunctionA && RequestActorA(actor, kind);
    } while (!request.compare_exchange_weak(old, old | static_cast<u32>(kind) << KindShift | FunctionA));
    if (nn::util::HasAny(pBody->requestFlags, ActorCalcRequestFlag::Defers)) pBody->requestFlags |= ActorCalcRequestFlag::Deferred;
    nn::os::AtomicRef<u64> link(actor.pSlot->actor);
    u64 oldLink = link.load(nn::os::MemoryOrder_Relaxed);
    do {
        if (oldLink == 0 || (oldLink & ActorLinkGone) != 0) break;
    } while (!link.compare_exchange_weak(oldLink, oldLink | ActorLinkGone));
    return true;
}

bool RequestActorB(ActorFadeOwner& actor, s32 kind) {
    if (static_cast<u32>(AsProc(actor).state - 1) > 5) return false;
    const ProcStateLock lock;
    bool isFirst = false;
    if (AddRequest(actor, SleepRequest, 1u << (kind & 31), &isFirst)) actor.OnSleepRequested(kind);
    return isFirst;
}

bool RequestActorC(ActorFadeOwner& actor, s32 kind) {
    constexpr s32 KindShift = 10;
    if (static_cast<u32>(AsProc(actor).state - 2) > 4) return false;
    const ProcStateLock lock;
    bool isFirst = false;
    if (AddRequest(actor, StopRequest, 1u << ((kind + KindShift) & 31), &isFirst)) actor.OnStopRequested(kind);
    return isFirst;
}

bool RequestActorD(ActorFadeOwner& actor, s32 kind) {
    if ((1u << (kind & 31) & nn::util::ToUnderlying(actor.stateFlags & ActorStateFlag::SleepKinds)) != 0) return false;
    constexpr u32 FunctionB = 2;
    const DeferredRequest result = DeferRequest(actor, kind, FunctionB);
    return result == DeferredRequest::NotDeferred ? RequestActorB(actor, kind) : result == DeferredRequest::Left;
}

bool RequestActorE(ActorFadeOwner& actor, s32 kind) {
    constexpr u32 FunctionC = 3;
    constexpr u32 StopKindShift = 10;
    if ((1u << (kind & 31) & (nn::util::ToUnderlying(actor.stateFlags & ActorStateFlag::StopKinds) >> StopKindShift)) != 0) return false;
    const DeferredRequest result = DeferRequest(actor, kind, FunctionC);
    return result == DeferredRequest::NotDeferred ? RequestActorC(actor, kind) : result == DeferredRequest::Left;
}

bool SendActorEvent(ActorFadeOwner& actor, u32 hash, s32 value) {
    constexpr u8 ListensAsleep = 1u << 4;   // flags518
    if (!IsProcOpen(AsProc(actor))) return false;
    if ((actor.state == ActorState::Sleeping || actor.state == ActorState::Unk3) && (actor.flags518 & ListensAsleep) == 0) return false;
    nn::os::LockMutex(&actor.eventMutex);
    auto* const pEvent = actor.events.Insert({hash});
    if (pEvent != nullptr) {
        pEvent->value = value;
        nn::os::AtomicRef<u32>(actor.flags4a8).fetch_or(ActorEventsChanged);
    }
    nn::os::UnlockMutex(&actor.eventMutex);
    return pEvent != nullptr;
}

bool TakeActorEvent(ActorFadeOwner& actor, u32 hash) {
    if (!IsProcOpen(AsProc(actor))) return false;
    nn::os::LockMutex(&actor.eventMutex);
    auto* const pEvent = actor.events.Find({hash});
    if (pEvent != nullptr) {
        actor.events.Erase(*pEvent);
        nn::os::AtomicRef<u32>(actor.flags4a8).fetch_or(ActorEventsChanged);
    }
    nn::os::UnlockMutex(&actor.eventMutex);
    return pEvent != nullptr;
}

void SyncActorCalcFlag(ActorFadeOwner& actor) {
    if (TakeActorEvent(actor, EventShowModel) && actor.pModelHolder != nullptr && actor.pModelHolder->pModel != nullptr) {
        ShowActorModel(*actor.pModelHolder->pModel);
    }
    actor.flags760 &= ~ActorFlag760::EventSent;
}

bool IsCalcComponentRunning(const ActorCalcComponent& component) {
    const ActorFadeModelHolder* pHolder = component.pActor->pModelHolder;
    if (pHolder == nullptr || pHolder->pController == nullptr) return false;
    const ActorControllerParam* pParam = pHolder->pController->GetParam();
    if (pParam == nullptr) return false;
    const ActorControllerValues<u8>& bools = pParam->bools;
    for (s32 i = 0; i < bools.names.size(); ++i) {
        if (std::strcmp(bools.names[i], "Equipment_IsCreatedByPouch") != 0) continue;
        return i < bools.values.size() && bools.values.data() != nullptr && (bools.values[i] & 1) != 0;
    }
    return false;
}

void LinkModelUnit(ActorFadeOwner& actor) {
    nn::os::AtomicRef<u32> request(actor.request);
    u32 old = request.load(nn::os::MemoryOrder_Relaxed);
    while (!request.compare_exchange_weak(old, (old & LinkedUnitMask) != LinkedUnitMask ? old + LinkedUnitOne : old)) {
    }
}

void UnlinkModelUnit(ActorFadeOwner& actor) {
    nn::os::AtomicRef<u32> request(actor.request);
    u32 old = request.load(nn::os::MemoryOrder_Relaxed);
    while (!request.compare_exchange_weak(old, (old & LinkedUnitMask) != 0 ? old - LinkedUnitOne : old)) {
    }
}

bool IsModelUnitShownLocked(const ActorModelUnitA& unit) {
    if (!nn::util::HasAny(unit.flags, ActorUnitFlag::MovesWithModel)) return false;
    const Proc& proc = AsProc(*unit.GetActor());
    for (u32 i = 0; i < proc.orders.count; ++i) {
        Proc* pAfter = GetOrderedAfter(proc, i);
        if (pAfter != nullptr) pAfter = pAfter->Cast(engine::MakeTypeObject(pActorBaseType, pActorBaseTypeVtable));
        if (pAfter == nullptr) continue;
        const ActorFadeModelHolder* pHolder = reinterpret_cast<ActorFadeOwner*>(pAfter)->pModelHolder;
        if (pHolder != nullptr && pHolder->pUnitA != nullptr && !IsModelUnitShownLocked(*pHolder->pUnitA)) return false;
    }
    return true;
}

void SetActorModelShown(ActorFadeModel& model, f32 shown) {
    const ActorFadeModelHolder* pHolder = model.pActor->pModelHolder;
    const ActorLocalShadow* pShadow = pHolder != nullptr ? pHolder->pLocalShadow : nullptr;
    if (pShadow != nullptr && pShadow->pResource != nullptr && pShadow->pResource->pParam != nullptr) {
        const component::LocalDepthShadowParam& param = *pShadow->pResource->pParam;
        const gsys::RmScene& scene = *gsys::s_pEnvPlayer->pScene;
        const gsys::LocalShadowManager& shadows = pShadow->isSecond != 0 ? *scene.pSecondLocalShadow : *scene.pLocalShadow;
        if (static_cast<LocalDepthShadowType>(param.Type()) == LocalDepthShadowType::Unk2 &&
            shadows.mode == gsys::LocalManagerMode::kDungeon && param.IsDirBelow()) {
            shown = 1.0f;
        }
    }
    if (model.shown == shown) return;
    model.shown = shown;
    model.flags |= ActorFadeModelFlag::ShownChanged;
}

void ResetModelSwitch(ActorModelSwitch& modelSwitch) {
    constexpr s32 SwitchShownBit = 60;
    if (modelSwitch.pEffects == nullptr) return;
    ActorFadeOwner& actor = *modelSwitch.pActor;
    nn::os::LockMutex(&actor.eventMutex);
    const auto* pEvent = actor.events.Find({EventSwitchEffects});
    const bool isHidden = pEvent != nullptr && pEvent->value == -1;
    nn::os::UnlockMutex(&actor.eventMutex);
    if (isHidden == ((modelSwitch.flags & ActorModelSwitch::EffectsHidden) != 0)) return;

    const auto set = [&](sead::OffsetList<ActorSwitchEffect>& list) {
        if (list.count == 0) return;
        for (ActorSwitchEffect* pEffect : list) {
            nn::vfx::EmitterSet* pSet = pEffect->handle.IsAlive() ? pEffect->handle.GetEmitterSet() : nullptr;
            if (pSet != nullptr) pSet->SetShownBit(SwitchShownBit, !isHidden);
        }
    };
    for (ActorSwitchEffectGroup* pGroup : modelSwitch.pEffects->groups) set(pGroup->listA);
    for (ActorSwitchEffectGroup* pGroup : modelSwitch.pEffects->groups) set(pGroup->listB);
    modelSwitch.flags = static_cast<u8>((modelSwitch.flags & ~ActorModelSwitch::EffectsHidden) | (isHidden ? ActorModelSwitch::EffectsHidden : 0));
}

void CalcComponent220(ActorComponent220& component) {
    constexpr u8 Hides = 1u << 2;
    constexpr u8 ShownAllTheSame = 1u << 0;
    constexpr u8 HiddenBySlot = 1u << 2;
    Proc* const pUserProc = &AsProc(*component.pActor);
    const auto* pUser = reinterpret_cast<const ActorFadeOwner*>(component.slotUser.TakeProcWithoutUse(pUserProc));
    if (pUser == nullptr) return;
    const auto* pOwner = reinterpret_cast<const ActorFadeOwner*>(component.slotOwner.TakeProcWithoutUse(pUserProc));
    if (pOwner == nullptr) return;
    const u32 index = pUser->pModelHolder->pComponent1d8->slot;
    const ActorComponent200::Slot& slot = pOwner->pModelHolder->pComponent200->slots[index < 8 ? index : 0];
    if ((slot.flagsA & Hides) == 0 || (slot.flagsB & ShownAllTheSame) != 0) return;
    ActorFadeModel& model = *component.pActor->pModelHolder->pModel;
    const u8 old = model.hiddenBits;
    model.hiddenBits = old | HiddenBySlot;
    if (old == 0) model.flags |= ActorFadeModelFlag::HiddenChanged;
}

bool IsMatrixNearlyEqual(f32 eps, const nn::util::MatrixRowMajor4x3f& a, const nn::util::MatrixRowMajor4x3f& b) {
    for (s32 row = 0; row < 3; ++row) {
        for (s32 column = 0; column < 4; ++column) {
            const f32 difference = a.m[row][column] - b.m[row][column];
            if (!(difference >= -eps && difference <= eps)) return false;
        }
    }
    return true;
}

}  // namespace game
