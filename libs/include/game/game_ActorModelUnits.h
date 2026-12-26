#pragma once
// The actor model units' step of the frame (game::UpdateActorModelUnits): a job's threads take the units from its
// stack, each unit's root (the units its link leads up to), its shown state from its bodies' motion, its bounds against
// the views (the LOD class and the visibility class), its LOD and its jobs' LOD periods, its occlusion query,
// and the nearest units of each rank category; then the job's lists and ranks take the units

#include "engine/engine_Boundary.h"
#include "game/game_ActorModelCalc.h"
#include "game/game_ActorModelFade.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "settings/LODParam.h"

namespace gsys {
struct QueryBlock;
}  // namespace gsys

namespace game {

/// A run-time cast's type object (sead's RuntimeTypeInfo: engine::MakeTypeObject)
struct ActorTypeObject;

using engine::component::LODParam;
struct ActorModelUnitResource {
    u8 reserved000[0x150];
    const LODParam* pParam;    // +0x150
};
static_assert(NN_OFFSETOF(ActorModelUnitResource, pParam) == 0x150);

/// A physics body of the unit's physics: its transform of the frame and of the frame before
struct ActorBody;
struct GUEST_CLASS() ActorBodyShape {
    /// The body's centre in the body's space
    GUEST_VIRTUAL(0x28) void GetCenter(nn::util::Float3* pCenter, const ActorBody* pBody);
};
enum class ActorBodyFlag : u64 {
    Inactive = 3ull << 6,   // either bit: the body does not move by itself
    Lit = 1ull << 15,
};
NN_UTIL_ENUM_FLAGS(ActorBodyFlag)
/// The shape the body collides with
struct GUEST_CLASS() ActorCollisionShape {
    /// Its box where the transform places it
    GUEST_VIRTUAL(0x78) void GetBounds(sead::BoundBox3f* pBox, const nn::util::MatrixRowMajor4x3f& transform) const;
};
struct ActorBodyContacts;
struct ActorBody {
    u8 reserved000[0x28];
    const ActorCollisionShape* pCollisionShape;         // +0x28
    u8 reserved030[8];
    nn::os::MutexType mutex;                            // +0x38
    u8 reserved058[0x70 - 0x58];
    ActorBodyFlag flags;                                // +0x70
    ActorBodyShape* pShape;                             // +0x78
    nn::util::MatrixRowMajor4x3f transform;            // +0x80
    nn::util::MatrixRowMajor4x3f previous;             // +0xb0
    u8 reserved0e0[0x158 - 0xe0];
    const ActorBodyContacts* pContacts;                // +0x158
    u8 reserved160[0x258 - 0x160];
    u32 motionKind;                                     // +0x258: 0: kinematic (its rigid object's steps tell)
};
static_assert(NN_OFFSETOF(ActorBody, mutex) == 0x38);
static_assert(NN_OFFSETOF(ActorBody, flags) == 0x70);
static_assert(NN_OFFSETOF(ActorBody, transform) == 0x80);
static_assert(NN_OFFSETOF(ActorBody, previous) == 0xb0);
static_assert(NN_OFFSETOF(ActorBody, motionKind) == 0x258);
static_assert(NN_OFFSETOF(ActorBody, pCollisionShape) == 0x28);

/// A set of bodies, and how wet it is
struct ActorBodySet {
    static constexpr s32 WaterCount = 11;
    struct Item {
        u8 reserved00[0x30];
        ActorBody* pBody;                               // +0x30
    };
    struct Wetness {
        u8 reserved00[0x5c];
        f32 water[WaterCount];                          // +0x5c
        u8 reserved88[0xb4 - 0x88];
        f32 rain;                                       // +0xb4
        u8 reservedb8[0xf8 - 0xb8];
    };

    struct GUEST_CLASS() State {
        GUEST_VIRTUAL(0xb0) bool IsActive() const;
    };
    struct Material {
        u8 reserved00[9];
        u8 flags;                                       // +0x09
    };

    u8 reserved000[0x18];
    const State* pState;                                // +0x018
    u8 reserved020[0x35 - 0x20];
    s8 unk35;                                           // +0x035
    u8 reserved036[0x44 - 0x36];
    u16 flags44;                                        // +0x044
    u8 reserved046[0x50 - 0x46];
    const Material* pMaterial;                          // +0x050
    u8 reserved058[0x70 - 0x58];
    Wetness wetness[2];                                 // +0x070
    u8 reserved260;
    u8 wetnessIndex;                                    // +0x261: the one of this frame
    u8 reserved262[6];
    u8 flags268;                                        // +0x268
    u8 reserved269[0x318 - 0x269];
    sead::OffsetList<Item> bodies;                      // +0x318

