#pragma once
// The model state of an actor (ActorFadeModel): what its models' materials show of it, taken from the actor it is linked to
// where it asks for that

#include "engine/engine_Boundary.h"
#include "game/game_ActorModelFade.h"

namespace gsys {
struct LocalShadowLight;
}

namespace game {

/// The parts of the state another actor's model can take over (a bit for each in ActorFadeModel::inheritedParts, written)
enum class ActorModelPart : u32 {
    Hidden = 0,
    BlendColorA = 1,
    Unk74 = 2,
    Casts = 3,
    BlendColorB = 5,
    Alpha = 6,
    ShownMax = 7,
    ShownKind = 8,
    FirstView = 9,
    Shown = 10,
    Damage = 11,
    Stun = 12,
    ShadowLight = 13,
    SmallView = 14,
    Petrified = 15,
    Erosion = 16,
    RainWet = 17,
    RainWetMask = 18,
    WaterWet = 19,
    CharaLight = 20,
    Warp = 21,
    WarpKind = 22,
    StopEffect = 23,
    Caustics = 24,
    Dirt = 25,
};

/// The state's step of the frame (actor_model_state_update): taken over from the linked actor's, stepped, and what changed
/// of it written to the models of the actor and of its walk list; the models' place, their probe point and their shadow
void UpdateActorModelState(ActorFadeModel& model);
/// The model appears or goes from the start again (actor_model_fade_restart)
void RestartActorModelFade(ActorFadeModel& model);

/// The length of the actor's shadow by what lies below it: of a shadow straight below, and in a dungeon. The game's: they
/// cast rays in the physics' world
GUEST_CALL() void CalcShadowLengthBelow(gsys::LocalShadowLight& light, const nn::util::Float3& position,
                                        const nn::util::Float3& boundsMin);
GUEST_CALL() void CalcShadowLengthInDungeon(gsys::LocalShadowLight& light, const nn::util::Float3& position,
                                            const nn::util::Float3& boundsMin);

}  // namespace game
