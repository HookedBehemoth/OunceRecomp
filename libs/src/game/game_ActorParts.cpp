// Steps of an actor's components: the part list's kinds, and what the actor rides
#include <bit>
#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_Job.h"
#include "game/game_ActorModelCalc.h"
#include "game/game_ActorPost.h"
#include "game/game_AttackPoints.h"
#include "game/game_GameData.h"
#include "game/game_PrecomputedCulling.h"
#include "game/game_SettingsRows.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Atomic.h"
#include "settings/RidableSeatParam.h"

namespace game {

namespace {

constexpr u32 NoPosition = 0x7fc00000;   // the NaN in x that says so

bool IsNone(const nn::util::Float3& v) { return std::bit_cast<u32>(v.x) == NoPosition; }
void SetNone(nn::util::Float3& v) { v.x = std::bit_cast<f32>(NoPosition); }

/// Whether the actor attends to something (one without a part list: always)
bool HasAttention(const ActorFadeModelHolder* pHolder) {
    return pHolder == nullptr || pHolder->pParts == nullptr || pHolder->pAttention->GetEntry() != nullptr;
}

/// A link's actor, the holder's use lock held while it is there when the game asks for it
class LinkedActor {
public:
    explicit LinkedActor(const ProcLink& link) {
        if (link.IsSet()) m_pActor = reinterpret_cast<const ActorFadeOwner*>(const_cast<ProcLink&>(link).Acquire(&m_pUseLock));
    }
    ~LinkedActor() {
        if (m_pUseLock != nullptr) nn::os::UnlockMutex(m_pUseLock);
    }
    LinkedActor(const LinkedActor&) = delete;
    LinkedActor& operator=(const LinkedActor&) = delete;

