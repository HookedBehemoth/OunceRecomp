#include "game/game_ActorPost.h"

#include <algorithm>
#include <iterator>

#include "game/game_ActorJudge.h"
#include "game/game_RoomCulling.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"

namespace game {

namespace {

constexpr u32 EventQuiet = 0x69eb5887;
constexpr u32 EventKeepsBusy = 0x300;   // an event's value

/// ActorFadeOwner::flags464
constexpr u32 NoBodies = 1u << 1;
constexpr u32 OnlyModelMask = 0xc7;     // with bit 0 alone of these the listener is told
constexpr u32 OnlyModel = 1u << 0;

/// The effects and the sounds are stepped this frame, once however often it is asked for
void QueueXLinkUser(ActorXLinkUser& user) {
    if (nn::os::AtomicRef<s32>(user.requestCount).fetch_add(1) != 0) return;
    TaskQueue<ActorXLinkUser>& queue = ((user.flags & ActorXLinkUser::Flag_Effects) != 0 ? s_pEffectUserQueue : s_pSoundUserQueue)->users;
    if (queue.IsFull()) {
        user.requestCount = 0;
        return;
    }
    queue.Push(&user);
}

void UpdateFully(ActorModelUnitA& unit) {
    constexpr u32 KindMask = 6;
    constexpr u32 KindFull = 4;
    nn::os::AtomicRef<u32> flags(unit.updateFlags);
    u32 old = flags.load(nn::os::MemoryOrder_Relaxed);
    while (!flags.compare_exchange_weak(old, (old & ~KindMask) | KindFull)) {
    }
}

bool IsAnyBodySetActive(const ActorFadeModelHolder& holder) {
    if (holder.pPhysicsBodies == nullptr) return false;
    for (const ActorPhysicsBodies::Item* pItem : holder.pPhysicsBodies->items) {
        if (pItem->pBodies->pState->IsActive()) return true;
    }
    return false;
}

/// The impact on the actor's body, unless nobody looks: whether there is one
bool UpdateImpact(ActorFadeOwner& actor, const ActorCalcRates& rates) {
    constexpr u8 Far = 1;      // ActorModelUnitA::lodClass, hiddenKind
    constexpr u8 Hidden = 1;
    const ActorFadeModelHolder& holder = *actor.pModelHolder;
    const bool isFullUpdate = nn::util::HasAny(actor.flags760, ActorFlag760::FullUpdateOnImpact);
    if (holder.pImpact == nullptr || (holder.pTouches == nullptr && !isFullUpdate)) return false;
    const ActorBody* pBody = holder.pBodyOwner != nullptr && holder.pBodyOwner->pBodies != nullptr ? holder.pBodyOwner->pBodies->pMainBody : nullptr;
    if (pBody == nullptr) return false;
    ActorModelUnitA* pUnit = holder.pUnitA;
    const bool isActive = holder.pComponent1c8 != nullptr || nn::util::HasAny(pBody->flags, ActorBodyFlag::Inactive) || IsAnyBodySetActive(holder);
    if (pUnit != nullptr && (pUnit->lodClass == Far || (!isActive && pUnit->hiddenKind == Hidden))) return false;
    if (pBody->pContacts == nullptr || pBody->pContacts->GetCount() <= 0) return false;
    UpdateActorImpact(holder.pImpact, &rates);
    if (holder.pImpact->pResult == nullptr || holder.pImpact->pResult->kind == ActorImpact::Result::Kind_None) return false;
    if (pUnit != nullptr && isFullUpdate) UpdateFully(*pUnit);
    return true;
}

bool IsAnySetWet(const ActorFadeModelHolder& holder) {
    constexpr u8 HasWater = 1u << 5;
    if (holder.pPhysicsBodies == nullptr) return false;
    for (const ActorPhysicsBodies::Item* pItem : holder.pPhysicsBodies->items) {
        const ActorBodySet& set = *pItem->pBodies;
        if (set.IsWet() && set.pMaterial != nullptr && (set.pMaterial->flags & HasWater) != 0) return true;
    }
    return false;
}

bool HasBusyEvent(ActorFadeOwner& actor) {
    using Node = sead::TreeMapNode<ActorEventKey, s32>;
    nn::os::LockMutex(&actor.eventMutex);
    const sead::TreeNode* pNode = actor.events.First();
    while (pNode != nullptr) {
        const Node& event = static_cast<const Node&>(*pNode);
        if (event.key.hash != EventQuiet && (static_cast<u32>(event.value) & EventKeepsBusy) != 0) break;
        pNode = sead::TreeBase::Next(pNode);
    }
    nn::os::UnlockMutex(&actor.eventMutex);
    return pNode != nullptr;
}

/// The contacts of the actor's bodies, and what comes of them; without any, what it touched is forgotten
void UpdateBodies(ActorFadeOwner& actor, const ActorBodyRates& rates) {
    ActorFadeModelHolder* pHolder = actor.pModelHolder;
    if (pHolder == nullptr) return;
    ActorModelUnitA* const pUnit = pHolder->pUnitA;
    ActorTouches* const pTouches = pHolder->pTouches;
    bool isTouched = UpdateImpact(actor, rates);
    if (pHolder->pHistory != nullptr && pHolder->pHistory->pValues != nullptr) pHolder->pHistory->pValues->Keep();
    if (pHolder->pContacts != nullptr) {
        UpdateActorContacts(pHolder->pContacts, &rates);
        isTouched |= pHolder->pContacts->HasAny();
    }
    if ((actor.flags464 & OnlyModelMask) == OnlyModel && pHolder->pIdleListener != nullptr) {
        pHolder->pIdleListener->pListener->Notify(pHolder->pIdleListener->pOwner);
    }
    if (pHolder->pLinkedContacts != nullptr) {
        UpdateLinkedContacts(pHolder->pLinkedContacts, &rates);
        isTouched |= (pHolder->pLinkedContacts->flags & 1) != 0;
    }
    const bool isWet = IsAnySetWet(*pHolder);
    if (isWet && pUnit != nullptr) {
        UpdateFully(*pUnit);
        if (!HasBusyEvent(actor)) actor.calcFlags |= ActorCalcFlag::Unk22;
    }
    if (isWet || isTouched) {
        CalcActorBodies(&actor, &rates, true);
    } else if (pTouches != nullptr && pHolder->pContacts != nullptr) {
        pTouches->Reset();
    }
}

}  // namespace

u32 ActorActions::GetActionFlags() const {
    u32 flags = 0;
    for (const Action* pAction : pActions) {
        if (pAction == nullptr) continue;
        const u32 kind = pAction->kind == KindCount ? pAction->baseKind : pAction->kind;
        flags |= kinds[kind < KindCount ? kind : 0].flags;
    }
    return flags;
}

void ActorFrameHistory::Values::Keep() {
    std::copy(std::begin(a), std::end(a), previousA);
    std::copy(std::begin(b), std::end(b), previousB);
    std::copy(std::begin(c), std::end(c), previousC);
    std::copy(std::begin(d), std::end(d), previousD);
    std::copy(std::begin(e), std::end(e), previousE);
}

void ActorTouch::ResetCounts() {
    Reset();
    count = 0;
    nn::os::AtomicRef<s32>(requestCount).exchange(0);
}

void ActorTouch::Clear() {
    unkc0 = 0;
    unk40 = 0;
    unkbc = 0;
    unkbe = 0;
    unkac[0] = unkac[1] = 0;
    state &= KeptFirst;
    link.Release();
    unkbf = 0;
    unk68 = 0;
    state &= KeptSecond;
    unkb4[0] = unkb4[1] = 0;
}

void ActorTouches::Reset() {
    nn::os::AtomicRef<u32> atomicFlags(flags);
    atomicFlags.fetch_and(~Flag_Unk3);
    if ((flags1a0 & Flag_KeepsLinks) == 0) {
        std::fill(std::begin(unkd8), std::end(unkd8), 0);
        for (ProcLink& link : links) link.Release();
    }
    touchB.ResetCounts();
    touchA.ResetCounts();
    last.Clear();
    atomicFlags.fetch_and(~Flag_Unk8);
    touchC.ResetCounts();
    if (pHits != nullptr && pHits->count > 0) {
        atomicFlags.fetch_or(Flag_HasHits);
    } else {
        atomicFlags.fetch_and(~Flag_HasHits);
    }
}

void CalcActorPost(ActorFadeOwner& actor, const ActorCalcArgs& args) {
    constexpr u32 QueuesXLink = 1u << 25;    // flags4a8
    constexpr u32 MapShapeMask = 5;          // ActorMapShape::flags: with bit 0 alone of these it is on
    constexpr u32 MapShapeOn = 1;
    constexpr s32 KindDone = 0;              // of a request to be deleted
    if (actor.nearFrames > 0.0f) {
        const f32 frames = actor.nearFrames - gsys::GetFrameStep();
        actor.nearFrames = frames < 0.0f ? 0.0f : frames;
    }
    if (!UpdateActorPresence(actor)) {
        RequestActorSleep(actor);
        s32 kind = 0;
        if (actor.GetRequestD(&kind)) {
            if (nn::util::HasAny(actor.stateFlags, ActorStateFlag::Sleeping)) {
                RequestActorB(actor, kind);
            } else {
                RequestActorD(actor, kind);
            }
        }
    }
    if (const ActorFadeModelHolder* pHolder = actor.pModelHolder) {
        if ((actor.flags4a8 & QueuesXLink) != 0 && pHolder->pSwitch != nullptr) {
            if (pHolder->pSwitch->pEffects != nullptr) QueueXLinkUser(*pHolder->pSwitch->pEffects);
            if (pHolder->pSwitch->pSounds != nullptr) QueueXLinkUser(*pHolder->pSwitch->pSounds);
        }
        const ActorBodyOwner* pBody = pHolder->pBodyOwner;
        if (pBody != nullptr && pBody->pBodies != nullptr && pBody->pBodies->pMapShape != nullptr &&
            (pBody->pBodies->pMapShape->flags & MapShapeMask) == MapShapeOn) {
            const ActorSlot* pSlot = pBody->pActor->pSlot;
            const MapShapeId id = pSlot != nullptr ? MapShapeId{pSlot->mapId, pSlot->parentIndex, pSlot->mapRangeIndex} : MapShapeId{};
            HideMapShape(pBody->pBodies, &id);
        }
    }
    if ((actor.flags464 & NoBodies) == 0) UpdateBodies(actor, {{args.rate, args.altStep}, args.pFlags});
    UpdateRoomCulling(actor);
    if (nn::util::HasAny(actor.calcFlags, ActorCalcFlag::IsDone) && !nn::util::HasAny(actor.stateFlags, ActorStateFlag::Deleting)) {
        RequestActorA(actor, KindDone);
    }
}

}  // namespace game
