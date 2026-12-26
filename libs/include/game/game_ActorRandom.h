#pragma once

#include "nn/types.h"

namespace game {

struct ActorFadeOwner;
struct Proc;

/// Test-only (debug.rand=actor, DEVIATION(rand-actor-streams)): what the calling thread draws from the game's one generator
/// (engine::s_pRandom, whose draws the game's code has inlined) comes for as long as this is there from a generator of the
/// actor's own. It is seeded here from the actor's id, the step and the frame (counted from the anchor) and debug.seed, so
/// that what an actor draws follows neither the order of the job threads nor how often it was stepped before
class ActorRandomScope {
public:
    /// The steps that are not named by their slot in the actor's table
    static constexpr u32 Step_Calc = 0;         // the calc's look at the actor's presence and its requests
    static constexpr u32 Step_LateCalc = 2;
    static constexpr u32 Step_Making = 0x1000;  // from here on: the steps of its making, the same in any frame

    ActorRandomScope(const ActorFadeOwner& actor, u32 step);
    /// A step of any proc: nothing for one that is no actor
    ActorRandomScope(Proc& proc, u32 step);
    ~ActorRandomScope();
    ActorRandomScope(const ActorRandomScope&) = delete;
    ActorRandomScope& operator=(const ActorRandomScope&) = delete;

private:
    void Enter(const ActorFadeOwner& actor, u32 step);

    u64 m_Outer;
};

}  // namespace game
