#pragma once
// The actor's model calc of the frame (game::CalcActorModel): which of its parts run (the calc flags of the frame), the
// components' steps, its state request, the model switch and the actor's post-calc (f_800c34e0's)

#include "engine/engine_Boundary.h"
#include "engine/engine_GameParameterList.h"
#include "game/game_ActorModelFade.h"
#include "game/game_ActorModelGroup.h"
#include "game/game_ProcLink.h"
#include "nn/types.h"
#include "nn/os/os_Mutex.h"
#include "nn/vfx/vfx_System.h"
#include "sead/sead_Buffer.h"
#include "nn/util/util_ContainerOf.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_OffsetList.h"
#include "settings/EquipmentUserParam.h"
#include "settings/LocalDepthShadowParam.h"
#include "settings/ReplaceTextureParam.h"
#include "settings/RidableParam.h"

namespace gsys {
struct ModelGroup;
struct ModelInstance;
}

namespace game {

struct ActorPhysicsRequests;
struct GameData;
struct PlayerControllerSet;

/// The table of the calc flags' hashes: open addressing over capacity slots (a zero hash ends a probe)
struct ActorCalcFlagTable {
    const u32* pHashes;     // +0x00
    const u8* pBits;        // +0x08: each slot's bit in the words; null: the table names no bit
    u8 reserved10[4];
    u32 capacity;           // +0x14
};
static_assert(NN_OFFSETOF(ActorCalcFlagTable, pBits) == 0x08);
static_assert(NN_OFFSETOF(ActorCalcFlagTable, capacity) == 0x14);

/// The frame's calc flags: four words of bits named by hashes (all zero: none set)
struct ActorCalcFlags {
    u32 words[4];                         // +0x00
    const ActorCalcFlagTable* pTable;     // +0x10

    /// Whether the flag of the hash is set (one the table does not name: not)
    bool Test(u32 hash) const;
};
static_assert(NN_OFFSETOF(ActorCalcFlags, pTable) == 0x10);

/// What an actor's steps take
struct ActorCalcArgs {
    f32 altStep;                    // +0x0: passed on after the rate (the frame timer's frameTime in its place)
    f32 rate;                       // +0x4: the components' step (the frame timer's stepRatio in its place)
    const ActorCalcFlags* pFlags;   // +0x8
    engine::TaskContext* pContext;  // +0x10: the task it runs in (not there in what a job's pArgs points to)
};
static_assert(NN_OFFSETOF(ActorCalcArgs, rate) == 0x4);
static_assert(NN_OFFSETOF(ActorCalcArgs, pFlags) == 0x8);

/// The step the components' calc functions take (the arguments' or the frame timer's)
struct ActorCalcRates {
    f32 rate;      // +0x0
    f32 altStep;   // +0x4
};

/// The actor's model calc of the frame
GUEST_REPLACE() void CalcActorModel(ActorFadeOwner& actor, const ActorCalcArgs& args);

/// A request to delete the actor, to sleep, to stop, each for a reason (kind): whether it is the first (of A: whether it is
/// one now). The proc threads look at them later. A is refused while the actor has uses of the kind's sort
GUEST_REPLACE() bool RequestActorA(ActorFadeOwner& actor, s32 kind);
GUEST_REPLACE() bool RequestActorB(ActorFadeOwner& actor, s32 kind);
GUEST_REPLACE() bool RequestActorC(ActorFadeOwner& actor, s32 kind);
/// A, unless the actor has uses of the kind's sort, which are not counted any more from now on: left in the request word of
/// an active actor whose body defers requests, and its placement told. Whether it was made or left
bool RequestActorAUnused(ActorFadeOwner& actor, s32 kind);
/// B, left in the request word of an active actor whose body defers requests
GUEST_REPLACE() bool RequestActorD(ActorFadeOwner& actor, s32 kind);
/// C likewise
GUEST_REPLACE() bool RequestActorE(ActorFadeOwner& actor, s32 kind);

/// An event left for the actor by its hash, with a value (a later one replaces it); nothing for an actor this thread may not
/// use now, or for one that sleeps (state 3 or 6) and does not listen then. Whether it was left
GUEST_REPLACE() bool SendActorEvent(ActorFadeOwner& actor, u32 hash, s32 value);
/// Takes an event: whether there was one
bool TakeActorEvent(ActorFadeOwner& actor, u32 hash);
/// The event that shows the model again, taken, and EventSent with it (actor_calc_sync_flag)
void SyncActorCalcFlag(ActorFadeOwner& actor);

}  // namespace game

namespace game {

/// A component the calc only passes to the game's functions
struct ActorOpaqueComponent {
    u8 reserved00;
};

/// The calc body's request flags (+0xb0)
enum class ActorCalcRequestFlag : u8 {
    Defers = 1u << 2,           // a request is left in the actor's request word for it
    Deferred = 1u << 3,
    Unk4 = 1u << 4,
    Unk5 = 1u << 5,
    NoRequestMask = 0x34,       // ... equal to Defers alone: no request is made
};
NN_UTIL_ENUM_FLAGS(ActorCalcRequestFlag)

/// The physics body of the actor's components (+0x10): whether a request waits for it
struct ActorCalcBody {
    u8 reserved00[0xb0];
    ActorCalcRequestFlag requestFlags;                  // +0xb0
};
static_assert(NN_OFFSETOF(ActorCalcBody, requestFlags) == 0xb0);

struct ActorBody;
/// The bodies the actor is moved by (its components' +0x50): where they start
struct ActorBodyOwner {
    struct Start {
        u8 reserved00[0x10];
        nn::util::Float3 position;                      // +0x10
    };
    /// The shape that the map itself has at the actor's placement
    struct MapShape {
        u8 reserved00[0x18];
        u32 flags;                                      // +0x18
    };
    struct Bodies {
        u8 reserved000[0x10];
        const PlayerControllerSet* pControllers;        // +0x010: the physics'
        u8 reserved018[0x180 - 0x18];
        const Start* pStart;                            // +0x180
        const MapShape* pMapShape;                      // +0x188
        const ActorBody* pMainBody;                     // +0x190
    };

