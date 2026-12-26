#pragma once
// The last part of an actor's calc: whether it stays there, what its bodies touch, whether its room is seen

#include "engine/engine_Boundary.h"
#include "game/game_ActorModelCalc.h"
#include "game/game_ActorModelFade.h"
#include "game/game_ActorModelUnits.h"
#include "game/game_ProcLink.h"
#include "game/game_TaskQueue.h"
#include "nn/types.h"

namespace game {

/// The effects' and the sounds' queue of users
struct XLinkUserQueue {
    u8 reserved00[0x70];
    TaskQueue<ActorXLinkUser> users;                    // +0x70
};
static_assert(NN_OFFSETOF(XLinkUserQueue, users) == 0x70);
extern XLinkUserQueue* const s_pEffectUserQueue;
extern XLinkUserQueue* const s_pSoundUserQueue;

/// What touches an actor (or what it touches): a proc and what is known of the contact
struct GUEST_CLASS() ActorTouch {
    /// Forgets it
    GUEST_VIRTUAL(0x20) void Reset();

    static constexpr u32 KeptFirst = 0xffffbff0;        // the state's bits the first and the second clear leave
    static constexpr u32 KeptSecond = 0xfffc410f;

    u8 reserved00[0x14];
    s32 count;                                          // +0x14
    s32 requestCount;                                   // +0x18: atomic
    u8 reserved1c[0x28 - 0x1c];
    ProcLink link;                                      // +0x28
    u64 unk40;                                          // +0x40
    u8 reserved48[0x68 - 0x48];
    u32 unk68;                                          // +0x68
    u8 reserved6c[0xa8 - 0x6c];
    u32 state;                                          // +0xa8
    u32 unkac[2];                                       // +0xac
    u32 unkb4[2];                                       // +0xb4
    u16 unkbc;                                          // +0xbc
    u8 unkbe;                                           // +0xbe
    u8 unkbf;                                           // +0xbf
    u16 unkc0;                                          // +0xc0

    /// Reset, and nothing counted
    void ResetCounts();
    /// What Reset clears but the tree behind it
    void Clear();
};
static_assert(NN_OFFSETOF(ActorTouch, link) == 0x28);
static_assert(NN_OFFSETOF(ActorTouch, unk68) == 0x68);
static_assert(NN_OFFSETOF(ActorTouch, state) == 0xa8);
static_assert(NN_OFFSETOF(ActorTouch, unkc0) == 0xc0);

/// The component +0x2b8: what an actor touches
struct ActorTouches {
    static constexpr u8 Flag_KeepsLinks = 1u << 0;      // flags1a0
    enum Flag : u32 {
        Flag_Unk3 = 1u << 3,
        Flag_Unk8 = 1u << 8,
        Flag_IsAlive = 1u << 10,
    };
    struct Life {
        u8 reserved00[8];
        s32 value;                                      // +0x08
    };

    u8 reserved0000[0x90];
    ProcLink links[3];                                  // +0x0090
    u64 unkd8[4];                                       // +0x00d8
    u8 reserved00f8[0x1a0 - 0xf8];
    u8 flags1a0;                                        // +0x01a0
    u8 reserved01a1[0x210 - 0x1a1];
    ActorTouch touchA;                                  // +0x0210
    u8 reserved02d8[0x1338 - 0x2d8];
    ActorTouch touchB;                                  // +0x1338: its count and Reset are looked at
    u8 reserved1400[0x18c0 - 0x1400];
    ActorTouch touchC;                                  // +0x18c0: the same
    u8 reserved1988[0x1ae0 - 0x1988];
    ActorTouch last;                                    // +0x1ae0
    u8 reserved1ba8[0x1c10 - 0x1ba8];
    const Life* pLife;                                  // +0x1c10
    const Life* pMostLife;                              // +0x1c18
    u8 reserved1c20[0x1d18 - 0x1c20];
    u32 flags;                                          // +0x1d18: Flag

    /// Nothing is touched any more
    void Reset();
};
static_assert(NN_OFFSETOF(ActorTouches, links) == 0x90);
static_assert(NN_OFFSETOF(ActorTouches, unkd8) == 0xd8);
static_assert(NN_OFFSETOF(ActorTouches, touchB) == 0x1338);
static_assert(NN_OFFSETOF(ActorTouches, touchC) == 0x18c0);
static_assert(NN_OFFSETOF(ActorTouches, last) == 0x1ae0);
static_assert(NN_OFFSETOF(ActorTouches, pLife) == 0x1c10);
static_assert(NN_OFFSETOF(ActorTouches, pMostLife) == 0x1c18);
static_assert(NN_OFFSETOF(ActorTouches, flags) == 0x1d18);

/// The frame's steps with its flags, as the bodies' components take them
struct ActorBodyRates : ActorCalcRates {
    const ActorCalcFlags* pFlags;                       // +0x8
};
static_assert(NN_OFFSETOF(ActorBodyRates, pFlags) == 0x8);

/// The component +0x3b8: the contacts of an actor's bodies
struct ActorContacts {
    struct List {
        u8 reserved00[0x18];
        s32 count;                                      // +0x18
    };

