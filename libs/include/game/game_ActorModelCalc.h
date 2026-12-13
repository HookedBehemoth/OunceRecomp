#pragma once
// The actor's model calc of the frame (actor_model_calc): which of its parts run (the calc flags of the frame), the
// components' steps, its state request, the model switch and the actor's post-calc (f_800c34e0's)

#include "engine/engine_Boundary.h"
#include "game/game_ActorModelFade.h"
#include "game/game_ProcLink.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"

namespace game {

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

/// actor_model_calc's argument (its callers': actor_player_calc, actor_baseproc_post_phys_job)
struct ActorCalcArgs {
    f32 altStep;                    // +0x0: passed on after the rate (the frame timer's starStep in its place)
    f32 rate;                       // +0x4: the components' step (the frame timer's stepRatio in its place)
    const ActorCalcFlags* pFlags;   // +0x8
};
static_assert(NN_OFFSETOF(ActorCalcArgs, rate) == 0x4);
static_assert(NN_OFFSETOF(ActorCalcArgs, pFlags) == 0x8);

/// The step the components' calc functions take (the arguments' or the frame timer's)
struct ActorCalcRates {
    f32 rate;      // +0x0
    f32 altStep;   // +0x4
};

/// What a proc link's handle holds (f_8015d130's result, 9 bytes the game writes; declared larger so that the
/// boundary passes it in memory at x8, as the game returns it)
struct ProcHandle {
    ActorFadeOwner* pProc;   // +0x00
    u8 isCounted;            // +0x08: its use count (+0x1b8) taken
    u8 reserved09[0xf];
};
static_assert(sizeof(ProcHandle) == 0x18);

/// The actor's model calc of the frame
GUEST_REPLACE(actor_model_calc) void CalcActorModel(ActorFadeOwner& actor, const ActorCalcArgs& args);

// The game's functions it calls (the request functions' kinds: see ActorFadeOwner::requestState)
GUEST_CALL(actor_request_a) bool RequestActorA(ActorFadeOwner& actor, s32 kind);
GUEST_CALL(actor_request_b) bool RequestActorB(ActorFadeOwner& actor, s32 kind);
GUEST_CALL(actor_request_c) bool RequestActorC(ActorFadeOwner& actor, s32 kind);
GUEST_CALL(actor_request_d) void RequestActorD(ActorFadeOwner& actor, s32 kind);
GUEST_CALL(actor_post_calc) void CalcActorPost(ActorFadeOwner& actor, const ActorCalcArgs& args);
GUEST_CALL(actor_calc_sync_flag) void SyncActorCalcFlag(ActorFadeOwner& actor);
GUEST_CALL(actor_event_send) void SendActorEvent(ActorFadeOwner& actor, u32 hash, s32 kind);
GUEST_CALL(proc_link_acquire_handle) ProcHandle AcquireProcHandle(const ProcLink& link);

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
    NoRequestMask = 0x34,       // ... equal to Defers alone: no request is made
};
NN_UTIL_ENUM_FLAGS(ActorCalcRequestFlag)

/// The physics body of the actor's components (+0x10): whether a request waits for it
struct ActorCalcBody {
    u8 reserved00[0xb0];
    ActorCalcRequestFlag requestFlags;                  // +0xb0
};
static_assert(NN_OFFSETOF(ActorCalcBody, requestFlags) == 0xb0);

/// What a model switch's actor sets on or off (its components' +0x70)
struct GUEST_CLASS() ActorModelSwitchTarget {
    GUEST_VIRTUAL(0x158) void SetSwitch(bool isOn);
    /// whether it is switched off (the class's own: its signed byte +0x1c is negative)
    GUEST_VIRTUAL(0x160) bool IsSwitchedOff();
};

/// The model switch (+0x68)
struct ActorModelSwitch {
    u8 reserved00[0x10];
    ActorFadeOwner* pActor;                             // +0x10: whose components' target it sets
    u8 reserved18[0x88 - 0x18];
    s8 linkState;                                       // +0x88: negative: the record's switch stays on
};
static_assert(NN_OFFSETOF(ActorModelSwitch, pActor) == 0x10);
static_assert(NN_OFFSETOF(ActorModelSwitch, linkState) == 0x88);

// What the units' step (game_ActorModelUnits.h) reads of a model unit
struct ActorModelUnitResource;
struct ActorModelLink;
struct ActorShownLinks;
struct ActorLodRequests;
struct ActorUnitPhysics;
struct ActorUnitQuery;