    u8 reserved00[0x20];
    const Bodies* pBodies;                              // +0x20
    u8 reserved28[0x38 - 0x28];
    const ActorFadeOwner* pActor;                       // +0x38
};
static_assert(NN_OFFSETOF(ActorBodyOwner::Bodies, pStart) == 0x180);
static_assert(NN_OFFSETOF(ActorBodyOwner, pActor) == 0x38);

/// What a model switch's actor sets on or off (its components' +0x70)
struct GUEST_CLASS() ActorModelSwitchTarget {
    GUEST_VIRTUAL(0x158) void SetSwitch(bool isOn);
    /// whether it is switched off (the class's own: its signed byte +0x1c is negative)
    GUEST_VIRTUAL(0x160) bool IsSwitchedOff();
};

/// An actor's effects or sounds, which their XLink system steps when they are in its queue
struct ActorXLinkUser {
    static constexpr u32 Flag_Effects = 1u << 12;       // else sounds

    u8 reserved00[0x18];
    u32 flags;                                          // +0x18
    u8 reserved1c[4];
    s32 requestCount;                                   // +0x20: above 0: in the queue
    u8 reserved24[4];
};
static_assert(sizeof(ActorXLinkUser) == 0x28);

/// An effect of a model switch
struct ActorSwitchEffect {
    u8 reserved00[0xb8];
    nn::vfx::EmitterSetHandle handle;                   // +0xb8
};
static_assert(NN_OFFSETOF(ActorSwitchEffect, handle) == 0xb8);
struct ActorSwitchEffectGroup {
    u8 reserved00[0x80];
    sead::OffsetList<ActorSwitchEffect> listA;          // +0x80
    sead::OffsetList<ActorSwitchEffect> listB;          // +0x98
};
static_assert(NN_OFFSETOF(ActorSwitchEffectGroup, listB) == 0x98);
struct ActorSwitchEffects : ActorXLinkUser {
    sead::OffsetList<ActorSwitchEffectGroup> groups;    // +0x28
};
static_assert(NN_OFFSETOF(ActorSwitchEffects, groups) == 0x28);

/// The model switch (+0x68)
struct ActorModelSwitch {
    static constexpr u8 EffectsHidden = 1u << 1;

    u8 reserved00[0x10];
    ActorFadeOwner* pActor;                             // +0x10: whose components' target it sets
    u8 reserved18[0x70 - 0x18];
    ActorSwitchEffects* pEffects;                       // +0x70
    ActorXLinkUser* pSounds;                            // +0x78
    u8 reserved80[8];
    s8 linkState;                                       // +0x88: negative: the record's switch stays on
    u8 flags;                                           // +0x89
};
static_assert(NN_OFFSETOF(ActorModelSwitch, pEffects) == 0x70);
static_assert(NN_OFFSETOF(ActorModelSwitch, flags) == 0x89);
static_assert(NN_OFFSETOF(ActorModelSwitch, pActor) == 0x10);
static_assert(NN_OFFSETOF(ActorModelSwitch, linkState) == 0x88);

// What the units' step (game_ActorModelUnits.h) reads of a model unit
struct ActorModelUnitResource;
struct ActorModelLink;
struct ActorShownLinks;
struct ActorUnitPhysics;
struct ActorUnitQuery;

/// A unit's node in the units' step's stack (its mark: the first unit's ends the stack)
struct ActorUnitStackNode {
    ActorUnitStackNode* pMark;
    ActorUnitStackNode* pNext;
};

/// The model unit's flags (+0xb8): the units' step's and the model calc's (the names are by role, guessed from those
/// steps alone)
enum class ActorUnitFlag : u64 {
    QueryVisible = 1ull << 4,
    SlimMargin = 1ull << 5,           // the bounds' margin is 0.555 (else 1.4, and 1.4 more height)
    QueryEachFrame = 1ull << 6,
    Shown = 1ull << 11,
    Moves = 1ull << 15,               // copied to bits 24 and 25
    MovesWithModel = 1ull << 16,      // copied to bits 26 and 27
    Steps = 1ull << 17,                 // the shown value steps (the model calc's)
    SlotsPending = 1ull << 18,
    LitBodies = 1ull << 20,           // the bodies' lit bit tells their motion
    NoMotionTest = 1ull << 21,
    Ranked = 1ull << 22,
    MotionStill = 1ull << 28,
    MotionLit = 1ull << 29,
    MotionTested = 1ull << 30,
    MotionMask = 7ull << 28,
    Moved = 1ull << 31,
    NoMoveTest = 1ull << 32,
    RootKeeps = 1ull << 33,           // a root with it puts its units in the job's first list
    NoDistanceLod = 1ull << 36,
    HiddenA = 1ull << 37,
    HiddenB = 1ull << 38,              // also: the rank key is minus the inverse distance
    HiddenMask = 7ull << 37,
    ForceHidden = 1ull << 39,
    HiddenFar = 1ull << 40,
    Stepped = 1ull << 41,
    HasModel = 1ull << 42,
    AlwaysShown = 1ull << 43,
    LodOneA = 1ull << 44,
    LodOneB = 1ull << 45,
    NoCullDistance = 1ull << 46,
    LodZero = 1ull << 47,
    ShownByLink = 1ull << 48,
    AllJobs = 1ull << 49,             // jobs out of the mask follow at period 1
    LodHeld = 1ull << 50,
    TimeReset = 1ull << 51,
    TimeFrozen = 1ull << 52,
    LodSameAsExtra = 1ull << 53,       // the extra jobs are not set apart
    LodDirty = (1ull << 49) | (1ull << 50) | (1ull << 54),
    LodSet = 1ull << 55,
    LodBits = LodDirty | LodSet,
    Linked = 1ull << 56,                // linked (actor_model_unit_on/off)
    RequestPending = 1ull << 57,
    QueryPhase = 1ull << 58,
    // cleared together whenever the shown state is made anew
    ShownMade = (1ull << 9) | AlwaysShown | LodOneB | ShownByLink,
};
NN_UTIL_ENUM_FLAGS(ActorUnitFlag)
/// The model unit's wants (+0xc4)
enum class ActorUnitWant : u16 {
    StopsActor = 1u << 3,               // while its room is not seen
    Hidden = 1u << 4,
    InfluencesActor = 1u << 10,         // mirrored in the actor's flags4a8 bit 24
    Linked = 1u << 11,
    LodWait = 1u << 13,                 // a LOD request is out (mirrored in the actor's flags4a8 bit 13)
};
NN_UTIL_ENUM_FLAGS(ActorUnitWant)
/// The model unit's hidden flags (+0xc6)
enum class ActorUnitHiddenFlag : u8 {
    Forced = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(ActorUnitHiddenFlag)

/// A model unit of the components (+0xb0): linked while its flag asks it (actor_model_unit_on/off)
struct ActorModelUnitA {
    enum RoomFlag : u32 {
        RoomFlag_Skipped = 1u << 9,
        RoomFlag_Hidden = 1u << 11,     // its actor's room is not seen
    };

