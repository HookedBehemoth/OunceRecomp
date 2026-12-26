#pragma once
// An actor's frame on the job threads: its jobs, one a phase (ActorFadeOwner::pJobs), and what runs them. Each job calls the
// actor's step of the phase with the frame's steps times its time group's rate (gsys::TimeGroupScope)

#include "engine/engine_Boundary.h"
#include "game/game_ActorModelFade.h"

namespace game {

/// The first phase: the actor's own look at the frame, its request to sleep, the step before the calc
GUEST_REPLACE() void RunActorPreCalc(ActorJob& job, engine::TaskContext* pContext);
/// The calc; for an actor paused by the frame's flags its presence instead: its stamp and its request to go away
GUEST_REPLACE() void RunActorCalc(ActorJob& job, engine::TaskContext* pContext);
GUEST_REPLACE() void RunActorPostCalc(ActorJob& job, engine::TaskContext* pContext);
/// The last phase; in a frame in which one of the actor's jobs was not due also ActorFadeOwner::CalcBetween
GUEST_REPLACE() void RunActorLateCalc(ActorJob& job, engine::TaskContext* pContext);

/// The jobs of a phase and a group of actors, which several job threads take from at once
struct ActorJobList {
    u8 reserved00[0x28];
    ActorJobNode* pEnd;                      // +0x28
    ActorJobNode* pNext;                     // +0x30: the first that none has taken; null: none is left
    s32 count;                               // +0x38
    u32 frame;                               // +0x3c

    /// The next job for the calling thread, or null
    ActorJobNode* Take();
};
static_assert(NN_OFFSETOF(ActorJobList, pEnd) == 0x28);
static_assert(NN_OFFSETOF(ActorJobList, frame) == 0x3c);

/// Runs jobs of the list, those that are due this frame, until none is left
GUEST_REPLACE() void RunActorJobs(ActorJobList& list, engine::TaskContext* pContext);

}  // namespace game