    /// Whether its wetness counts (the bits' meanings are not known)
    bool IsWet() const { return (flags268 >> 2 & 1) != 0 && (flags44 & 0x14) == 0 && unk35 >= 0; }
    const Wetness& GetWetness() const { return wetness[wetnessIndex < 2 ? wetnessIndex : 0]; }
};
static_assert(sizeof(ActorBodySet::Wetness) == 0xf8);
static_assert(NN_OFFSETOF(ActorBodySet, wetnessIndex) == 0x261);
static_assert(NN_OFFSETOF(ActorBodySet, bodies) == 0x318);
/// The component +0x198: the actor's sets of bodies
struct ActorPhysicsBodies {
    struct Item {
        u8 reserved00[0x10];
        const ActorBodySet* pBodies;                    // +0x10
    };

    u8 reserved00[0x40];
    sead::OffsetList<Item> items;                       // +0x40
};

/// A body's velocity (linear, angular) of the step (the physics' world has it: libs has no physics)
GUEST_CALL() void GetBodyLinearVelocity(const ActorBody* pBody, nn::util::Float3* pVelocity, bool isWorld);
GUEST_CALL() void GetBodyAngularVelocity(const ActorBody* pBody, nn::util::Float3* pVelocity, bool isWorld);
/// Whether each element of the two matrices differs by at most eps
/// No element further apart than eps (math_matrix34_nearly_equal)
bool IsMatrixNearlyEqual(f32 eps, const nn::util::MatrixRowMajor4x3f& a, const nn::util::MatrixRowMajor4x3f& b);

/// The kinematic object of the unit's physics: its motion's step and its shape state
struct ActorRigidMotion {
    u8 reserved000[0x1d8];
    f32 speed;                                          // +0x1d8
    u8 reserved1dc[0x204 - 0x1dc];
    nn::util::Float3 drift;                             // +0x204
};
static_assert(NN_OFFSETOF(ActorRigidMotion, drift) == 0x204);
struct ActorRigidShapeState {
    s32 reserved00[4];
    s32 kind;                                           // +0x10: 1: at rest
};
struct ActorRigidShapes {
    u8 reserved00[0x40];
    const ActorRigidShapeState* pStates[3];             // +0x40
    u32 current;                                        // +0x58
};
static_assert(NN_OFFSETOF(ActorRigidShapes, current) == 0x58);
struct GUEST_CLASS() ActorRigidObject {
    /// Its speed (the class's own reads its motion's)
    GUEST_VIRTUAL(0x68) f32 GetSpeed();