    u8 reserved00[0x10];
    ActorOpaqueComponent* pUnit;                        // +0x10: the actor
    const ActorModelUnitResource* pResource;            // +0x18
    ActorUnitStackNode stackNode;                       // +0x20
    sead::ListNode listNode;                            // +0x30: in the units' step's lists
    const ActorModelLink* pModelLink;                   // +0x40
    const ActorShownLinks* pShownLinks;                 // +0x48
    ActorModelUnitA* pParent;                           // +0x50: its link is followed when its own is not alive
    ActorPhysicsRequests* pPhysicsRequests;             // +0x58
    const ActorUnitPhysics* pPhysics;                   // +0x60
    f32 lodNearDistance;                                // +0x68
    u32 roomFlags;                                      // +0x6c: RoomFlag
    ProcLink link;                                      // +0x70: the proc whose unit it follows up
    ActorModelUnitA* pRoot;                             // +0x88: the last unit of the links' chain
    u16 parentIndex;                                    // +0x90: in the physics world's parents (0xffff: none)
    u8 queryHoldCount;                                  // +0x92
    u8 reserved93;
    f32 distance2;                                      // +0x94: to the nearest view (0x7fc00000: none)
    f32 time;                                           // +0x98
    u32 updateFlags;                                    // +0x9c: bits 1..2 the update kind (4: full)
    ActorUnitQuery* pQuery;                             // +0xa0
    f32 coverA;                                         // +0xa8: the cover the query was issued at
    f32 coverB;                                         // +0xac
    u32 queryFrame;                                     // +0xb0: the job's frame the query last saw it
    u8 lodClass;                                        // +0xb4: by distance, 1 (far) .. 5
    u8 hiddenKind;                                      // +0xb5: 1: hidden by its owner (or out of the views)
    u8 lod;                                             // +0xb6
    u8 extraLod;                                        // +0xb7: the extra jobs' (0: none)
    ActorUnitFlag flags;                                // +0xb8
    u16 wants;                                          // +0xc0
    u8 reserved0c2[2];
    ActorUnitWant wants2;                               // +0xc4
    ActorUnitHiddenFlag hiddenFlags;                    // +0xc6
    u8 reserved0c7;
    u8 jobMask;                                         // +0xc8: the actor's jobs its LOD steps
    u8 extraJobMask;                                    // +0xc9