/// A unit's node in the units' step's stack (its mark: the first unit's ends the stack)
struct ActorUnitStackNode {
    ActorUnitStackNode* pMark;
    ActorUnitStackNode* pNext;
};
/// A unit's node in the units' step's lists
struct ActorUnitListNode {
    ActorUnitListNode* pNext;
    ActorUnitListNode* pPrev;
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
    AllAttachments = 1ull << 49,      // attachments out of the mask follow at period 1
    LodHeld = 1ull << 50,
    TimeReset = 1ull << 51,
    TimeFrozen = 1ull << 52,
    LodSameAsExtra = 1ull << 53,       // the extra attachments are not set apart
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
    u8 reserved00[0x10];
    ActorOpaqueComponent* pUnit;                        // +0x10: the actor
    const ActorModelUnitResource* pResource;            // +0x18
    ActorUnitStackNode stackNode;                       // +0x20
    ActorUnitListNode listNode;                         // +0x30
    const ActorModelLink* pModelLink;                   // +0x40
    const ActorShownLinks* pShownLinks;                 // +0x48
    ActorModelUnitA* pParent;                           // +0x50: its link is followed when its own is not alive
    ActorLodRequests* pLodRequests;                     // +0x58
    const ActorUnitPhysics* pPhysics;                   // +0x60
    f32 lodNearDistance;                                // +0x68
    u8 reserved6c[4];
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
    u8 extraLod;                                        // +0xb7: the extra attachments' (0: none)
    ActorUnitFlag flags;                                // +0xb8
    u16 wants;                                          // +0xc0
    u8 reserved0c2[2];
    ActorUnitWant wants2;                               // +0xc4
    ActorUnitHiddenFlag hiddenFlags;                    // +0xc6
    u8 reserved0c7;
    u8 attachmentMask;                                  // +0xc8: the actor's attachments its LOD steps
    u8 extraAttachmentMask;                             // +0xc9

    ActorFadeOwner* GetActor() const { return reinterpret_cast<ActorFadeOwner*>(pUnit); }
    static ActorModelUnitA* FromStackNode(ActorUnitStackNode* pNode) {
        return reinterpret_cast<ActorModelUnitA*>(reinterpret_cast<u8*>(pNode) - NN_OFFSETOF(ActorModelUnitA, stackNode));
    }
};
static_assert(NN_OFFSETOF(ActorModelUnitA, stackNode) == 0x20);
static_assert(NN_OFFSETOF(ActorModelUnitA, link) == 0x70);
static_assert(NN_OFFSETOF(ActorModelUnitA, pRoot) == 0x88);
static_assert(NN_OFFSETOF(ActorModelUnitA, distance2) == 0x94);
static_assert(NN_OFFSETOF(ActorModelUnitA, pQuery) == 0xa0);
static_assert(NN_OFFSETOF(ActorModelUnitA, lodClass) == 0xb4);
static_assert(NN_OFFSETOF(ActorModelUnitA, attachmentMask) == 0xc8);
static_assert(NN_OFFSETOF(ActorModelUnitA, updateFlags) == 0x9c);
static_assert(NN_OFFSETOF(ActorModelUnitA, hiddenKind) == 0xb5);
static_assert(NN_OFFSETOF(ActorModelUnitA, flags) == 0xb8);
static_assert(NN_OFFSETOF(ActorModelUnitA, wants2) == 0xc4);
static_assert(NN_OFFSETOF(ActorModelUnitA, hiddenFlags) == 0xc6);