    u8 reserved00[0x68];
    const List* pListA;                                 // +0x68
    const List* pListB;                                 // +0x70

    bool HasAny() const { return (pListB != nullptr && pListB->count > 0) || (pListA != nullptr && pListA->count > 0); }
};
static_assert(NN_OFFSETOF(ActorContacts, pListB) == 0x70);
/// The component +0x450: the same of the actors that are linked to it
struct ActorLinkedContacts {
    u8 reserved00[0x34];
    u8 flags;                                           // +0x34: bit 0: there are any
};
static_assert(NN_OFFSETOF(ActorLinkedContacts, flags) == 0x34);
/// The component +0x268: the strongest impact on the actor's body
struct ActorImpact {
    struct Result {
        static constexpr s32 Kind_None = 6;
        u8 reserved00[0x3c];
        s32 kind;                                       // +0x3c
    };

    u8 reserved00[0x20];
    const Result* pResult;                              // +0x20
};
static_assert(NN_OFFSETOF(ActorImpact::Result, kind) == 0x3c);

/// What is known of a body's contacts with others
struct ActorBodyContacts {
    u8 reserved00[0x70];
    s32 listedCount;                                    // +0x70
    u8 reserved74[0x98 - 0x74];
    s32 arrayCount;                                     // +0x98
    u8 reserved9c[0xa4 - 0x9c];
    u8 isListed;                                        // +0xa4: 1: a list, else an array

    s32 GetCount() const { return isListed == 1 ? listedCount : arrayCount; }
};
static_assert(NN_OFFSETOF(ActorBodyContacts, arrayCount) == 0x98);
static_assert(NN_OFFSETOF(ActorBodyContacts, isListed) == 0xa4);

/// The component +0x210: a listener told each frame of an actor with no more than its model
struct ActorIdleListener {
    struct GUEST_CLASS() Listener {
        GUEST_VIRTUAL(0x28) void Notify(void* pOwner);
    };

    u8 reserved00[0x18];
    void* pOwner;                                       // +0x18
    Listener* pListener;                                // +0x20
};
static_assert(NN_OFFSETOF(ActorIdleListener, pListener) == 0x20);

/// The component +0x328: values of the frame, kept for the next
struct ActorFrameHistory {
    struct Values {
        u8 reserved000[0x64];
        u32 a[6];                                       // +0x064
        u32 previousA[6];                               // +0x07c
        u32 b[6];                                       // +0x094
        u32 previousB[6];                               // +0x0ac
        u32 c[6];                                       // +0x0c4
        u32 previousC[6];                               // +0x0dc
        u8 reserved0f4[4];
        u32 d[11];                                      // +0x0f8
        u8 reserved124[4];
        u32 previousD[11];                              // +0x128
        u8 reserved154[4];
        u32 e[16];                                      // +0x158
        u32 previousE[16];                              // +0x198

        void Keep();
    };

    u8 reserved00[0x30];
    Values* pValues;                                    // +0x30
};
static_assert(NN_OFFSETOF(ActorFrameHistory::Values, previousA) == 0x7c);
static_assert(NN_OFFSETOF(ActorFrameHistory::Values, previousC) == 0xdc);
static_assert(NN_OFFSETOF(ActorFrameHistory::Values, d) == 0xf8);
static_assert(NN_OFFSETOF(ActorFrameHistory::Values, previousD) == 0x128);
static_assert(NN_OFFSETOF(ActorFrameHistory::Values, e) == 0x158);
static_assert(NN_OFFSETOF(ActorFrameHistory::Values, previousE) == 0x198);

/// The component +0x188: the actor's state and its actions
struct ActorActions {
    static constexpr s32 KindCount = 0x11a;
    static constexpr u32 StateCount = 0x3f;
    static constexpr s8 Mode_Free = 2;
    enum StateFlag : u8 { StateFlag_InView = 1u << 0 };          // State::flagsA
    enum StateFlagB : u8 { StateFlagB_KeepsActor = 1u << 7 };    // State::flagsB
    enum ActionFlag : u32 {
        ActionFlag_KeepsActor = 1u << 16,
        ActionFlag_FreesActor = 1u << 17,
    };