    ActorFadeOwner* GetActor() const { return reinterpret_cast<ActorFadeOwner*>(pUnit); }
    static ActorModelUnitA* FromStackNode(ActorUnitStackNode* pNode) {
        return nn::util::ContainerOf(pNode, &ActorModelUnitA::stackNode);
    }
};
static_assert(NN_OFFSETOF(ActorModelUnitA, stackNode) == 0x20);
static_assert(NN_OFFSETOF(ActorModelUnitA, link) == 0x70);
static_assert(NN_OFFSETOF(ActorModelUnitA, pRoot) == 0x88);
static_assert(NN_OFFSETOF(ActorModelUnitA, distance2) == 0x94);
static_assert(NN_OFFSETOF(ActorModelUnitA, pQuery) == 0xa0);
static_assert(NN_OFFSETOF(ActorModelUnitA, lodClass) == 0xb4);
static_assert(NN_OFFSETOF(ActorModelUnitA, jobMask) == 0xc8);
static_assert(NN_OFFSETOF(ActorModelUnitA, updateFlags) == 0x9c);
static_assert(NN_OFFSETOF(ActorModelUnitA, hiddenKind) == 0xb5);
static_assert(NN_OFFSETOF(ActorModelUnitA, flags) == 0xb8);
static_assert(NN_OFFSETOF(ActorModelUnitA, wants2) == 0xc4);
static_assert(NN_OFFSETOF(ActorModelUnitA, hiddenFlags) == 0xc6);

/// The other model unit's flags (+0xd8) and wants (+0xe2)
enum class ActorUnitBFlag : u64 {
    Linked = 1ull << 20,
    NoPreCalc = 1ull << 29,
};
NN_UTIL_ENUM_FLAGS(ActorUnitBFlag)
enum class ActorUnitBWant : u16 {
    Linked = 1u << 7,
};
NN_UTIL_ENUM_FLAGS(ActorUnitBWant)

/// The other model unit (+0xb8)
struct ActorModelUnitB {
    u8 reserved00[0x10];
    ActorOpaqueComponent* pUnit;                        // +0x10
    u8 reserved18[0xd8 - 0x18];
    ActorUnitBFlag flags;                               // +0xd8
    u8 reserved0e0[2];
    ActorUnitBWant wants;                               // +0xe2
};
static_assert(NN_OFFSETOF(ActorModelUnitB, flags) == 0xd8);
static_assert(NN_OFFSETOF(ActorModelUnitB, wants) == 0xe2);

/// The bits of the actor's request word (+0x4ac) beside its function and kind
enum class ActorRequestBit : u32 {
    Walking = 1u << 16,         // a group of the walk list is on
    Shown = 1u << 19,           // the model is not hidden
};

/// The walk list (+0x1d0): its model groups are listed in their pipeline each frame, and the owner's request word tells whether any is on
struct ActorWalkList {
    struct Entry {
        gsys::ModelGroup* pGroup;                       // +0x00
        u8 isOn;                                        // +0x08
        u8 reserved09[0x1f];
    };

    u8 reserved00[0x18];
    ActorFadeOwner* pOwner;                             // +0x18
    s32 count;                                          // +0x20
    u8 reserved24[4];
    Entry* pEntries;                                    // +0x28
};
static_assert(sizeof(ActorWalkList::Entry) == 0x28);
static_assert(NN_OFFSETOF(ActorWalkList, pOwner) == 0x18);
static_assert(NN_OFFSETOF(ActorWalkList, pEntries) == 0x28);

/// The calc component (+0x1f8)
struct GUEST_CLASS() ActorCalcComponent {
    GUEST_VIRTUAL(0x108) void Calc(const ActorCalcRates* pRates);

    u8 reserved00[0x18];
    ActorFadeOwner* pActor;                             // +0x18
    u8 reserved20[0x18];
    u64 runState;                                       // +0x38: 1: running
};
static_assert(NN_OFFSETOF(ActorCalcComponent, runState) == 0x38);

/// Named values of an actor's controller, found by the hashes of their names
template <typename T>
struct ActorControllerValues {
    struct Slot {
        u32 hash;               // 0: none (the end of a search)
        s32 index;
    };

    sead::Buffer<const char*> names;    // +0x00
    sead::Buffer<T> values;             // +0x10
    u8 reserved20[0x20];
    const Slot* pSlots;                 // +0x40
    u8 reserved48[4];
    u32 slotCount;                      // +0x4c
    u8 reserved50[0x28];

    /// The value, or null
    const T* Find(u32 hash) const {
        if (pSlots == nullptr || slotCount == 0) return nullptr;
        const u32 first = hash % slotCount;
        u32 at = first;
        do {
            const Slot& slot = pSlots[at];
            if (slot.hash == hash) {
                const bool isThere = slot.index >= 0 && slot.index < values.size() && values.data() != nullptr;
                return isThere ? &values[slot.index] : nullptr;
            }
            if (slot.hash == 0) return nullptr;
            at = at + 1 < slotCount ? at + 1 : 0;
        } while (at != first);
        return nullptr;
    }
};
static_assert(sizeof(ActorControllerValues<u8>) == 0x78);

/// The actor's controller (+0x000) and its values by name
struct ActorControllerParam {
    u8 reserved000[0x98];
    ActorControllerValues<s32> ints;                    // +0x098
    ActorControllerValues<f32> floats;                  // +0x110
    ActorControllerValues<u8> bools;                    // +0x188
};
static_assert(NN_OFFSETOF(ActorControllerParam, ints) == 0x98);
static_assert(NN_OFFSETOF(ActorControllerParam, bools) == 0x188);
struct ActorController {
    u8 reserved00[0x10];
    const ActorControllerParam* pParam;                 // +0x10

    /// Its values; null for the game's default ones, which are none
    const ActorControllerParam* GetParam() const { return reinterpret_cast<uptr>(pParam) == ~uptr(0) ? nullptr : pParam; }
};
static_assert(NN_OFFSETOF(ActorController, pParam) == 0x10);

/// What the actor's model comes from (+0x008)
struct GUEST_CLASS() ActorModelSource {
    /// the actor's own model group, or null (the class's own: its +0x18)
    GUEST_VIRTUAL(0x100) gsys::ModelGroup* GetGroup() const;
};
/// The components +0x1d8 and +0x2f0: what libs reads of them
struct ActorComponent1d8 {
    u8 reserved000[0x140];
    u32 slot;                                           // +0x140: in the other actor's equipment
};
static_assert(NN_OFFSETOF(ActorComponent1d8, slot) == 0x140);
struct ActorComponent2f0 {
    u8 reserved00[0x50];
    s32 modelCount;                                     // +0x50
    u8 reserved54[4];
    const uptr* pModels;                                // +0x58: a gsys::ModelInstance, or with bit 0 a gsys::ModelUnit
    u32 instanceCount;                                  // +0x60: an instance for each of pModels that is a unit
    u8 reserved64[4];
    gsys::ModelInstance* pInstances;                    // +0x68
    u8 reserved70[0xa0 - 0x70];
    u8 flags;                                           // +0xa0: bit 3: shows a model; bit 5: the model stays as it is
};
static_assert(NN_OFFSETOF(ActorComponent2f0, pModels) == 0x58);
static_assert(NN_OFFSETOF(ActorComponent2f0, pInstances) == 0x68);
static_assert(NN_OFFSETOF(ActorComponent2f0, flags) == 0xa0);
/// The component +0x90: whether the actor's models keep out of the characters' light
struct ActorLinkedLight {
    u8 reserved00[0x8c];
    u8 flags;                                           // +0x8c: bit 0
};
static_assert(NN_OFFSETOF(ActorLinkedLight, flags) == 0x8c);
/// The component +0x398: a texture of the models is the picture of a small view
struct ActorReplacedTexture {
    struct Resource {
        u8 reserved000[0x150];
        const component::ReplaceTextureParam* pParam;   // +0x150
    };

