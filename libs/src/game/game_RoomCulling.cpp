#include "game/game_RoomCulling.h"

#include <bit>
#include <cmath>

#include "engine/engine_Calls.h"
#include "game/game_ActorJudge.h"
#include "game/game_ActorModelUnits.h"
#include "game/game_ActorPost.h"
#include "game/game_PrecomputedCulling.h"
#include "game/game_SceneComponents.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelActorInfo.h"
#include "gsys/gsys_SceneResolution.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"

namespace game {

namespace {

constexpr s32 KindRoom = 1;   // of a request to stop: its room is not seen

/// ActorFadeOwner::roomFlags
enum RoomFlag : u8 {
    RoomFlag_KeepsRoom = 1u << 2,    // its room is not looked for
    RoomFlag_NoQuery = 1u << 3,
    RoomFlag_Update = 1u << 5,       // looked for again, moved or not
};

constexpr u32 NoPositionBits = 0x7fc00000;
bool IsSet(const nn::util::Float3& position) { return std::bit_cast<u32>(position.x) != NoPositionBits; }
nn::util::Float3 OrZero(const nn::util::Float3& value) { return IsSet(value) ? value : nn::util::Float3{}; }

const RoomMap* GetRoomMap() {
    return static_cast<const RoomMap*>(
        s_pSceneComponents->Get(SceneComponents::Index_Rooms, engine::MakeTypeObject(pRoomMapType, pSceneComponentTypeVtable)));
}

/// Whether the demo that plays ends
bool IsAnyDemoEnding() {
    const gsys::PlayingEvent* pEvent = gsys::s_pEventManager->pPlaying;
    if (pEvent == nullptr || pEvent->ppDemos == nullptr || pEvent->demoCount < 1 ||
        pEvent->current >= static_cast<u32>(pEvent->demoCount)) {
        return false;
    }
    const gsys::EventDemo* pDemo = pEvent->ppDemos[pEvent->current];
    return pDemo != nullptr && pDemo->pSequence->IsEnding();
}

/// Whether what the actor does keeps it whatever its room: what it watches while nothing carries it, its state, its actions
bool IsKept(const ActorFadeModelHolder& holder) {
    if (holder.pProcWatch != nullptr && holder.pProcWatch->link.IsSet() && holder.pProcWatch->link.IsAlive()) {
        const ProcLink* pLink = GetFollowedLink(*holder.pUnitA);
        if (pLink == nullptr || !pLink->IsAlive()) return true;
    }
    if (const ActorActions* pActions = holder.pActions) {
        const ActorActions::State& state = pActions->GetState();
        if ((state.flagsB & ActorActions::StateFlagB_KeepsActor) != 0) return true;
        if (holder.pComponent170 == nullptr) return false;
        const u32 flags = pActions->GetActionFlags();
        if ((flags & ActorActions::ActionFlag_KeepsActor) != 0) return true;
        const bool isFree = (flags & ActorActions::ActionFlag_FreesActor) != 0 || (state.flagsA & ActorActions::StateFlag_InView) == 0 ||
                            pActions->mode == ActorActions::Mode_Free ||
                            (holder.pComponent1c0 != nullptr && holder.pComponent1c0->FreesActor()) || (s_pActorActionsState->flags & 1) != 0;
        if (!isFree) return true;
    }
    return holder.pComponent170 != nullptr && (holder.pComponent170->flags & ActorComponent170::Flag_KeepsActor) != 0;
}

bool HasMoved(const ActorFadeOwner& actor, const RoomMap& map) {
    constexpr f32 MaxDistance = 1.0f;   // on each axis
    if (nn::os::AtomicRef<u32>(const_cast<u32&>(map.revision)).load(nn::os::MemoryOrder_Acquire) != actor.roomRevision || !IsSet(actor.roomPosition)) {
        return true;
    }
    return !(std::fabs(actor.roomPosition.x - actor.position.x) <= MaxDistance &&
             std::fabs(actor.roomPosition.y - actor.position.y) <= MaxDistance &&
             std::fabs(actor.roomPosition.z - actor.position.z) <= MaxDistance);
}

/// The actor's room for where it stands now
void UpdateRoom(ActorFadeOwner& actor, const RoomMap& map, const ActorWetness* pWetness) {
    if ((actor.roomFlags & RoomFlag_Update) == 0 && !HasMoved(actor, map)) return;
    if ((actor.roomFlags & RoomFlag_KeepsRoom) == 0) {
        actor.roomId = map.FindRoom(actor.position);
        if (pWetness != nullptr) actor.roomIndex = pWetness->roomIndex;
    }
    if ((actor.roomFlags & RoomFlag_NoQuery) == 0) {
        if (pWetness != nullptr) return;
        if (ActorRoomQuery* pQuery = actor.pRoomQuery) {
            pQuery->Ask(actor.position, {actor.rotation[0].y, actor.rotation[1].y, actor.rotation[2].y});
            if (nn::os::AtomicRef<s32>(pQuery->state).load(nn::os::MemoryOrder_Relaxed) > 0) return;
        }
    }
    actor.roomPosition = OrZero(actor.position);
    actor.roomRevision = map.revision;
    actor.roomFlags &= static_cast<u8>(~RoomFlag_Update);
}

/// Whether the actor's room is not seen; `byIndex`: by the room's number, too
bool IsRoomHidden(const ActorFadeOwner& actor, bool byIndex) {
    constexpr u32 IndexCount = 200;
    PrecomputedCulling* pCulling = s_pPrecomputedCulling;
    if (byIndex && actor.roomIndex < IndexCount && pCulling->IsIndexHidden(actor.roomIndex)) return true;
    return actor.roomId != 0 && pCulling != nullptr && pCulling->IsHidden(actor.roomId);
}

}  // namespace

bool Room::Contains(const nn::util::Float3& position) const {
    constexpr f32 HalfSize = 0.5f;
    const f32 x = position.x - center.x;
    const f32 y = position.y - center.y;
    const f32 z = position.z - center.z;
    const f32 w = 0.0f - center.w;
    if (!((z * z + x * x) + (w * w + y * y) <= radius2)) return false;
    const auto isInside = [&](f32 nn::util::Float4::*pRow) {
        const f32 value = nn::util::math::fma(toBox[2].*pRow, position.z,
                                              nn::util::math::fma(toBox[1].*pRow, position.y,
                                                                  nn::util::math::fma(toBox[0].*pRow, position.x, toBox[3].*pRow)));
        return std::fabs(value) <= HalfSize;
    };
    return isInside(&nn::util::Float4::x) && isInside(&nn::util::Float4::y) && isInside(&nn::util::Float4::z) &&
           isInside(&nn::util::Float4::w);
}

u64 RoomMap::FindRoom(const nn::util::Float3& position) const {
    for (s32 i = 0; i < listCount; ++i) {
        for (s16 index = pFirstRooms[i]; index >= 0; index = pRooms[index].next) {
            const Room& room = pRooms[index];
            if ((room.flags & Room::Flag_Off) == 0 && room.Contains(position)) return room.id;
        }
    }
    return 0;
}

void ActorRoomQuery::Ask(const nn::util::Float3& newPosition, const nn::util::Float3& newUp) {
    nn::os::AtomicRef<s32> atomicState(state);
    s32 old = State_Ready;
    if (!atomicState.compare_exchange_strong(old, State_Writing)) return;
    position = OrZero(newPosition);
    up = OrZero(newUp);
    old = State_Writing;
    atomicState.compare_exchange_strong(old, State_Ready);
}

void UpdateRoomCulling(ActorFadeOwner& actor) {
    constexpr u32 Period = 10;
    constexpr u32 NoRoomCulling = 1u << 20;   // flags4a8
    constexpr u32 TellsSkipped = 1u << 7;     // flags464
    ActorModelUnitA* pUnit = actor.pModelHolder != nullptr ? actor.pModelHolder->pUnitA : nullptr;
    const RoomMap* pMap = GetRoomMap();
    const PlayerComponent1f* pPlayer = GetPlayerComponent1f();
    const bool byIndex = pPlayer != nullptr && (pPlayer->unk9bc & 1) != 0 && (pPlayer->unk9bd & 1) == 0;
    if (pMap == nullptr || nn::util::HasAny(actor.calcFlags, ActorCalcFlag::NoRoomCulling | ActorCalcFlag::TimerStep) ||
        (actor.flags4a8 & NoRoomCulling) != 0) {
        return;
    }
    if (gsys::GetTaggedFiles().HasTag(actor.pSlot->pInfo->tagIndex, gsys::s_TagIndices[gsys::Tag_RoomCullingIgnore])) return;
    if (!byIndex && IsAnyDemoEnding() && (pMap->flags & RoomMap::Flag_KeepsDemoActors) == 0) {
        if (pUnit != nullptr) pUnit->roomFlags &= ~(ActorModelUnitA::RoomFlag_Hidden | ActorModelUnitA::RoomFlag_Skipped);
        return;
    }
    const ActorFadeModelHolder* pHolder = actor.pModelHolder;
    if (pHolder != nullptr && IsKept(*pHolder)) return;

    const bool isDue = s_pGameFrame->frame % Period == actor.id % Period;
    if (isDue || (actor.roomFlags & RoomFlag_Update) != 0) UpdateRoom(actor, *pMap, pHolder != nullptr ? pHolder->pWetness : nullptr);

    if (pUnit == nullptr) {
        if (!isDue || !IsRoomHidden(actor, byIndex)) return;
    } else {
        if (isDue) {
            pUnit->roomFlags &= ~(ActorModelUnitA::RoomFlag_Hidden | ActorModelUnitA::RoomFlag_Skipped);
            if (IsRoomHidden(actor, byIndex)) {
                pUnit->roomFlags |= ActorModelUnitA::RoomFlag_Hidden;
                const bool isSkipped = (pMap->flags & RoomMap::Flag_SkipsAll) == RoomMap::Flag_SkipsAll && (actor.flags464 & TellsSkipped) != 0;
                if (isSkipped) pUnit->roomFlags |= ActorModelUnitA::RoomFlag_Skipped;
            }
        }
        if (!nn::util::HasAny(pUnit->wants2, ActorUnitWant::StopsActor)) return;
    }
    if (byIndex) {
        RequestActorC(actor, KindRoom);
    } else {
        RequestActorE(actor, KindRoom);
    }
}

}  // namespace game