    const ActorFadeOwner* Get() const { return m_pActor; }

private:
    const ActorFadeOwner* m_pActor = nullptr;
    nn::os::MutexType* m_pUseLock = nullptr;
};

/// Whether the actor's row of the table of the pouch's actors has the tag
bool HasActorTag(const ActorFadeOwner& actor, const char* pTag) {
    if (s_pPouchActorTables->pActors == nullptr) return false;
    const PouchActorRow* pRow = FindPouchActorRow(s_pPouchActorTables->pActors, &actor.pActorName);
    if (pRow == nullptr || pRow->pTags == nullptr) return false;
    const size_t length = std::strlen(pTag);
    for (const char* p = pRow->pTags;;) {
        const size_t n = std::strcspn(p, ",");
        if (n == length && std::strncmp(p, pTag, n) == 0) return true;
        if (p[n] == 0) return false;
        p += n + 1;
    }
}

bool IsTouching(const ActorFadeModelHolder& holder) {
    return holder.pContacts != nullptr && holder.pContacts->pListB != nullptr && holder.pContacts->pListB->count > 0;
}

/// Few hearts left of those the player has
bool IsLifeLow(const ActorTouches& touches) {
    const s32 life = touches.pLife != nullptr ? touches.pLife->value : 0;
    const s32 most = touches.pMostLife != nullptr ? touches.pMostLife->value : 0;
    const s32 low = most < 21 ? 4 : most < 41 ? 6 : most < 61 ? 8 : 10;
    return life <= low;
}

}  // namespace

const ActorAttention::Entry* ActorAttention::GetEntry() {
    if ((state & ~1u) != 2) return nullptr;
    nn::os::LockMutex(&mutex);
    const Entry* const pEntry = count != 0 ? ppEntries[0] : nullptr;
    nn::os::UnlockMutex(&mutex);
    return pEntry;
}

void UpdateSlowTimeCollision(const ActorPartList& parts) {
    constexpr u32 Flag_CollisionOut = 1u << 2;
    constexpr u8 FlagE51_StaysOut = 1u << 7;
    auto& physics = *static_cast<engine::PhysicsSystem*>(engine::pPhysicsSystem);
    const u32 flags = physics.flags;
    if (gsys::s_pFrameTimer->groupScale * gsys::s_pFrameTimer->groupRates[0].rate < 1.0f) {
        physics.flags = flags | Flag_CollisionOut;
        if ((flags & Flag_CollisionOut) == 0) SetSlowTimeCollision(&physics, false);
    } else if ((parts.flagsE51 & FlagE51_StaysOut) == 0) {
        physics.flags = flags & ~Flag_CollisionOut;
        if ((flags & Flag_CollisionOut) != 0) SetSlowTimeCollision(&physics, true);
    }
}

void UpdateAttackTarget(ActorPartList& parts) {
    SetNone(parts.targetPosition);
    SetNone(parts.attackPosition);
    const ActorFadeOwner& actor = *parts.pActor;
    if (!HasAttention(actor.pModelHolder)) return;
    const ActorAttention::Entry* pEntry = actor.pModelHolder->pAttention->GetEntry();
    if (pEntry == nullptr || pEntry->pTarget == nullptr || pEntry->pTarget->pActor == nullptr) return;

    ProcLink link;
    link.SetProc(pEntry->pTarget->pActor, 0);
    {
        const ProcHandle handle(link, engine::MakeTypeObject(pActorType, pActorTypeVtable));
        if (const auto* pTarget = reinterpret_cast<const ActorFadeOwner*>(handle.GetProc())) {
            if (!IsNone(pTarget->position)) parts.targetPosition = pTarget->position;
            nn::util::Float3 position;
            if (CalcAttackPosition(&position, actor, *pTarget) && !IsNone(position)) parts.attackPosition = position;
        }
    }
    link.Release();
}

void StepPartListC(ActorPartList& parts) {
    constexpr u32 Flag30_Unk10 = 1u << 10;
    enum Kind : u32 { Kind_Jump = 0x22, Kind_Unk88 = 0x88, Kind_UnkEa = 0xea };
    if (!IsNone(parts.nextPosition)) {
        parts.position = parts.nextPosition;
        SetNone(parts.nextPosition);
    } else {
        SetNone(parts.position);
    }
    const ActorActions::Action* pAction = parts.pActor->pModelHolder->pActions->pActions[0];
    u32 kind = 0;
    if (pAction != nullptr) kind = pAction->kind == ActorActions::KindCount ? pAction->baseKind : pAction->kind;
    const bool isSet = (parts.flagsE56 & 2) != 0 || (parts.flagsE58 & 1) != 0 || kind == Kind_UnkEa || kind == Kind_Unk88 ||
                       (kind == Kind_Jump && !IsJumpInReach(&parts));
    parts.flags30 = isSet ? parts.flags30 | Flag30_Unk10 : parts.flags30 & ~Flag30_Unk10;
}

void UpdatePartStatus(ActorPartList& parts) {
    using Status = ActorPartStatus;
    constexpr u32 FlagE58_Unk18 = 1u << 18;
    constexpr u32 StepFlag7 = 1u << 7;
    constexpr u32 ReportedStates = 0x56;   // of the controller's: 1, 2, 4 and 6
    const ActorFadeOwner& actor = *parts.pActor;
    const ActorFadeModelHolder& holder = *actor.pModelHolder;
    const auto set = [&](Status status, bool isSet) { parts.status = isSet ? parts.status | status : parts.status & ~status; };
    set(Status::HasAttention, HasAttention(&holder));
    set(Status::Unk1, (parts.flagsE58 & FlagE58_Unk18) != 0);
    set(Status::StepFlag7, (parts.stepFlags & StepFlag7) != 0);
    set(Status::InDeepWater, IsPlayerInDeepWater(&actor));
    set(Status::LowLife, IsLifeLow(*holder.pTouches));
    set(Status::Unk5, parts.unk191c != 0);
    if (parts.unk1b71 != 1) {
        set(Status::Unk8, false);
    } else if (!nn::util::HasAny(parts.status, Status::Unk8)) {
        set(Status::Unk8, true);
        parts.unk1b71 = 0;
    }
    const PlayerController& controller = *FindPlayerController(holder.pBodyOwner->pBodies->pControllers);
    set(Status::NotControlled, (controller.flags22a & 1) == 0 || (controller.flags90 >> 5 & 1) != 0);
    set(Status::ControllerStates, controller.state <= 6 && (ReportedStates >> controller.state & 1) != 0);
}

void CalcEquipment(const ActorEquipment& equipment) {
    constexpr u8 UiFlag_Unk0 = 1u << 0;
    constexpr u8 UiFlag_Unk1 = 1u << 1;
    constexpr u32 PartKind_Unk22 = 0x22;
    if (equipment.pParam == nullptr || !equipment.pParam->IsPouchUser()) return;
    {
        const LinkedActor weapon(equipment.weapon);
        const ActorFadeOwner* pActor = weapon.Get();
        if (pActor != nullptr && HasActorTag(*pActor, "SwordGiant") && pActor->pModelHolder != nullptr &&
            IsTouching(*pActor->pModelHolder)) {
            s_pUiSingleton->giantSwordFlags |= UiFlag_Unk0;
        }
    }
    const LinkedActor other(equipment.other);
    const ActorFadeModelHolder* pHolder = other.Get() != nullptr ? other.Get()->pModelHolder : nullptr;
    if (pHolder != nullptr && pHolder->pPartFlags != nullptr && pHolder->pPartFlags->kind == PartKind_Unk22 && IsTouching(*pHolder)) {
        s_pUiSingleton->giantSwordFlags |= UiFlag_Unk0 | UiFlag_Unk1;
    }
}

void SaveLinkedPartB(const ActorLinkedPartB& part) {
    // (hashes of the game data's names; the names are not known)
    constexpr u32 Struct = 0x060890b0;
    constexpr u32 Member_State = 0x4ddca41c;
    constexpr u32 Member_Value = 0X830D4715;
    enum State : u32 {
        State_None = 0xB6EEDE09,
        State_Mode1 = 0x53711589,
        State_Mode2 = 0xD1B7E25F,
        State_Linked = 0xDFA25D8E,
        State_LinkedOther = 0x9A28A002,
        State_Mode4 = 0x564c1824,
    };
    constexpr u64 OtherLinks = 0x200000c0000000;   // bits 30, 31 and 53 of the state
    const GameData& data = GetGameData();
    const auto* pStruct = data.FindStruct(Struct);
    if (pStruct == nullptr) return;
    const GameDataStructHandle handle = {pStruct, 0, static_cast<u8>(pStruct->count > 1)};
    const auto save = [&](State state) { SetGameDataEnum(&data, state, &handle, Member_State); };

    const u8 stage = part.stage < 3 ? part.stage : 0;
    if ((part.flagsD91 & 1) != 0 && (part.flags7eb >> 2 & 1) == 0 && stage != 2) {
        const bool isStage1 = stage == 1;
        if (part.mode == 3) {
            if ((static_cast<u64>(part.state) & OtherLinks) != 0) {
                save(State_LinkedOther);
            } else if (nn::util::HasAny(part.state, ActorLinkedPartState::Linked)
                               ? nn::util::HasAny(part.state, ActorLinkedPartState::LinkedIdle) : isStage1) {
                return save(State_Linked);
            }
        } else if (isStage1 && (part.mode == 1 || part.mode == 2 || part.mode == 4)) {
            return save(part.mode == 1 ? State_Mode1 : part.mode == 2 ? State_Mode2 : State_Mode4);
        }
    }
    save(State_None);
    SetGameDataFloat(0.0f, &data, &handle, Member_Value);
}

void StepPartListD(ActorPartList& parts) {
    constexpr u32 NoDegrees = 0x7fc00000;   // the NaN that says so
    constexpr f32 MinStickLength = 0.05f;
    constexpr f32 DegreesPerRadian = 57.29578f;
    constexpr u32 StepFlag7 = 1u << 7;
    constexpr u32 StepFlagTakesKinds = 1u << 8;
    constexpr u64 StatesWithKinds = 0x40075;   // (of the part list's states; their names are not known)

    const ActorFadeModelHolder& holder = *parts.pActor->pModelHolder;
    const ActorBehavior& behavior = *holder.pBrain->pRunner->pBehavior;
    parts.kindA = ActorPartList::NoKind;
    parts.kindB = ActorPartList::NoKind;
    parts.stickDegrees = std::bit_cast<f32>(NoDegrees);
    parts.isStepFlag7 = (parts.stepFlags & StepFlag7) != 0;
    if (*parts.pStickLength > MinStickLength) {
        const f32 degrees = *parts.pStickAngle * DegreesPerRadian;
        parts.stickDegrees = std::bit_cast<u32>(degrees) == NoDegrees ? 0.0f : degrees;
    }

    const ActorBehaviorValues& values = *behavior.pValues;
    if ((*holder.pParts->pStates & StatesWithKinds) != 0 && (parts.stepFlags & StepFlagTakesKinds) != 0) {
        const auto getKind = [&](s32 index) {
            const s32 kind = values.GetEnum(index);
            return kind == ActorPartList::NoKind ? 0 : kind;
        };
        parts.kindA = getKind(parts.kindAIndex);
        parts.kindB = getKind(parts.kindBIndex);
    }
    parts.value134 = values.GetFloat(parts.value134Index);
}

RidableType GetRiddenType(const ActorRide& ride) {
    if (ride.linkKind != 1 || !ride.link.IsAlive()) return RidableType::None;
    const ProcHandle handle(ride.link, engine::MakeTypeObject(pActorType, pActorTypeVtable));
    const auto* pActor = reinterpret_cast<const ActorFadeOwner*>(handle.GetProc());
    // (the game's answer without a seat: the first kind)
    if (pActor == nullptr || pActor->pModelHolder == nullptr) return RidableType{};
    const ActorRidable* pRidable = pActor->pModelHolder->pRidable;
    if (pRidable == nullptr || ride.seat < 0 || ride.seat >= pRidable->seatCount) return RidableType{};

    const ActorSeat& seat = *pRidable->ppSeats[ride.seat];
    auto* pResource = seat.pRidable->pParamResource;
    nn::os::AtomicRef<u32>(pResource->refCount).fetch_add(1);
    const component::RidableParam& param = *pResource->pParam;
    // (the engine's counted resources share the stage parameter resource's layout and release)
    gsys::ReleaseStageResource(reinterpret_cast<gsys::GameBancParamResource*>(pResource), gsys::s_pReleaseQueue);
    return static_cast<RidableType>(param.Seats().At(seat.paramIndex).RidableType());
}

}  // namespace game
