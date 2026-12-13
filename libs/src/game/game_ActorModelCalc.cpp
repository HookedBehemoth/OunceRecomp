#include "game/game_ActorModelCalc.h"

#include "agl/agl_Parameter.h"
#include "engine/engine_Calls.h"
#include "game/game_PreActorRenderer.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Atomic.h"

namespace game {

namespace {

const agl::utl::ParameterTypeId AppearanceParamTypeId{&engine::pActorAppearanceParamType,
                                                      engine::pActorModelParamTypeVtable};

// The frame's flags the calc looks at (their names are not known)
constexpr u32 CalcHashA = 0x7bf055fc;
constexpr u32 CalcHashB = 0xb95e7d6d;
constexpr u32 CalcHashC = 0xeb7181da;
constexpr u32 CalcHashD = 0x0778e566;
constexpr u32 CalcHashAwakeQuiet = 0xfd709f05;
constexpr u32 EventRequested = 0xb0225ef5;

constexpr f32 ShownStep = 1.0f / 6.0f;

enum class RequestFunction : u32 { None = 0, A = 1, B = 2, C = 3 };
constexpr u32 RequestFunctionMask = 3;
constexpr u32 RequestMask = 0x3f;

/// The parts that keep the actor's steps going: its part list, part B, the running calc component, a watched proc's
/// part list (the watch's handle taken and given back)
bool IsCalcComponentKept(ActorFadeModelHolder& holder) {
    ActorCalcComponent* pComponent = holder.pCalcComponent;
    return pComponent != nullptr && (pComponent->runState == 1 || IsCalcComponentRunning(pComponent));
}
bool IsWatchedProcKept(const ActorFadeModelHolder& holder) {
    const ActorProcWatch* pWatch = holder.pProcWatch;
    if (pWatch == nullptr || (pWatch->flags & 1) == 0 || pWatch->kind != 1 || !pWatch->link.IsAlive()) return false;
    ProcHandle handle = AcquireProcHandle(pWatch->link);
    const ActorPartList* pParts = nullptr;
    if (handle.pProc != nullptr && handle.pProc->pModelHolder != nullptr) pParts = handle.pProc->pModelHolder->pParts;
    if (handle.isCounted == 1 && handle.pProc != nullptr) {
        s32& useCount = *reinterpret_cast<s32*>(reinterpret_cast<u8*>(handle.pProc) + 0x1b8);
        if (useCount > 0) --useCount;
    }
    return pParts != nullptr;
}

/// The calc flags of the frame (made once a frame)
u32 UpdateCalcFlags(ActorFadeOwner& actor, const ActorCalcFlags& flagSet, u32 frame) {
    const u32 flags = actor.calcFlags;
    bool isKeptA = (flags & ActorFadeOwner::CalcFlag_TimerStep) != 0;
    ActorFadeModelHolder* pHolder = actor.pModelHolder;
    if (pHolder != nullptr) {
        if (pHolder->pParts != nullptr || pHolder->pLinkedPartB != nullptr) {
            isKeptA = true;
        } else if (IsCalcComponentKept(*pHolder)) {
            isKeptA = true;
        } else if ((pHolder = actor.pModelHolder) != nullptr && IsWatchedProcKept(*pHolder)) {
            isKeptA = true;
        }
    }
    bool isKeptB = false;
    pHolder = actor.pModelHolder;
    if (pHolder != nullptr) {
        // (the game asks again: the watched proc's handle is taken a second time)
        isKeptB = IsCalcComponentKept(*pHolder) ||
                  ((pHolder = actor.pModelHolder) != nullptr && IsWatchedProcKept(*pHolder));
    }

    const bool isTimerStep = (flags & ActorFadeOwner::CalcFlag_TimerStep) != 0;
    const bool isModelOnly = (!isTimerStep && flagSet.Test(CalcHashA)) || (!isKeptA && flagSet.Test(CalcHashB)) ||
                             ((flags & ActorFadeOwner::CalcFlag_NoHashC) == 0 && flagSet.Test(CalcHashC)) ||
                             (!isKeptB && flagSet.Test(CalcHashD));
    u32 next;
    bool checksSkip = true;
    if (isModelOnly) {
        next = actor.calcFlags | ActorFadeOwner::CalcFlag_ModelOnly;
        actor.calcFlags = next;
        if ((actor.flags518 & 0xf) == 0) {
            next |= ActorFadeOwner::CalcFlag_Skip;
            checksSkip = false;
        }
    } else {
        next = actor.calcFlags & ~ActorFadeOwner::CalcFlag_ModelOnly;
        actor.calcFlags = next;
    }
    if (checksSkip) {
        const bool isSkip = ((next & ActorFadeOwner::CalcFlag_TimerStep) == 0 && flagSet.Test(CalcHashA)) ||
                            ((next & ActorFadeOwner::CalcFlag_NoHashC) == 0 && flagSet.Test(CalcHashC));
        next = isSkip ? next | ActorFadeOwner::CalcFlag_Skip : next & ~ActorFadeOwner::CalcFlag_Skip;
    }
    actor.calcFlags = next;
    actor.calcFrame = frame;
    return next;
}

/// The walkers that are on are queued; the owner's request word tells whether any is
void UpdateWalkList(ActorWalkList& list) {
    nn::os::AtomicRef<u32> ownerRequest(list.pOwner->request);
    bool isAnyOn = false;
    for (s32 i = 0; i < list.count; ++i) {
        ActorWalkList::Entry& entry = list.pEntries[i];
        ActorWalker* pWalker = entry.pWalker;
        if (pWalker == nullptr || entry.isOn != 1) continue;
        if ((pWalker->flags & 3) == 0 && pWalker->count > 0 && (pWalker->pQueues->flags & 1) != 0) {
            ActorWalkerQueue& queue = pWalker->pQueues->queues[pWalker->queueIndex];
            const s32 slot = nn::os::AtomicRef<s32>(queue.count).fetch_add(1);
            if (slot < queue.capacity) queue.ppItems[slot] = pWalker;
            pWalker->flags |= ActorWalker::Flag_Queued;
        }
        isAnyOn = true;
    }
    // (the game's test of the owner's word, as it has it)
    const bool isMarked = (list.pOwner->request & 0x1fff000) == 0x1ff0000;
    if (list.count < 1) {
        if (isMarked) ownerRequest.fetch_and(~ActorWalkList::RequestFlag_Walking);
        return;
    }
    if (isAnyOn == isMarked) return;
    if (isAnyOn) {
        ownerRequest.fetch_or(ActorWalkList::RequestFlag_Walking);
    } else {
        ownerRequest.fetch_and(~ActorWalkList::RequestFlag_Walking);
    }
}

/// The model's shown value steps toward its bound, or toward 0 while its unit is hidden
void StepModelShown(ActorFadeOwner& actor, ActorFadeModel& model, ActorModelUnitA* pUnit) {
    if ((model.state & ActorFadeModel::State_NoShownStep) != 0) return;
    const ActorFadeModelHolder* pModelHolder = model.pActor->pModelHolder;
    if (pModelHolder == nullptr || pModelHolder->pAppearance == nullptr) return;
    const ActorAppearanceParam* pStart = pModelHolder->pAppearance->pResource->pParam;
    const ActorAppearanceParam* pChecked =
        agl::utl::FindParameterOwner(pStart, &ActorAppearanceParam::ownIsChecked, AppearanceParamTypeId);
    if (pChecked->isChecked == 1) {
        const ActorAppearanceParam* pStepped = agl::utl::FindParameterOwner(
            pStart, &ActorAppearanceParam::ownIsShownStepped, AppearanceParamTypeId);
        if (pStepped->isShownStepped != 1) return;
    }
    const ActorAppearanceParam* pKind =
        agl::utl::FindParameterOwner(pStart, &ActorAppearanceParam::ownKind, AppearanceParamTypeId);
    if (pUnit == nullptr || pKind->kind == ActorAppearanceParam::Kind_NoShownStep) return;
    if (IsModelUnitShownLocked(pUnit) || ((pUnit->flags & ActorModelUnitA::Flag_Steps) == 0)) return;
    const bool isHidden = ((pUnit->wants2 & ActorModelUnitA::Want_Hidden) != 0 ||
                           (pUnit->hiddenFlags & ActorModelUnitA::Hidden_Forced) != 0) &&
                          pUnit->hiddenKind == 1 && (actor.flags760 & ActorFadeOwner::Flag760_KeepShown) == 0;
    if (!isHidden) {
        const f32 bound = (model.state & ActorFadeModel::State_ShownMax) != 0 ? model.shownMax : 1.0f;
        if (model.shown < bound) {
            const f32 next = model.shown + ShownStep;
            SetActorModelShown(&model, next <= bound ? next : bound);
        }
    } else if (0.0f < model.shown) {
        const f32 next = model.shown - ShownStep;
        SetActorModelShown(&model, 0.0f <= next ? next : 0.0f);
    }
}

/// The model's steps of the frame, and the actor's busy flag from its state
void UpdateModel(ActorFadeOwner& actor, ActorFadeModelHolder& holder, const ActorCalcRates& rates) {
    ActorFadeModel* pModel = holder.pModel;
    if (pModel == nullptr) return;
    ActorModelUnitA* pUnit = holder.pUnitA;
    StepModelShown(actor, *pModel, pUnit);
    UpdateActorModelState(pModel, &rates);
    const u32 flags = actor.calcFlags;
    if ((pModel->state & ActorFadeModel::State_Busy) != 0) {
        actor.calcFlags = flags | ActorFadeOwner::CalcFlag_ModelBusy;
        return;
    }
    if ((flags & ActorFadeOwner::CalcFlag_ModelBusy) == 0) return;
    actor.calcFlags = flags & ~ActorFadeOwner::CalcFlag_ModelBusy;
    if (pUnit == nullptr) return;
    nn::os::AtomicRef<u32> update(pUnit->updateFlags);
    u32 expected = update.load(nn::os::MemoryOrder_Relaxed);
    while (!update.compare_exchange_weak(expected, (expected & ~6u) | 4u)) {
    }
}

/// The steps of a model-only frame (CalcFlag_ModelOnly, or the actor's flags464)
void CalcModelOnly(ActorFadeOwner& actor, const ActorCalcRates& rates) {
    ActorFadeModelHolder* pHolder = actor.pModelHolder;
    if (pHolder == nullptr) return;
    if (pHolder->pFade != nullptr) {
        UpdateActorModelFade(*pHolder->pFade, rates.rate);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    if (pHolder->pWalkList != nullptr) {
        UpdateWalkList(*pHolder->pWalkList);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    UpdateModel(actor, *pHolder, rates);
}

void UpdateEventLink(ActorEventLink& link) {
    u8 needsUseLock = 0;
    s32 event;
    if (link.linkKind == 1 && link.link.IsAlive() && link.link.id != ProcLink::NoId &&
        link.link.TakeProc(link.pTakeArg, &needsUseLock) != nullptr &&
        (event = GetEventLinkEvent(&link)) != ActorEventLink::Event_None) {
        link.event = event;
    } else if (link.event != ActorEventLink::Event_None) {
        link.event = ActorEventLink::Event_None;
    }
    link.flags &= (link.flags & 0x100) != 0 ? 0xfeff : 0xfefb;
}

void UpdateLinkedPartA(ActorLinkedPartA& part) {
    ActorFadeModelHolder* pHolder = part.pActor->pModelHolder;
    if (pHolder != nullptr && pHolder->pParts != nullptr &&
        (pHolder->pParts->flags & ActorPartList::Flag_Links) != 0 && part.mode == 3) {
        part.state |= ActorLinkedPartA::State_Linked;
        pHolder = part.pActor->pModelHolder;
        // (the game takes the link at +0x68 of a null component too)
        u8* pComponent = pHolder != nullptr ? reinterpret_cast<u8*>(pHolder->pComponent200) : nullptr;
        auto* pLink = reinterpret_cast<ProcLink*>(pComponent + 0x68);
        if (pLink->IsAlive()) {
            ActorFadeOwner* pLinked = GetLinkedPartActor(pLink, 0, true);
            if (pLinked != nullptr) {
                const u8* pLinkedHolder = reinterpret_cast<const u8*>(pLinked->pModelHolder);
                const u8* pLinkedState = *reinterpret_cast<const u8* const*>(pLinkedHolder + 0x298);
                if (*reinterpret_cast<const s32*>(pLinkedState + 0x6b4) == 0) part.state |= ActorLinkedPartA::State_LinkedIdle;
            }
        }
    }
    part.flags &= ~ActorLinkedPartA::Flag_Changed;
}

void UpdateLinkedPartB(ActorLinkedPartB& part) {
    const ActorLinkedPartA* pSource = part.pSource;
    if (pSource != nullptr && (pSource->flags & ActorLinkedPartA::Flag_Copied) != 0) {
        part.state = pSource->state;
        part.stage = pSource->stage < 3 ? pSource->stage : 0;
        part.mode = pSource->mode < 5 ? pSource->mode : 0;
        ApplyLinkedPartB(part.copyTarget);
    }
    part.flags &= ~ActorLinkedPartB::Flag_Changed;
}

/// The components' steps of a whole frame
void CalcComponents(ActorFadeOwner& actor, const ActorCalcRates& rates) {
    ActorFadeModelHolder* pHolder = actor.pModelHolder;
    if (pHolder == nullptr) return;
    if (ActorPartList* pParts = pHolder->pParts) {
        pParts->frameCount = 0;
        StepPartListA(pParts);
        StepPartListB(pParts);
        StepPartListC(pParts);
        StepPartListD(pParts);
        StepPartListE(pParts);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    if (ActorCalcComponent* pComponent = pHolder->pCalcComponent) {
        pComponent->Calc(&rates);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    if (pHolder->pComponent200 != nullptr) {
        CalcComponent200(pHolder->pComponent200, &rates);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    if (pHolder->pEventLink != nullptr) {
        UpdateEventLink(*pHolder->pEventLink);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    if (pHolder->pLinkedPartA != nullptr) {
        UpdateLinkedPartA(*pHolder->pLinkedPartA);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    if (pHolder->pLinkedPartB != nullptr) {
        UpdateLinkedPartB(*pHolder->pLinkedPartB);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    if (pHolder->pFade != nullptr) {
        UpdateActorModelFade(*pHolder->pFade, rates.rate);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    if (pHolder->pComponent420 != nullptr) {
        CalcComponent420(pHolder->pComponent420, &rates);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    if (pHolder->pWalkList != nullptr) {
        UpdateWalkList(*pHolder->pWalkList);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    if (pHolder->pComponent220 != nullptr) {
        CalcComponent220(pHolder->pComponent220, &rates);
        if ((pHolder = actor.pModelHolder) == nullptr) return;
    }
    UpdateModel(actor, *pHolder, rates);
    if (actor.pModelHolder != nullptr) {
        if (ActorPartFlags* pPartFlags = actor.pModelHolder->pPartFlags) {
            pPartFlags->isSet = 0;
            pPartFlags->flags &= ~4;
        }
    }
}

/// A model unit linked or unlinked as it wants
template <typename Unit, typename Want>
void SyncUnitLink(Unit& unit, u64 linkedFlag, Want wantFlag, Want wants) {
    const bool isLinked = (unit.flags & linkedFlag) != 0;
    const bool wantsLinked = (wants & wantFlag) != 0;
    if (!isLinked && wantsLinked) {
        LinkModelUnit(unit.pUnit);
        unit.flags |= linkedFlag;
    } else if (isLinked && !wantsLinked) {
        UnlinkModelUnit(unit.pUnit);
        unit.flags &= ~linkedFlag;
    }
}

/// The request the actor's word holds, made by its function (a done one leaves the word)
void UpdateRequest(ActorFadeOwner& actor, const ActorFadeModelHolder& holder) {
    const ActorCalcBody* pBody = holder.pBody;
    if (pBody == nullptr || (pBody->requestFlags & ActorCalcBody::Mask_NoRequest) == ActorCalcBody::Flag_Defers) return;
    const u32 request = actor.request;
    const s32 kind = static_cast<s32>((request >> 2) & 0xf);
    bool isDone = false;
    switch (static_cast<RequestFunction>(request & RequestFunctionMask)) {
    case RequestFunction::C: isDone = RequestActorC(actor, kind); break;
    case RequestFunction::B: isDone = RequestActorB(actor, kind); break;
    case RequestFunction::A: isDone = RequestActorA(actor, kind); break;
    case RequestFunction::None: break;
    }
    if (isDone) nn::os::AtomicRef<u32>(actor.request).fetch_and(~RequestMask);
}

/// The model switch follows the actor's flags464 while it is awake and active, else it is turned off
void UpdateModelSwitch(ActorFadeOwner& actor, ActorModelSwitch& modelSwitch) {
    constexpr u8 SwitchOn = 1u << 2;
    bool isOn = false;
    if (!actor.IsAwake() || actor.state != ActorFadeOwner::State_Active) {
        if ((actor.flags519 & SwitchOn) == 0) return;
    } else {
        isOn = (actor.flags464 & 0x20) == 0;
        if (isOn == ((actor.flags519 & SwitchOn) != 0)) return;
    }
    ResetModelSwitch(&modelSwitch);
    modelSwitch.pActor->pModelHolder->pSwitchTarget->SetSwitch(isOn);
    actor.flags519 = (actor.flags519 & ~SwitchOn) | (isOn ? SwitchOn : 0);
}

bool IsAnyAttachmentBusy(const ActorFadeOwner& actor) {
    for (const ActorAttachment* pAttachment : actor.pAttachments) {
        if (pAttachment != nullptr && pAttachment->pState != nullptr &&
            (pAttachment->pState->flags & ActorAttachmentState::Flag_Idle) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool ActorCalcFlags::Test(u32 hash) const {
    if (words[0] == 0 && words[1] == 0 && words[2] == 0 && words[3] == 0) return false;
    const ActorCalcFlagTable* pFlagTable = pTable;
    if (pFlagTable == nullptr || pFlagTable->capacity == 0) return false;
    const u32 capacity = pFlagTable->capacity;
    const s32 start = static_cast<s32>(hash % capacity);
    s32 slot = start;
    do {
        const u32 key = pFlagTable->pHashes[slot];
        if (key == hash) {
            if (pFlagTable->pBits == nullptr) return false;
            const u8 bit = pFlagTable->pBits[slot];
            return ((words[bit >> 5] >> (bit & 0x1f)) & 1) != 0;
        }
        if (key == 0) return false;
        slot = slot + 1 < static_cast<s32>(capacity) ? slot + 1 : 0;
    } while (slot != start);
    return false;
}

void CalcActorModel(ActorFadeOwner& actor, const ActorCalcArgs& args) {
    const u32 frame = s_pGameFrame->frame;
    u32 flags = actor.calcFlags;
    if (actor.calcFrame != frame) flags = UpdateCalcFlags(actor, *args.pFlags, frame);
    if ((flags & ActorFadeOwner::CalcFlag_Skip) != 0) return;

    ActorCalcRates rates;
    if ((flags & ActorFadeOwner::CalcFlag_TimerStep) == 0) {
        rates = {args.rate, args.altStep};
    } else {
        rates = {gsys::s_pFrameTimer->stepRatio, gsys::s_pFrameTimer->starStep};
    }
    if ((flags & ActorFadeOwner::CalcFlag_ModelOnly) != 0 || (actor.flags464 & 3) != 0) {
        CalcModelOnly(actor, rates);
    } else {
        CalcComponents(actor, rates);
    }

    if ((actor.request & RequestFunctionMask) == 0 && (actor.flags760 & ActorFadeOwner::Flag760_EventSent) != 0) {
        SyncActorCalcFlag(actor);
    }
    if (ActorFadeModelHolder* pHolder = actor.pModelHolder) {
        if (ActorModelUnitA* pUnit = pHolder->pUnitA) {
            SyncUnitLink(*pUnit, ActorModelUnitA::Flag_Linked, ActorModelUnitA::Want_Linked, pUnit->wants2);
            pHolder = actor.pModelHolder;
        }
        if (pHolder != nullptr) {
            if (ActorModelUnitB* pUnit = pHolder->pUnitB) {
                SyncUnitLink(*pUnit, ActorModelUnitB::Flag_Linked, ActorModelUnitB::Want_Linked, pUnit->wants);
                pHolder = actor.pModelHolder;
            }
        }
        if (pHolder != nullptr) {
            UpdateRequest(actor, *pHolder);
            if (actor.pModelHolder != nullptr && actor.pModelHolder->pSwitch != nullptr) {
                UpdateModelSwitch(actor, *actor.pModelHolder->pSwitch);
            }
        }
    }

    if (actor.IsAwake() && !args.pFlags->Test(CalcHashAwakeQuiet)) actor.OnCalcUnflagged();

    ActorRecord* pRecord = actor.pRecord;
    if ((actor.flags4a8 & 1) != 0 && pRecord != nullptr && (pRecord->flags & ActorRecord::Flag_Linked) != 0 &&
        static_cast<u32>(actor.state - 7) > 4 && (actor.stateFlags & ActorFadeOwner::StateFlag_Deleting) == 0) {
        pRecord->flags &= ~ActorRecord::Flag_LinkPending;
        if (s_pPlacementManager != nullptr) UpdateActorLinkUnit(s_pPlacementManager->pLinkUnits, actor.pRecord);
        const ActorModelSwitch* pSwitch = actor.pModelHolder != nullptr ? actor.pModelHolder->pSwitch : nullptr;
        if (pSwitch != nullptr && pSwitch->linkState < 0) {
            actor.pRecord->flags &= ~ActorRecord::Flag_SwitchOff;
        } else {
            actor.pRecord->flags |= ActorRecord::Flag_SwitchOff;
        }
    }
    actor.flags4a8 &= ~1u;
    if ((actor.request & RequestFunctionMask) != 0 && (actor.flags760 & ActorFadeOwner::Flag760_EventSent) == 0) {
        SendActorEvent(actor, EventRequested, 2);
        actor.flags760 |= ActorFadeOwner::Flag760_EventSent;
    }

    if ((actor.calcFlags & (ActorFadeOwner::CalcFlag_PostCalc | ActorFadeOwner::CalcFlag_ModelOnly)) !=
        ActorFadeOwner::CalcFlag_PostCalc) {
        return;
    }
    if ((actor.calcFlags & ActorFadeOwner::CalcFlag_PostCalcAlways) != 0 || !IsAnyAttachmentBusy(actor)) {
        CalcActorPost(actor, args);
    }
    actor.calcFlags &= ~ActorFadeOwner::CalcFlag_PostCalc;
}

}  // namespace game
