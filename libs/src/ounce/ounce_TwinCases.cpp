// The cases of the functions whose calls differ in kind (ounce_Twin.h): a twin run with --cases takes samples of each
#include <cstring>

#include "engine/engine_Calls.h"
#include "game/game_ActorJobs.h"
#include "game/game_ActorModelCalc.h"
#include "game/game_ActorPost.h"
#include "game/game_PrecomputedCulling.h"
#include "game/game_RoomCulling.h"
#include "gsys/gsys_FrameTimer.h"
#include "ounce/ounce_Twin.h"

namespace ounce {

namespace {

using namespace game;

/// The bits of the conditions, the first condition's first
template <typename... Bools>
uint32_t ListBits(Bools... conditions) {
    uint32_t bits = 0, bit = 1;
    ((bits |= conditions ? bit : 0, bit <<= 1), ...);
    return bits;
}

constexpr const char* kJobCases[] = {"runs", "paused"};
uint32_t GetJobCase(const uint64_t* pArgs) {
    const auto& job = *reinterpret_cast<const ActorJob*>(pArgs[0]);
    const bool isPaused = job.pArgs->pFlags != nullptr && job.pArgs->pFlags->Test(job.pActor->pauseFlag);
    return ListBits(!isPaused, isPaused);
}

constexpr const char* kPostCases[] = {
    "kept near", "in a room", "in a hidden room", "in a numbered room", "in a hidden numbered room", "unit hidden by its room",
    "touching", "history", "linked contacts", "idle listener", "actions", "watches", "life", "water", "map shape", "asks to go"};
uint32_t GetPostCases(const uint64_t* pArgs) {
    constexpr uint32_t RoomCount = 200;
    const auto& actor = *reinterpret_cast<const ActorFadeOwner*>(pArgs[0]);
    const ActorFadeModelHolder* p = actor.pModelHolder;
    if (p == nullptr) return ListBits(actor.nearFrames > 0.0f);
    PrecomputedCulling* pCulling = s_pPrecomputedCulling;
    const bool isPlayer = p->pParts != nullptr;
    const bool isInRoom = actor.roomId != 0;
    const bool isNumbered = actor.roomIndex != 0 && actor.roomIndex < RoomCount;
    const bool hasShape = p->pBodyOwner != nullptr && p->pBodyOwner->pBodies != nullptr && p->pBodyOwner->pBodies->pMapShape != nullptr &&
                          (p->pBodyOwner->pBodies->pMapShape->flags & 5) == 1;
    return ListBits(actor.nearFrames > 0.0f, isInRoom, isInRoom && pCulling != nullptr && pCulling->IsHidden(actor.roomId), isNumbered,
                    isNumbered && pCulling != nullptr && pCulling->IsIndexHidden(actor.roomIndex),
                    p->pUnitA != nullptr && (p->pUnitA->roomFlags & ActorModelUnitA::RoomFlag_Hidden) != 0,
                    p->pContacts != nullptr && p->pContacts->HasAny(), p->pHistory != nullptr, p->pLinkedContacts != nullptr,
                    p->pIdleListener != nullptr, p->pActions != nullptr, p->pProcWatch != nullptr && p->pProcWatch->link.IsSet(),
                    p->pTouches != nullptr, p->pWetness != nullptr && !isPlayer, hasShape,
                    nn::util::HasAny(actor.calcFlags, ActorCalcFlag::IsDone));
}

constexpr const char* kModelCases[] = {"player", "attends to something", "attends to something with attack points", "slowed time",
                                       "low life",  "jumps", "giant sword's pouch", "linked part told", "rides", "equipment"};
uint32_t GetModelCases(const uint64_t* pArgs) {
    constexpr uint32_t KindJump = 0x22;
    const auto& actor = *reinterpret_cast<const ActorFadeOwner*>(pArgs[0]);
    const ActorFadeModelHolder* p = actor.pModelHolder;
    if (p == nullptr) return 0;
    const bool isPlayer = p->pParts != nullptr;
    const ActorAttention::Entry* pEntry = isPlayer && p->pAttention != nullptr ? p->pAttention->GetEntry() : nullptr;
    const auto* pTarget = pEntry != nullptr && pEntry->pTarget != nullptr ? reinterpret_cast<const ActorFadeOwner*>(pEntry->pTarget->pActor) : nullptr;
    const ActorActions::Action* pAction = isPlayer && p->pActions != nullptr ? p->pActions->pActions[0] : nullptr;
    const bool isLow = isPlayer && p->pTouches != nullptr && p->pTouches->pLife != nullptr && p->pTouches->pLife->value <= 4;
    const bool isPouch = p->pEquipment != nullptr && p->pEquipment->pParam != nullptr && p->pEquipment->pParam->IsPouchUser();
    const bool isTold = p->pLinkedPartB != nullptr && p->pLinkedPartB->pSource != nullptr &&
                        nn::util::HasAny(p->pLinkedPartB->pSource->flags, ActorLinkedPartFlag::Copied);
    return ListBits(isPlayer, pTarget != nullptr,
                    pTarget != nullptr && pTarget->pModelHolder != nullptr && pTarget->pModelHolder->pPositions != nullptr,
                    isPlayer && gsys::s_pFrameTimer->groupScale * gsys::s_pFrameTimer->groupRates[0].rate < 1.0f, isLow,
                    pAction != nullptr && pAction->kind == KindJump, isPouch, isTold, p->pRide != nullptr && p->pRide->link.IsSet(),
                    p->pEquipment != nullptr);
}

constexpr TwinCases kCases[] = {
    {"game::RunActorCalc", kJobCases, GetJobCase},
    {"game::CalcActorPost", kPostCases, GetPostCases},
    {"game::CalcActorModel", kModelCases, GetModelCases},
};

}  // namespace

const TwinCases* FindTwinCases(const char* pLabel) {
    for (const TwinCases& cases : kCases) {
        if (std::strcmp(cases.pLabel, pLabel) == 0) return &cases;
    }
    return nullptr;
}

}  // namespace ounce