    struct Kind {
        u8 reserved00[8];
        u32 flags;                                      // +0x08: ActionFlag
        u8 reserved0c[4];
    };
    struct State {
        u8 reserved00[8];
        u8 flagsA;                                      // +0x08
        u8 reserved09[3];
        u8 flagsB;                                      // +0x0c
        u8 reserved0d[3];
    };
    struct Action {
        u8 reserved00[0x28];
        u32 kind;                                       // +0x28: KindCount: the base's
        u8 reserved2c[0x4c - 0x2c];
        u32 baseKind;                                   // +0x4c
    };

    u8 reserved0000[0x28];
    u32 state;                                          // +0x0028
    u8 reserved002c[0x1c0 - 0x2c];
    const Action* pActions[5];                          // +0x01c0
    u8 reserved01e8[0x4b0 - 0x1e8];
    Kind kinds[KindCount];                              // +0x04b0
    State states[StateCount];                           // +0x1650
    u8 reserved1a40[0x3ce8 - 0x1a40];
    s8 mode;                                            // +0x3ce8

    const State& GetState() const { return states[state < StateCount ? state : 0]; }
    /// The flags of the actions that run
    u32 GetActionFlags() const;
};
static_assert(NN_OFFSETOF(ActorActions, pActions) == 0x1c0);
static_assert(NN_OFFSETOF(ActorActions, kinds) == 0x4b0);
static_assert(NN_OFFSETOF(ActorActions, states) == 0x1650);
static_assert(NN_OFFSETOF(ActorActions, mode) == 0x3ce8);
/// The components +0x170 and +0x1c0: what libs reads of them
struct ActorComponent170 {
    static constexpr u16 Flag_KeepsActor = 1u << 1;
    u8 reserved00[0x50];
    u16 flags;                                          // +0x50
};
static_assert(NN_OFFSETOF(ActorComponent170, flags) == 0x50);
struct ActorComponent1c0 {
    u8 reserved00[0x20];
    u32 flags;                                          // +0x20

    /// bits 1 to 3 are set, and bits 13 and 14 are not 1
    bool FreesActor() const { return (flags & 0xe) != 0 && (flags & 0x6000) != 0x2000; }
};
static_assert(NN_OFFSETOF(ActorComponent1c0, flags) == 0x20);

/// The game state whose flag lets the actors with actions go away, too
struct ActorActionsState {
    u8 reserved0000[0x3d3a];
    u8 flags;                                           // +0x3d3a: bit 0
};
static_assert(NN_OFFSETOF(ActorActionsState, flags) == 0x3d3a);
extern const ActorActionsState* const s_pActorActionsState;

/// The calc's last part, in a frame in which all of the actor's jobs are due: whether the actor is to stay (its requests to
/// be deleted, to sleep), the contacts of its bodies, its room
GUEST_REPLACE() void CalcActorPost(ActorFadeOwner& actor, const ActorCalcArgs& args);

/// Whether the actor is still to be there: its stamp, the part of the map it belongs to, its own request. True: it goes away
bool UpdateActorPresence(ActorFadeOwner& actor);
/// The actor's stamp of the frame, marked when it asks for it
void UpdateActorStamp(ActorFadeOwner& actor);
/// The actor's own request to sleep, passed on
void RequestActorSleep(ActorFadeOwner& actor);

/// A placement's place in the map's shapes
struct MapShapeId {
    u32 mapId = 0xffffffff;
    s16 parentIndex = -1;
    u16 rangeIndex = 0xffff;
};
static_assert(sizeof(MapShapeId) == 8);

// The physics' part: the contacts are its world's (libs has no physics)
GUEST_CALL() void UpdateActorContacts(ActorContacts* pContacts, const ActorBodyRates* pRates);
GUEST_CALL() void UpdateLinkedContacts(ActorLinkedContacts* pContacts, const ActorBodyRates* pRates);
GUEST_CALL() void UpdateActorImpact(ActorImpact* pImpact, const ActorCalcRates* pRates);
/// What the bodies touch, how wet they are, their motion; `areContactsMade`: the contacts are the frame's already
GUEST_CALL() void CalcActorBodies(ActorFadeOwner* pActor, const ActorBodyRates* pRates, bool areContactsMade);
/// The map's own shape at the actor's placement is off while the actor has a body there
GUEST_CALL() void HideMapShape(const ActorBodyOwner::Bodies* pBodies, const MapShapeId* pId);

}  // namespace game