/// The other model unit's flags (+0xd8) and wants (+0xe2)
enum class ActorUnitBFlag : u64 {
    Linked = 1ull << 20,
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

/// A walker of the walk list, and the queues it is put in
struct ActorWalker;
struct ActorWalkerQueue {
    s32 count;                                          // +0x0
    s32 capacity;                                       // +0x4
    ActorWalker** ppItems;                              // +0x8
};
struct ActorWalkerQueues {
    u8 reserved0000[0x3200];
    u8 flags;                                           // +0x3200: bit 0: open
    u8 reserved3201[0x3240 - 0x3201];
    ActorWalkerQueue queues[1];                         // +0x3240: by the walker's queueIndex
};
static_assert(NN_OFFSETOF(ActorWalkerQueues, queues) == 0x3240);
/// The walker's flags (+0x241)
enum class ActorWalkerFlag : u8 {
    Queued = 1u << 1,
    Skips = 3,                  // either bit: not queued this frame
};
NN_UTIL_ENUM_FLAGS(ActorWalkerFlag)
struct ActorWalker {
    u8 reserved000[0x20];
    s32 count;                                          // +0x20
    u8 reserved024[0x60 - 0x24];
    ActorWalkerQueues* pQueues;                         // +0x60
    u8 reserved068[0x241 - 0x68];
    ActorWalkerFlag flags;                              // +0x241
    u8 reserved242[0x24a - 0x242];
    u8 queueIndex;                                      // +0x24a
};
static_assert(NN_OFFSETOF(ActorWalker, pQueues) == 0x60);
static_assert(NN_OFFSETOF(ActorWalker, flags) == 0x241);
static_assert(NN_OFFSETOF(ActorWalker, queueIndex) == 0x24a);

/// The bits of the actor's request word (+0x4ac) beside its function and kind
enum class ActorRequestBit : u32 {
    Walking = 1u << 16,         // a walker of the walk list is on
};

/// The walk list (+0x1d0): its walkers are queued each frame, and the owner's request word tells whether any is on
struct ActorWalkList {
    struct Entry {
        ActorWalker* pWalker;                           // +0x00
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

    u8 reserved00[0x38];
    u64 runState;                                       // +0x38: 1: running
};
static_assert(NN_OFFSETOF(ActorCalcComponent, runState) == 0x38);

/// The appearance's kind: the ones libs looks at
enum class ActorAppearanceKind : s32 {
    NoShownStep = 8,            // the model's shown value is not stepped
};

/// The appearance component's parameter object (its class not known; engine::pActorAppearanceParamType): the values inherited
/// from the `$parent` unless their own byte is set
struct ActorAppearanceParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x78 - 0x28];
    ActorAppearanceKind kind;                           // +0x78
    u8 reserved7c[0x8a - 0x7c];
    u8 isChecked;                                       // +0x8a: then isShownStepped decides
    u8 reserved8b[0x8f - 0x8b];
    u8 isShownStepped;                                  // +0x8f
    u8 reserved90[0x94 - 0x90];
    u8 ownKind;                                         // +0x94
    u8 reserved95[0xa2 - 0x95];
    u8 ownIsChecked;                                    // +0xa2
    u8 reserveda3[2];
    u8 ownIsShownStepped;                               // +0xa5
};
static_assert(NN_OFFSETOF(ActorAppearanceParam, kind) == 0x78);
static_assert(NN_OFFSETOF(ActorAppearanceParam, isChecked) == 0x8a);
static_assert(NN_OFFSETOF(ActorAppearanceParam, isShownStepped) == 0x8f);
static_assert(NN_OFFSETOF(ActorAppearanceParam, ownKind) == 0x94);
static_assert(NN_OFFSETOF(ActorAppearanceParam, ownIsChecked) == 0xa2);
static_assert(NN_OFFSETOF(ActorAppearanceParam, ownIsShownStepped) == 0xa5);

struct ActorAppearanceResource {
    u8 reserved000[0x150];
    const ActorAppearanceParam* pParam;                 // +0x150
};
static_assert(NN_OFFSETOF(ActorAppearanceResource, pParam) == 0x150);

/// The appearance component (+0x2d0)
struct ActorAppearance {
    u8 reserved00[0x20];
    const ActorAppearanceResource* pResource;           // +0x20
};
static_assert(NN_OFFSETOF(ActorAppearance, pResource) == 0x20);

/// The linked proc's event kind: the ones libs looks at
enum class ActorLinkEvent : s32 {
    None = 0x16,
};

/// The event link (+0x3a8): the linked proc's event kind
struct ActorEventLink {
    u8 reserved000[0x18];
    ActorOpaqueComponent* pTakeArg;                     // +0x18: the link's TakeProc's argument
    ProcLink link;                                      // +0x20
    s32 linkKind;                                       // +0x38: 1: a proc to look at
    u8 reserved03c[0x174 - 0x3c];
    ActorLinkEvent event;                               // +0x174
    u8 reserved178[0x1a4 - 0x178];
    u16 flags;                                          // +0x1a4
};
static_assert(NN_OFFSETOF(ActorEventLink, link) == 0x20);
static_assert(NN_OFFSETOF(ActorEventLink, linkKind) == 0x38);
static_assert(NN_OFFSETOF(ActorEventLink, event) == 0x174);
static_assert(NN_OFFSETOF(ActorEventLink, flags) == 0x1a4);