    u8 reserved000[0x20];
    const Resource* pResource;                          // +0x020
    u8 reserved028[0x78 - 0x28];
    s32 smallView;                                      // +0x078
    u8 reserved07c[0x390 - 0x7c];
    u8 isReplaced;                                      // +0x390
};
static_assert(NN_OFFSETOF(ActorReplacedTexture, smallView) == 0x78);
static_assert(NN_OFFSETOF(ActorReplacedTexture, isReplaced) == 0x390);
/// The component +0x460: the wetness of the actor's bodies goes to its models
struct ActorWetness {
    u8 reserved00[0x18];
    const ActorFadeOwner* pActor;                       // +0x18: whose bodies
    u8 reserved0020[0x1178 - 0x20];
    u32 roomIndex;                                      // +0x1178: the room they are in (ActorFadeOwner::roomIndex)
};
static_assert(NN_OFFSETOF(ActorWetness, roomIndex) == 0x1178);
/// The component +0x0a8: the actor's game parameters
struct ActorGameParameters {
    u8 reserved00[0x10];
    engine::GameParameterList list;                     // +0x10
};
static_assert(NN_OFFSETOF(ActorGameParameters, list) == 0x10);
/// The component +0x158: what the actor attends to
struct ActorAttention {
    struct Target {
        const void* pUnk00;
        Proc* pActor;                                   // +0x08
    };
    struct Entry {
        const Target* pTarget;
    };

    u8 reserved000[0x78];
    u32 count;                                          // +0x078
    u8 reserved07c[4];
    const Entry* const* ppEntries;                      // +0x080: the first: what it looks at now
    u8 reserved088[0x98 - 0x88];
    nn::os::MutexType mutex;                            // +0x098: of the entries
    u8 reserved0b8[0x108 - 0x98 - sizeof(nn::os::MutexType)];
    u32 state;                                          // +0x108: 2 and 3: it attends to something

    /// The entry it looks at, or null
    const Entry* GetEntry();
};
static_assert(NN_OFFSETOF(ActorAttention, ppEntries) == 0x80);
static_assert(NN_OFFSETOF(ActorAttention, state) == 0x108);
/// The component +0x200: the equipment the actor carries
struct ActorEquipment {
    struct Slot {
        u8 reserved00[0xa0];
        u8 flagsA;                                      // +0xa0: bit 2: hides what is in it
        u8 reservedA1[3];
        u8 flagsB;                                      // +0xa4: bit 0: shown all the same
        u8 reservedA5[3];
    };