    u8 reserved00[0x20];
    const ActorBody* pBody;                             // +0x20
    const ActorRigidMotion* pMotion;                    // +0x28
    u8 reserved30[0x48 - 0x30];
    const ActorRigidShapes* pShapes;                    // +0x48
};
static_assert(NN_OFFSETOF(ActorRigidObject, pMotion) == 0x28);
static_assert(NN_OFFSETOF(ActorRigidObject, pShapes) == 0x48);
struct ActorRigidController {
    u8 reserved00[8];
    ActorRigidObject* pObject;                          // +0x08
};

/// A body group of the unit's physics: its bodies (and a second record list whose +0x08 tells a fixed body)
struct ActorBodyRecord {
    u8 reserved00[8];
    const ActorBody* pBody;                             // +0x08
    u8 reserved10[8];
};
static_assert(sizeof(ActorBodyRecord) == 0x18);
struct ActorBodyAnchor {
    u8 reserved00[0x28];
    u32 key;                                            // +0x28: 0xffff in its low half (or 0xffff....): free
};
struct ActorAnchorRecord {
    u8 reserved00[8];
    const ActorBodyAnchor* pAnchor;                     // +0x08
    u8 reserved10[8];
};
static_assert(sizeof(ActorAnchorRecord) == 0x18);
struct ActorBodyGroup {
    u8 reserved00[0x10];
    s32 bodyCount;                                      // +0x10
    u8 reserved14[4];
    const ActorBodyRecord* pBodies;                     // +0x18
    s32 anchorCount;                                    // +0x20
    u8 reserved24[4];
    const ActorAnchorRecord* pAnchors;                  // +0x28
};
static_assert(NN_OFFSETOF(ActorBodyGroup, pAnchors) == 0x28);
struct ActorBodyGroupRef {
    u8 reserved00[8];
    const ActorBodyGroup* pGroup;                       // +0x08
};
struct GUEST_CLASS() ActorBodyGroupSource {
    GUEST_VIRTUAL(0x80) s32 GetGroupCount();
    GUEST_VIRTUAL(0xd0) const ActorBodyGroup* GetGroup(s32 index);
};
/// The unit's physics (+0x60)
struct ActorUnitPhysics {
    u8 reserved000[0x10];
    const ActorRigidController* pController;            // +0x010
    s32 groupCount;                                     // +0x018
    u8 reserved01c[4];
    const ActorBodyGroupRef* const* ppGroups;           // +0x020
    u8 reserved028[0x168 - 0x28];
    ActorBodyGroupSource* pMoreGroups;                  // +0x168: after the own ones
    u8 reserved170[0x190 - 0x170];
    const ActorBody* pMainBody;                         // +0x190: its transform is the actor's
};
static_assert(NN_OFFSETOF(ActorUnitPhysics, ppGroups) == 0x20);
static_assert(NN_OFFSETOF(ActorUnitPhysics, pMoreGroups) == 0x168);
static_assert(NN_OFFSETOF(ActorUnitPhysics, pMainBody) == 0x190);

/// The links of another actor the unit is shown with (+0x48)
struct ActorShownLinkPart {
    u8 reserved00[0x18];
    u8 flags;                                           // +0x18: bit 2: busy
    u8 reserved19[0x40 - 0x19];
    s32 count;                                          // +0x40
};
struct ActorShownLinks {
    u8 reserved00[0x10];
    const ActorFadeOwner* pActor;                       // +0x10
    u8 reserved18[0x70 - 0x18];
    const ActorShownLinkPart* pParts[2];                // +0x70
};
static_assert(NN_OFFSETOF(ActorShownLinks, pParts) == 0x70);

/// The model the unit draws (+0x40): its slots, and the class the run-time cast is to
struct ActorModelSlot {
    const u8* pTarget;                                  // +0x00: null: free
    u8 flags;                                           // +0x08: bits 0..1: pending
    u8 reserved09[0x2f];
};
static_assert(sizeof(ActorModelSlot) == 0x38);
struct ActorModelSlots {
    u8 reserved00[0x10];
    ActorModelSlot slots[4];                            // +0x10
};
struct GUEST_CLASS() ActorModelLink {
    /// The object as the class of the type object (sead's run-time cast), else null
    GUEST_VIRTUAL(0x0) const ActorModelLink* Cast(const ActorTypeObject* pType) const;

    u8 reserved00[0x18];
    const ActorModelSlots* pSlots;                      // +0x18
    u8 reserved20[0x8c - 0x20];
    u16 castFlags;                                      // +0x8c: of the cast's class: both low bits: kept
};
static_assert(NN_OFFSETOF(ActorModelLink, pSlots) == 0x18);
static_assert(NN_OFFSETOF(ActorModelLink, castFlags) == 0x8c);

/// Who asks the physics to leave the actor's bodies alone (the unit's +0x58), each by a hash
enum class ActorPhysicsRequest : u32 { Lod = 0x9610d708 };
struct ActorPhysicsRequests {
    u8 reserved00[0x48];
    u32 flags;                                          // +0x48: bit 6: no ranking
};
static_assert(NN_OFFSETOF(ActorPhysicsRequests, flags) == 0x48);
// The first request stops the bodies in the physics' world (libs has no physics)
GUEST_CALL() void AddPhysicsRequest(ActorPhysicsRequests* pRequests, const ActorPhysicsRequest* pHash);

/// The link that a unit follows up: its own while alive, else its parent unit's; null: none, or the unit linked to takes none
const ProcLink* GetFollowedLink(ActorModelUnitA& unit);

/// The unit's occlusion query (+0xa0): its report block and the stages of the block's three rows
enum class ActorQueryFlag : u8 {
    Read = 1u << 0,
    Visible = 1u << 1,
    Immediate = 1u << 2,   // its queue reads it the same frame
};
NN_UTIL_ENUM_FLAGS(ActorQueryFlag)
/// A row's stage: issued, then waiting a frame (unless immediate), then ready to read
enum class ActorQueryStage : u8 { None = 0, Issued = 1, Waiting = 2, Ready = 3 };
struct ActorUnitQuery {
    u8 reserved00[8];
    gsys::QueryBlock* pBlock;                           // +0x08
    u8 reserved10[8];
    u64 result;                                         // +0x18
    ActorQueryFlag flags;                               // +0x20
    u8 queue;                                           // +0x21: the render pipeline whose queue takes it
    ActorQueryStage stages[3];                          // +0x22: by row
};
static_assert(NN_OFFSETOF(ActorUnitQuery, result) == 0x18);
static_assert(NN_OFFSETOF(ActorUnitQuery, stages) == 0x22);

/// The query block as the class the unit's bounds are set in (the cast's)
struct GUEST_CLASS() ActorQueryBounds {
    GUEST_VIRTUAL(0x0) ActorQueryBounds* Cast(const ActorTypeObject* pType);

