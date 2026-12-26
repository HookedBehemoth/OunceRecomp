// Steps of an actor's components: the part list's kinds, and what the actor rides
#include <bit>

#include "engine/engine_Calls.h"
#include "game/game_ActorModelCalc.h"
#include "gsys/gsys_Env.h"
#include "nn/os/os_Atomic.h"
#include "settings/RidableSeatParam.h"

namespace game {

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