    u8 reserved000[0x20];
    ProcLink weapon;                                    // +0x020
    ProcLink other;                                     // +0x038
    u8 reserved050[0x4b0 - 0x50];
    Slot slots[8];                                      // +0x4b0
    u8 reserved9f0[0x1270 - 0x9f0];
    const component::EquipmentUserParam* pParam;        // +0x1270
};
static_assert(sizeof(ActorEquipment::Slot) == 0xa8);
static_assert(NN_OFFSETOF(ActorEquipment, slots) == 0x4b0);
static_assert(NN_OFFSETOF(ActorEquipment, pParam) == 0x1270);
/// The component +0x220: an actor in a slot of another's equipment
struct ActorComponent220 {
    u8 reserved000[0x18];
    ActorFadeOwner* pActor;                             // +0x018
    u8 reserved020[0x110 - 0x20];
    ProcLink slotOwner;                                 // +0x110: whose slots
    ProcLink slotUser;                                  // +0x128: whose component +0x1d8 has the slot's number
};
static_assert(NN_OFFSETOF(ActorComponent220, slotOwner) == 0x110);

/// LocalDepthShadowParam::Type: the ones libs looks at
enum class LocalDepthShadowType : s32 {
    Unk2 = 2,                   // shown whole in a dungeon when it lies straight below
    NoShownStep = 8,            // the model's shown value is not stepped
};

struct ActorLocalShadowResource {
    u8 reserved000[0x150];
    const component::LocalDepthShadowParam* pParam;     // +0x150
};
static_assert(NN_OFFSETOF(ActorLocalShadowResource, pParam) == 0x150);

/// The local depth shadow component (+0x2d0)
struct ActorLocalShadow {
    u8 reserved00[0x20];
    const ActorLocalShadowResource* pResource;           // +0x20
    u8 reserved28[4];
    u32 isSecond;                                       // +0x2c: of the scene's second shadows
};
static_assert(NN_OFFSETOF(ActorLocalShadow, isSecond) == 0x2c);
static_assert(NN_OFFSETOF(ActorLocalShadow, pResource) == 0x20);

/// The linked proc's event kind: the ones libs looks at
enum class RidableType : s32 {
    None = 0x16,
};

/// A seat of what can be ridden
struct ActorSeat {
    u8 reserved00[0x90];
    s32 paramIndex;                                     // +0x90: of RidableParam's Seats
    const ActorRidable* pRidable;                       // +0x98
};
static_assert(NN_OFFSETOF(ActorSeat, paramIndex) == 0x90);
static_assert(NN_OFFSETOF(ActorSeat, pRidable) == 0x98);

/// What an actor that can be ridden has (+0x3a0)
struct ActorRidable {
    u8 reserved00[0x10];
    CountedParamResource<component::RidableParam>* pParamResource;   // +0x10
    u8 reserved18[8];
    s32 seatCount;                                      // +0x20
    const ActorSeat* const* ppSeats;                    // +0x28
};
static_assert(NN_OFFSETOF(ActorRidable, ppSeats) == 0x28);

/// What a rider has (+0x3a8): the actor it rides
struct ActorRide {
    u8 reserved000[0x18];
    ActorOpaqueComponent* pTakeArg;                     // +0x18: the link's TakeProc's argument
    ProcLink link;                                      // +0x20
    s32 linkKind;                                       // +0x38: 1: a proc to look at
    s32 seat;                                           // +0x3c
    u8 reserved040[0x174 - 0x40];
    RidableType type;                                   // +0x174
    u8 reserved178[0x1a4 - 0x178];
    u16 flags;                                          // +0x1a4
};
static_assert(NN_OFFSETOF(ActorRide, link) == 0x20);
static_assert(NN_OFFSETOF(ActorRide, linkKind) == 0x38);
static_assert(NN_OFFSETOF(ActorRide, seat) == 0x3c);
static_assert(NN_OFFSETOF(ActorRide, type) == 0x174);
static_assert(NN_OFFSETOF(ActorRide, flags) == 0x1a4);

/// The part list's flags (+0x22)
enum class ActorPartListFlag : u8 {
    Links = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(ActorPartListFlag)

/// A behaviour's values by their index (the game's class)
struct GUEST_CLASS() ActorBehaviorValues {
    GUEST_VIRTUAL(0x1d0) s32 GetEnum(s32 index) const;
    GUEST_VIRTUAL(0x1e0) f32 GetFloat(s32 index) const;
};
struct ActorBehavior {
    u8 reserved00[0x40];
    const ActorBehaviorValues* pValues;                 // +0x40
};
static_assert(NN_OFFSETOF(ActorBehavior, pValues) == 0x40);
/// What runs the actor's behaviour (+0x040)
struct ActorBrain {
    struct Runner {
        u8 reserved00[0x18];
        const ActorBehavior* pBehavior;                 // +0x18
    };
    u8 reserved00[0x18];
    const Runner* pRunner;                              // +0x18
};

/// What the part list says of the player in a frame (+0x1c38)
enum class ActorPartStatus : u16 {
    HasAttention = 1u << 0,
    Unk1 = 1u << 1,             // ActorPartList::flagsE58 bit 18
    StepFlag7 = 1u << 2,
    InDeepWater = 1u << 3,
    LowLife = 1u << 4,
    Unk5 = 1u << 5,             // ActorPartList::unk191c is not 0
    NotControlled = 1u << 6,    // its controller is off, or on with its flag 5
    ControllerStates = 1u << 7, // its controller is in one of four states
    Unk8 = 1u << 8,             // ActorPartList::unk1b71 was 1
};
NN_UTIL_ENUM_FLAGS(ActorPartStatus)

/// The part list (+0x358)
struct ActorPartList {
    static constexpr s32 NoKind = 8;                    // kindA, kindB

