#pragma once
// Where the player's attacks go on an actor (the component +0x128, of game::component::ActorPositionCalculatorParam)

#include "engine/engine_Boundary.h"
#include "game/game_ActorModelFade.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "settings/ActorPositionCalculatorParam.h"
#include "settings/ActorPositionData.h"

namespace game {

/// Who a point is for (AttackPoint::CharactorSizeType)
enum class AttackerSize : s32 { Any = 0, Child = 1, Adult = 2 };

/// The point found: where it is, less the distance it can be attacked from
struct NearestAttackPoint {
    nn::util::Float3 position;
    nn::util::Float3 direction;     // from the attacker
    f32 distance;                   // from the attacker to `position`
};

struct GUEST_CLASS() ActorPositions {
    /// The object as the class of the type object, else null
    GUEST_VIRTUAL(0x0) const ActorPositions* Cast(const void* pType) const;

    /// What a point is measured from
    struct Origin {
        u8 reserved00[0x28];
        s16 model;                                      // +0x28: of the actor's group; -1 (or no bone): the actor itself
        s16 bone;                                       // +0x2a
        u8 reserved2c[4];
    };

    u8 reserved000[0x18];
    const ActorFadeOwner* pActor;                       // +0x018
    u8 reserved020[0x38 - 0x20];
    nn::util::Float3 attackPosition;                    // +0x038: NaN: none
    u8 reserved044[0x848 - 0x44];
    u32 disabledA[4];                                   // +0x848: a bit for each point: not looked at
    u32 disabledB[4];                                   // +0x858: likewise
    u32 count;                                          // +0x868: the points
    const Origin* pOrigins;                             // +0x870
    u8 reserved878[0x898 - 0x878];
    u32 fixedCount;                                     // +0x898
    const nn::util::Float3* pFixedPositions;            // +0x8a0: a point's place instead (NaN: none)
    const component::ActorPositionCalculatorParam* pParam;   // +0x8a8

    /// The attack point nearest to the attacker's place. False: there is none
    bool FindNearestAttackPoint(NearestAttackPoint* pOut, const nn::util::Float3& attacker, AttackerSize size) const;

private:
    nn::util::Float3 CalcPosition(const apc::ActorPositionData& data, u32 index) const;
};
static_assert(sizeof(ActorPositions::Origin) == 0x30);
static_assert(NN_OFFSETOF(ActorPositions, attackPosition) == 0x38);
static_assert(NN_OFFSETOF(ActorPositions, disabledA) == 0x848);
static_assert(NN_OFFSETOF(ActorPositions, count) == 0x868);
static_assert(NN_OFFSETOF(ActorPositions, fixedCount) == 0x898);
static_assert(NN_OFFSETOF(ActorPositions, pParam) == 0x8a8);

/// Where the player attacks the target: its attack position or its nearest attack point, whichever is nearer; the actor's
/// place without either. False: there is none (the place is NaN)
bool CalcAttackPosition(nn::util::Float3* pOut, const ActorFadeOwner& player, const ActorFadeOwner& target);

extern const void* pActorPositionsType;
extern const void* const pActorPositionsTypeVtable[];

}  // namespace game