    u8 reserved00[0x80];
    nn::util::Float3 center;                            // +0x80
    f32 radius;                                         // +0x8c
    f32 height;                                         // +0x90
};
static_assert(NN_OFFSETOF(ActorQueryBounds, center) == 0x80);
static_assert(NN_OFFSETOF(ActorQueryBounds, height) == 0x90);

/// A render pipeline's queue of the query blocks to issue (the render root's pipeline records: +0x08)
struct ActorQueryQueue {
    u8 reserved00[0x50];
    s32 count;                                          // +0x50
    s32 capacity;                                       // +0x54
    gsys::QueryBlock** ppBlocks;                        // +0x58
    u8 reserved60[0x71 - 0x60];
    u8 isImmediate;                                     // +0x71
};
static_assert(NN_OFFSETOF(ActorQueryQueue, count) == 0x50);
static_assert(NN_OFFSETOF(ActorQueryQueue, isImmediate) == 0x71);
struct ActorQueryPipeline {
    u8 reserved00[8];
    ActorQueryQueue* pQueue;                            // +0x08
    u8 reserved10[0x50];
};
static_assert(sizeof(ActorQueryPipeline) == 0x60);

/// A view the units are tested against (an entry of the job's list; its node at +0x518)
struct ActorUnitView {
    nn::util::Float3 position;                          // +0x000: 0x7fc00000: none
    u8 reserved00c[0x18 - 0xc];
    f32 nearPlanes[4][4];                               // +0x018: x, y, z, distance (n.p - distance)
    u8 reserved058[0x118 - 0x58];
    f32 viewColumns[4][4];                              // +0x118: the view matrix by column
    u8 reserved158[0x1d8 - 0x158];
    f32 nearZ;                                          // +0x1d8
    f32 farZ;                                           // +0x1dc
    u8 reserved1e0[0x280 - 0x1e0];
    u8 hasViewMatrix;                                   // +0x280
    u8 reserved281[7];
    nn::util::Float3 previousPosition;                  // +0x288: 0x7fc00000: none
    u8 reserved294[0x2a0 - 0x294];
    f32 sidePlanes[4][4];                               // +0x2a0: x, y, z, distance
    u8 reserved2e0[0x340 - 0x2e0];
    f32 cameraMatrix[3][4];                             // +0x340: by row
    u8 reserved370[0x460 - 0x370];
    f32 coverNear;                                      // +0x460
    f32 coverFar;                                       // +0x464
    u8 reserved468[0x474 - 0x468];
    f32 projectionScale;                                // +0x474
    u8 reserved478[0x508 - 0x478];
    u8 hasCamera;                                       // +0x508
    u8 reserved509[7];
    u8 isOccluding;                                     // +0x510: bit 0
    u8 reserved511[7];
    sead::ListNode node;                                // +0x518

    static ActorUnitView* FromNode(sead::ListNode* pNode) { return nn::util::ContainerOf(pNode, &ActorUnitView::node); }
};
static_assert(NN_OFFSETOF(ActorUnitView, nearPlanes) == 0x18);
static_assert(NN_OFFSETOF(ActorUnitView, viewColumns) == 0x118);
static_assert(NN_OFFSETOF(ActorUnitView, nearZ) == 0x1d8);
static_assert(NN_OFFSETOF(ActorUnitView, hasViewMatrix) == 0x280);
static_assert(NN_OFFSETOF(ActorUnitView, previousPosition) == 0x288);
static_assert(NN_OFFSETOF(ActorUnitView, sidePlanes) == 0x2a0);
static_assert(NN_OFFSETOF(ActorUnitView, cameraMatrix) == 0x340);
static_assert(NN_OFFSETOF(ActorUnitView, coverNear) == 0x460);
static_assert(NN_OFFSETOF(ActorUnitView, projectionScale) == 0x474);
static_assert(NN_OFFSETOF(ActorUnitView, hasCamera) == 0x508);
static_assert(NN_OFFSETOF(ActorUnitView, isOccluding) == 0x510);
static_assert(NN_OFFSETOF(ActorUnitView, node) == 0x518);

/// A list of units by their list node (+0x30): the job's lists and the thread's
using ActorUnitList = sead::OffsetList<ActorModelUnitA>;

/// The nearest units of a rank category (six, by their key: the distance, or minus its inverse when the test says so)
struct ActorUnitRank {
    static constexpr s32 Capacity = 6;