/// The part list's flags (+0x22)
enum class ActorPartListFlag : u8 {
    Links = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(ActorPartListFlag)

/// The part list (+0x358)
struct ActorPartList {
    u8 reserved0000[0x22];
    ActorPartListFlag flags;                            // +0x22
    u8 reserved0023[0x1c38 - 0x23];
    u16 frameCount;                                     // +0x1c38: zeroed each frame before its steps
};
static_assert(NN_OFFSETOF(ActorPartList, flags) == 0x22);
static_assert(NN_OFFSETOF(ActorPartList, frameCount) == 0x1c38);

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
    ActorOpaqueComponent copyTarget[1];                 // +0x5b8: actor_part_b_apply's
    u8 reserved5b9[0x7d0 - 0x5b9];
    ActorLinkedPartState state;                         // +0x7d0
    u8 reserved7d8[0x7f4 - 0x7d8];
    u8 stage;                                           // +0x7f4
    u8 reserved7f5;
    u8 mode;                                            // +0x7f6
    u8 reserved7f7[0xfe0 - 0x7f7];
    const ActorLinkedPartA* pSource;                    // +0xfe0
};
static_assert(NN_OFFSETOF(ActorLinkedPartB, copyTarget) == 0x5b8);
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
    u8 reserved000[0x1ec];
    u8 flags;                                           // +0x1ec: bit 2
    u8 reserved1ed[7];
    u8 isSet;                                           // +0x1f4
};
static_assert(NN_OFFSETOF(ActorPartFlags, flags) == 0x1ec);
static_assert(NN_OFFSETOF(ActorPartFlags, isSet) == 0x1f4);

/// The placements' manager's actor links (placement manager +0x08), and the frame of the game
struct ActorLinkUnits;
struct GameFrame {
    u8 reserved000[0x1c4];
    u32 frame;                                          // +0x1c4: counts the game's frames
};
static_assert(NN_OFFSETOF(GameFrame, frame) == 0x1c4);
__attribute__((weak)) extern const GameFrame* const s_pGameFrame;

// The components' steps (the game's)
GUEST_CALL(actor_calc_component_running) bool IsCalcComponentRunning(ActorCalcComponent* pComponent);
GUEST_CALL(actor_model_unit_on) void LinkModelUnit(ActorOpaqueComponent* pUnit);
GUEST_CALL(actor_model_unit_off) void UnlinkModelUnit(ActorOpaqueComponent* pUnit);
GUEST_CALL(actor_model_unit_shown_locked) bool IsModelUnitShownLocked(ActorModelUnitA* pUnit);
GUEST_CALL(actor_model_shown_set) void SetActorModelShown(ActorFadeModel* pModel, f32 shown);
GUEST_CALL(actor_model_switch_reset) void ResetModelSwitch(ActorModelSwitch* pSwitch);
GUEST_CALL(actor_part_list_step_a) void StepPartListA(ActorPartList* pParts);
GUEST_CALL(actor_part_list_step_b) void StepPartListB(ActorPartList* pParts);
GUEST_CALL(actor_part_list_step_c) void StepPartListC(ActorPartList* pParts);
GUEST_CALL(actor_part_list_step_d) void StepPartListD(ActorPartList* pParts);
GUEST_CALL(actor_part_list_step_e) void StepPartListE(ActorPartList* pParts);
GUEST_CALL(actor_component200_calc) void CalcComponent200(ActorOpaqueComponent* pComponent, const ActorCalcRates* pRates);
GUEST_CALL(actor_component220_calc) void CalcComponent220(ActorOpaqueComponent* pComponent, const ActorCalcRates* pRates);
GUEST_CALL(actor_component420_calc) void CalcComponent420(ActorOpaqueComponent* pComponent, const ActorCalcRates* pRates);
GUEST_CALL(actor_event_link_event) ActorLinkEvent GetEventLinkEvent(ActorEventLink* pLink);
GUEST_CALL(actor_part_a_linked_actor) ActorFadeOwner* GetLinkedPartActor(ProcLink* pLink, s32 index, bool isLocked);
GUEST_CALL(actor_part_b_apply) void ApplyLinkedPartB(ActorOpaqueComponent* pTarget);
GUEST_CALL(actor_link_unit_view_bit0) void UpdateActorLinkUnit(ActorLinkUnits* pUnits, ActorRecord* pRecord);
GUEST_CALL(actor_model_state_update) void UpdateActorModelState(ActorFadeModel* pModel, const ActorCalcRates* pRates);

}  // namespace game