    u8 reserved0000[0x18];
    ActorFadeOwner* pActor;                             // +0x18
    u8 reserved0020[2];
    ActorPartListFlag flags;                            // +0x22
    u8 reserved0023[0x30 - 0x23];
    u32 flags30;                                        // +0x30: bit 10: StepPartListC's
    u32 stepFlags;                                      // +0x34: bit 7 to isStepFlag7, bit 8: the kinds are the behaviour's
    u8 reserved0038[8];
    const u64* pStates;                                 // +0x40
    u8 reserved0048[0x80 - 0x48];
    const f32* pStickAngle;                             // +0x80: radians
    u8 reserved0088[0xa0 - 0x88];
    const f32* pStickLength;                            // +0xa0
    u8 reserved00a8[0x128 - 0xa8];
    s32 kindA;                                          // +0x128
    s32 kindB;                                          // +0x12c
    f32 stickDegrees;                                   // +0x130: NaN: not tilted
    f32 value134;                                       // +0x134
    u8 isStepFlag7;                                     // +0x138
    u8 reserved0139[0xe51 - 0x139];
    u8 flagsE51;                                        // +0xe51: bit 7: the slowed time's collision stays
    u8 reserved0e52[0xe56 - 0xe52];
    u8 flagsE56;                                        // +0xe56
    u8 reserved0e57;
    u32 flagsE58;                                       // +0xe58
    u8 reserved0e5c[0xf6c - 0xe5c];
    nn::util::Float3 nextPosition;                      // +0xf6c: these two: NaN: none; the next one is taken by each step
    nn::util::Float3 position;                          // +0xf78
    u8 reserved0f84[0x1268 - 0xf84];
    s32 value134Index;                                  // +0x1268: these three: of the behaviour's values
    u8 reserved126c[0x1348 - 0x126c];
    s32 kindAIndex;                                     // +0x1348
    u8 reserved134c[0x1378 - 0x134c];
    s32 kindBIndex;                                     // +0x1378
    u8 reserved137c[0x191c - 0x137c];
    s32 unk191c;                                        // +0x191c
    u8 reserved1920[0x1b71 - 0x1920];
    u8 unk1b71;                                         // +0x1b71: 1: reported once (ActorPartStatus::Unk8)
    u8 reserved1b72[0x1c08 - 0x1b72];
    nn::util::Float3 targetPosition;                    // +0x1c08: of what it attends to (NaN: nothing)
    nn::util::Float3 attackPosition;                    // +0x1c14: where it attacks that
    u8 reserved1c20[0x1c38 - 0x1c20];
    ActorPartStatus status;                             // +0x1c38: zeroed each frame before the steps
    u8 reserved1c3a[0x1c5d - 0x1c3a];
    u8 isChild;                                         // +0x1c5d: bit 0
    u8 hasIsChild;                                      // +0x1c5e: bit 0: isChild counts, not the settings
};
static_assert(NN_OFFSETOF(ActorPartList, flags) == 0x22);
static_assert(NN_OFFSETOF(ActorPartList, stepFlags) == 0x34);
static_assert(NN_OFFSETOF(ActorPartList, pStates) == 0x40);
static_assert(NN_OFFSETOF(ActorPartList, pStickAngle) == 0x80);
static_assert(NN_OFFSETOF(ActorPartList, pStickLength) == 0xa0);
static_assert(NN_OFFSETOF(ActorPartList, kindA) == 0x128);
static_assert(NN_OFFSETOF(ActorPartList, isStepFlag7) == 0x138);
static_assert(NN_OFFSETOF(ActorPartList, value134Index) == 0x1268);
static_assert(NN_OFFSETOF(ActorPartList, kindAIndex) == 0x1348);
static_assert(NN_OFFSETOF(ActorPartList, kindBIndex) == 0x1378);
static_assert(NN_OFFSETOF(ActorPartList, flagsE58) == 0xe58);
static_assert(NN_OFFSETOF(ActorPartList, position) == 0xf78);
static_assert(NN_OFFSETOF(ActorPartList, unk191c) == 0x191c);
static_assert(NN_OFFSETOF(ActorPartList, targetPosition) == 0x1c08);
static_assert(NN_OFFSETOF(ActorPartList, status) == 0x1c38);
static_assert(NN_OFFSETOF(ActorPartList, hasIsChild) == 0x1c5e);

/// A linked part's state (part A's +0x230, part B's copy at +0x7d0)
enum class ActorLinkedPartState : u64 {
    Linked = 1ull << 32,
    LinkedIdle = 1ull << 54,
};
NN_UTIL_ENUM_FLAGS(ActorLinkedPartState)
/// Part A's flags (+0x474)
enum class ActorLinkedPartFlag : u32 {
    Copied = 1u << 0,           // the part B copies the state
    Changed = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(ActorLinkedPartFlag)
/// Part B's flags (+0x37)
enum class ActorLinkedPartBFlag : u8 {
    Changed = 1u << 3,
};
NN_UTIL_ENUM_FLAGS(ActorLinkedPartBFlag)

/// A linked part (+0x368): its state, which a part B copies
struct ActorLinkedPartA {
    u8 reserved000[0x18];
    ActorFadeOwner* pActor;                             // +0x18
    u8 reserved020[0x230 - 0x20];
    ActorLinkedPartState state;                         // +0x230
    u8 reserved238[0x254 - 0x238];
    u8 stage;                                           // +0x254: below 3
    u8 reserved255;
    u8 mode;                                            // +0x256: below 5; 3: linked
    u8 reserved257[0x474 - 0x257];
    ActorLinkedPartFlag flags;                          // +0x474
};
static_assert(NN_OFFSETOF(ActorLinkedPartA, state) == 0x230);
static_assert(NN_OFFSETOF(ActorLinkedPartA, stage) == 0x254);
static_assert(NN_OFFSETOF(ActorLinkedPartA, mode) == 0x256);
static_assert(NN_OFFSETOF(ActorLinkedPartA, flags) == 0x474);

/// The part B (+0x360): a copy of its part A's state
struct ActorLinkedPartB {
    u8 reserved000[0x37];
    ActorLinkedPartBFlag flags;                         // +0x037
    u8 reserved038[0x5b8 - 0x38];
    u8 reserved5b8[0x7d0 - 0x5b8];
    ActorLinkedPartState state;                         // +0x7d0
    u8 reserved7d8[0x7eb - 0x7d8];
    u8 flags7eb;                                        // +0x7eb: bit 2: its state is not told
    u8 reserved7ec[0x7f4 - 0x7ec];
    u8 stage;                                           // +0x7f4
    u8 reserved7f5;
    u8 mode;                                            // +0x7f6
    u8 reserved7f7[0xd91 - 0x7f7];
    u8 flagsD91;                                        // +0xd91: bit 0: its state is told
    u8 reservedd92[0xfe0 - 0xd92];
    const ActorLinkedPartA* pSource;                    // +0xfe0
};
static_assert(NN_OFFSETOF(ActorLinkedPartB, flags7eb) == 0x7eb);
static_assert(NN_OFFSETOF(ActorLinkedPartB, flagsD91) == 0xd91);
static_assert(NN_OFFSETOF(ActorLinkedPartB, state) == 0x7d0);
static_assert(NN_OFFSETOF(ActorLinkedPartB, stage) == 0x7f4);
static_assert(NN_OFFSETOF(ActorLinkedPartB, mode) == 0x7f6);
static_assert(NN_OFFSETOF(ActorLinkedPartB, pSource) == 0xfe0);

/// The proc watch (+0x3d0): a link to a proc whose components have a part list
struct ActorProcWatch {
    u8 reserved00[0x20];
    u8 flags;                                           // +0x20: bit 0: watching
    u8 reserved21[3];
    s32 kind;                                           // +0x24: 1: the proc's part list
    u8 reserved28[0x70 - 0x28];
    ProcLink link;                                      // +0x70
};
static_assert(NN_OFFSETOF(ActorProcWatch, kind) == 0x24);
static_assert(NN_OFFSETOF(ActorProcWatch, link) == 0x70);

/// The part flags (+0x458): cleared each frame of the components' steps
struct ActorPartFlags {
    u8 reserved000[0x3c];
    u32 kind;                                           // +0x03c
    u8 reserved040[0x1ec - 0x40];
    u8 flags;                                           // +0x1ec: bit 2
    u8 reserved1ed[7];
    u8 isSet;                                           // +0x1f4
};
static_assert(NN_OFFSETOF(ActorPartFlags, flags) == 0x1ec);
static_assert(NN_OFFSETOF(ActorPartFlags, isSet) == 0x1f4);

/// The frame of the game
struct GameFrame {
    u8 reserved000[0x170];
    nn::os::LightEventType event;                       // +0x170: signalled at a frame's start
    u8 reserved17c[0x1c4 - 0x170 - sizeof(nn::os::LightEventType)];
    u32 frame;                                          // +0x1c4: counts the game's frames
};
static_assert(NN_OFFSETOF(GameFrame, frame) == 0x1c4);
extern const GameFrame* const s_pGameFrame;
/// What looks at the actors' marks (null: nothing, and none is made)
struct ActorWatchers;
extern const ActorWatchers* const s_pActorWatchers;

// ---- game_ActorRequests.cpp ----

/// Whether the calc component's actor is in the pouch's equipment (actor_calc_component_running)
bool IsCalcComponentRunning(const ActorCalcComponent& component);
/// Counts a model unit of the actor linked, or no more (15 at most; actor_model_unit_on/off)
void LinkModelUnit(ActorFadeOwner& actor);
void UnlinkModelUnit(ActorFadeOwner& actor);
/// Whether the unit moves with its model, and all units of the actors that come after its own do
/// (actor_model_unit_shown_locked)
bool IsModelUnitShownLocked(const ActorModelUnitA& unit);
/// The model's shown value; in a dungeon a shadow straight below is shown whole (actor_model_shown_set)
void SetActorModelShown(ActorFadeModel& model, f32 shown);
/// The switch's effects hidden while the actor has the event for it with -1 (actor_model_switch_reset)
void ResetModelSwitch(ActorModelSwitch& modelSwitch);
/// The model hidden while the slot the actor is in hides it (actor_component220_calc)
void CalcComponent220(ActorComponent220& component);

/// The kind of what the rider rides, by its seat (RidableType::None: it rides nothing)
GUEST_REPLACE() RidableType GetRiddenType(const ActorRide& ride);
/// The part list's kinds, its stick direction and a value, from the behaviour's values
void StepPartListD(ActorPartList& parts);

/// The physics told when the player's time runs slower than the world's
void UpdateSlowTimeCollision(const ActorPartList& parts);
/// The place of what the player attends to, and where it is attacked
void UpdateAttackTarget(ActorPartList& parts);
/// The part list's next position taken, and bit 10 of its flags30, by the action that runs
void StepPartListC(ActorPartList& parts);
/// The frame's ActorPartStatus
void UpdatePartStatus(ActorPartList& parts);
/// Whether the pouch's owner has a giant sword that touches something, told to the UI
void CalcEquipment(const ActorEquipment& equipment);
/// The linked part's state told to the game data
void SaveLinkedPartB(const ActorLinkedPartB& part);

// What the steps ask of the physics (libs has no physics): the player's controllers, the water they are in, the bodies'
// collision
struct PlayerController {
    u8 reserved000[0x90];
    u16 flags90;                                        // +0x090
    u8 reserved092[0x17c - 0x92];
    u32 state;                                          // +0x17c
    u8 reserved180[0x22a - 0x180];
    u16 flags22a;                                       // +0x22a: bit 0: it is on
};
static_assert(NN_OFFSETOF(PlayerController, state) == 0x17c);
static_assert(NN_OFFSETOF(PlayerController, flags22a) == 0x22a);
GUEST_CALL() const PlayerController* FindPlayerController(const PlayerControllerSet* pControllers);
GUEST_CALL() bool IsPlayerInDeepWater(const ActorFadeOwner* pPlayer);
/// Whether a jump of the actor's reaches what is ahead, by its controllers and the world's gravity
GUEST_CALL() bool IsJumpInReach(const ActorPartList* pParts);
/// The layers of the physics' collision that the slowed time takes out
GUEST_CALL() void SetSlowTimeCollision(void* pPhysicsSystem, bool isOn);

// What they ask of the game data (libs only reads its named values): a member of a structure set, an actor's row of the
// table of the pouch's actors
struct GameDataStructHandle {
    const void* pStruct;
    u32 index;                                          // +0x08
    u8 isRefused;                                       // +0x0c: bit 0
};
static_assert(sizeof(GameDataStructHandle) == 0x10);
struct PouchActorTables {
    u8 reserved00[0x50];
    const void* pActors;                                // +0x50
};
struct PouchActorRow {
    u8 reserved00[0xb0];
    const char* pTags;                                  // +0xb0: separated by commas
};
extern const PouchActorTables* const s_pPouchActorTables;
GUEST_CALL() void SetGameDataEnum(const GameData* pData, u32 value, const GameDataStructHandle* pHandle, u32 member);
GUEST_CALL() void SetGameDataFloat(f32 value, const GameData* pData, const GameDataStructHandle* pHandle, u32 member);
GUEST_CALL() const PouchActorRow* FindPouchActorRow(const void* pActors, const char* const* ppName);

}  // namespace game