    ActorModelUnitA* pUnits[Capacity];                  // +0x00
    u64 invertsKey;                                     // +0x30: the game's code (engine::GuestCode)
    s32 count;                                          // +0x38
    s32 capacity;                                       // +0x3c
};
static_assert(sizeof(ActorUnitRank) == 0x40);
GUEST_CODE(model_unit_rank_inverted) bool CallRankInverts(engine::GuestCode code, const ActorModelUnitA* pUnit);
struct ActorUnitRankSet {
    u8 reserved000[0x140];
    ActorUnitRank rank;                                 // +0x140
    u8 reserved180[0x280 - 0x180];
};
static_assert(sizeof(ActorUnitRankSet) == 0x280);

/// What tells whether a unit is looked at this frame (job +0x950)
struct GUEST_CLASS() ActorUnitFilter {
    GUEST_VIRTUAL(0x30) bool IsLookedAt(ActorModelUnitA* pUnit);
};

/// A job of the units' step: its threads take the units off the stack
enum class ActorUnitJobMode : u8 {
    NoDistanceLod = 1u << 0,
    ForceLod = 1u << 1,
    NoQueryHold = 1u << 4,
};
NN_UTIL_ENUM_FLAGS(ActorUnitJobMode)
struct ActorModelUnitJob {
    static constexpr s32 RankCategoryCount = 3;

    u8 reserved000[0x30];
    sead::OffsetList<ActorModelUnitA> units;            // +0x030: the units (the first one's stack mark ends the stack)
    nn::os::MutexType mutex;                            // +0x048
    ActorUnitList lists[3];                             // +0x068: rooted and kept, rooted, unrooted
    ActorUnitRankSet ranks[RankCategoryCount];          // +0x0b0
    u8 reserved830[0x8c8 - 0x830];
    ActorUnitStackNode* pStack;                         // +0x8c8
    s32 activeCount;                                    // +0x8d0
    u8 isBusy;                                          // +0x8d4: cleared (and its waiters told) by the last thread out
    u8 reserved8d5[3];
    sead::ListImpl views;                               // +0x8d8: the views (ActorUnitView::node)
    u8 reserved8f0[0x928 - 0x8f0];
    u32 frame;                                          // +0x928
    u8 reserved92c[0x950 - 0x92c];
    ActorUnitFilter* pFilter;                           // +0x950
    u8 reserved958[0x9f0 - 0x958];
    ActorUnitJobMode mode;                              // +0x9f0
    u8 queryPhase;                                      // +0x9f1: bit 0
};
static_assert(NN_OFFSETOF(ActorModelUnitJob, mutex) == 0x48);
static_assert(NN_OFFSETOF(ActorModelUnitJob, lists) == 0x68);
static_assert(NN_OFFSETOF(ActorModelUnitJob, ranks) == 0xb0);
static_assert(NN_OFFSETOF(ActorModelUnitJob, pStack) == 0x8c8);
static_assert(NN_OFFSETOF(ActorModelUnitJob, isBusy) == 0x8d4);
static_assert(NN_OFFSETOF(ActorModelUnitJob, views) == 0x8d8);
static_assert(NN_OFFSETOF(ActorModelUnitJob, frame) == 0x928);
static_assert(NN_OFFSETOF(ActorModelUnitJob, pFilter) == 0x950);
static_assert(NN_OFFSETOF(ActorModelUnitJob, mode) == 0x9f0);

/// The step of the job's units (each thread of the job runs it)
GUEST_REPLACE() void UpdateActorModelUnits(ActorModelUnitJob& job);

// The run-time cast's type objects (their guarded statics) and their tables
extern const void* pActorModelLinkType;
extern const void* const pActorModelLinkTypeVtable[];
extern const void* pActorQueryBoundsType;
extern const void* const pActorQueryBoundsTypeVtable[];

}  // namespace game
