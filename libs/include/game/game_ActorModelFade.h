#pragma once

#include "agl/agl_Parameter.h"
#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_TreeMap.h"
#include "settings/ActiveCameraAlphaParam.h"

namespace game {

struct ActorTransformBlock;

using game::component::ActiveCameraAlphaParam;

/// ActiveCameraAlphaParam::AlphaControlType: what the model's alpha goes to
enum class FadeMode : s32 { Visibility = 0, Delegated = 1, Target = 2 };

/// The counted resource of the parameter object (the engine's: as GameBancParamResource)
struct ActorModelParamResource {
    u8 reserved000[0x150];
    const ActiveCameraAlphaParam* pParam;   // +0x150
    u8 reserved158[0x164 - 0x158];
    u32 refCount;                    // +0x164
};
static_assert(NN_OFFSETOF(ActorModelParamResource, pParam) == 0x150);
static_assert(NN_OFFSETOF(ActorModelParamResource, refCount) == 0x164);

struct ActorFadeOwner;

/// The fade model's flags (+0x120)
enum class ActorFadeModelFlag : u32 {
    HiddenChanged = 1u << 0,
    AlphaChanged = 1u << 8,
    ShownMaxChanged = 5u << 8,   // (with the alpha's)
    ShownChanged = 1u << 13,
};
NN_UTIL_ENUM_FLAGS(ActorFadeModelFlag)
/// The fade model's state bits (+0x128)
enum class ActorFadeModelState : u8 {
    Unk1 = 1u << 1,
    Busy = 1u << 2,         // the actor keeps ActorCalcFlag::ModelBusy while it is set
    NoShownStep = 0xc,      // either bit: the shown value is not stepped
    ShownMax = 1u << 7,     // shownMax bounds the shown value (else 1)
};
NN_UTIL_ENUM_FLAGS(ActorFadeModelState)

/// The model whose alpha the fade sets
struct ActorFadeModel {
    u8 reserved000[0x18];
    ActorFadeOwner* pActor;          // +0x18
    u8 reserved020[0x7c - 0x20];
    f32 alpha;                       // +0x7c
    f32 shownMax;                    // +0x80
    f32 unk84;                       // +0x84: 1, or shownMax (state bit 6)
    f32 shown;                       // +0x88: stepped by 1/6 a frame toward shownMax or 0 (SetActorModelShown)
    u8 reserved08c[0xe4 - 0x8c];
    u8 hiddenBits;                   // +0x0e4: any: hidden
    u8 reserved0e5[0x120 - 0xe5];
    ActorFadeModelFlag flags;        // +0x120
    u8 reserved124[4];
    ActorFadeModelState state;       // +0x128
};
static_assert(NN_OFFSETOF(ActorFadeModel, pActor) == 0x18);
static_assert(NN_OFFSETOF(ActorFadeModel, alpha) == 0x7c);
static_assert(NN_OFFSETOF(ActorFadeModel, shownMax) == 0x80);
static_assert(NN_OFFSETOF(ActorFadeModel, shown) == 0x88);
static_assert(NN_OFFSETOF(ActorFadeModel, flags) == 0x120);
static_assert(NN_OFFSETOF(ActorFadeModel, state) == 0x128);

struct ActorModelFade;
struct ActorCalcRates;
struct ActorCalcBody;
struct ActorModelSwitch;
struct ActorModelUnitA;
struct ActorModelUnitB;
struct ActorWalkList;
struct ActorCalcComponent;
struct ActorLocalShadow;
struct ActorEventLink;
struct ActorLinkedPartA;
struct ActorLinkedPartB;
struct ActorPartList;
struct ActorProcWatch;
struct ActorPartFlags;
struct ActorOpaqueComponent;
struct ActorModelSwitchTarget;
struct ActorController;
struct ActorModelSource;
struct ActorComponent1d8;
struct ActorComponent2f0;
struct ActorComponent200;
struct ActorComponent220;

/// The actor's components (actor +0x270); each null when the actor has none
struct ActorFadeModelHolder {
    const ActorController* pController;      // +0x000
    ActorModelSource* pModelSource;          // +0x008
    ActorCalcBody* pBody;                    // +0x010
    u8 reserved018[0x68 - 0x18];
    ActorModelSwitch* pSwitch;               // +0x068
    ActorModelSwitchTarget* pSwitchTarget;   // +0x070: what a switch's actor sets
    u8 reserved078[0xb0 - 0x78];
    ActorModelUnitA* pUnitA;                 // +0x0b0
    ActorModelUnitB* pUnitB;                 // +0x0b8
    u8 reserved0c0[0x108 - 0xc0];
    ActorModelFade* pFade;                   // +0x108
    u8 reserved110[0x1d0 - 0x110];
    ActorWalkList* pWalkList;                // +0x1d0
    const ActorComponent1d8* pComponent1d8;  // +0x1d8
    u8 reserved1e0[0x1f8 - 0x1e0];
    ActorCalcComponent* pCalcComponent;      // +0x1f8
    ActorComponent200* pComponent200;        // +0x200
    u8 reserved208[0x220 - 0x208];
    ActorComponent220* pComponent220;        // +0x220
    u8 reserved228[0x260 - 0x228];
    ActorFadeModel* pModel;                  // +0x260
    u8 reserved268[0x2d0 - 0x268];
    ActorLocalShadow* pLocalShadow;          // +0x2d0
    u8 reserved2d8[0x2f0 - 0x2d8];
    const ActorComponent2f0* pComponent2f0;  // +0x2f0
    u8 reserved2f8[0x358 - 0x2f8];
    ActorPartList* pParts;                   // +0x358
    ActorLinkedPartB* pLinkedPartB;          // +0x360
    ActorLinkedPartA* pLinkedPartA;          // +0x368
    u8 reserved370[0x3a8 - 0x370];
    ActorEventLink* pEventLink;              // +0x3a8
    u8 reserved3b0[0x3d0 - 0x3b0];
    ActorProcWatch* pProcWatch;              // +0x3d0
    u8 reserved3d8[0x420 - 0x3d8];
    ActorOpaqueComponent* pComponent420;     // +0x420: f_802320b0's
    u8 reserved428[0x458 - 0x428];
    ActorPartFlags* pPartFlags;              // +0x458
};
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pBody) == 0x10);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pSwitch) == 0x68);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pUnitA) == 0xb0);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pFade) == 0x108);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pWalkList) == 0x1d0);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pCalcComponent) == 0x1f8);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pComponent220) == 0x220);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pModel) == 0x260);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pLocalShadow) == 0x2d0);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pParts) == 0x358);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pEventLink) == 0x3a8);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pProcWatch) == 0x3d0);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pComponent420) == 0x420);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pPartFlags) == 0x458);

/// The actor record's flags (+0x98)
enum class ActorRecordFlag : u32 {
    LinkPending = 1u << 11,
    Linked = 1u << 13,
    SwitchOff = 1u << 30,
};
NN_UTIL_ENUM_FLAGS(ActorRecordFlag)

/// The actor's record in the placements (actor +0x3d8)
struct ActorRecord {
    u8 reserved00[0x98];
    ActorRecordFlag flags;                   // +0x98
};
static_assert(NN_OFFSETOF(ActorRecord, flags) == 0x98);

/// An attachment of the actor (actor +0x2c0..+0x2d8) and its state (+0x28)
/// The attachment state's flags (+0x17)
enum class ActorAttachmentFlag : u8 {
    Idle = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(ActorAttachmentFlag)
struct ActorAttachmentState {
    u8 reserved00[0x14];
    u8 lodPeriod;                            // +0x14: the frames between its steps (0: none; the unit's LOD)
    u8 lodPhase;                             // +0x15: the frame its steps count from
    u8 reserved16;
    ActorAttachmentFlag flags;               // +0x17
};
static_assert(NN_OFFSETOF(ActorAttachmentState, lodPeriod) == 0x14);
struct ActorAttachment {
    u8 reserved00[0x28];
    ActorAttachmentState* pState;            // +0x28
};

/// The actor's state (+0x2c): the ones libs looks at
enum class ActorState : s32 {
    Unk3 = 3,
    Active = 4,
    Deleting = 5,
    Sleeping = 6,
};
/// The actor's state flags (+0x30)
enum class ActorStateFlag : u32 {
    SleepKinds = 0x3ff,         // a bit for each kind of request to sleep (RequestActorB)
    StopKinds = 0xfc00,         // the same of RequestActorC
    Deleting = 1u << 16,
    Sleeping = 1u << 18,
    Unk19 = 1u << 19,
    Stopping = 1u << 20,
    Unk21 = 1u << 21,
    DeletingKind2 = 1u << 22,
};
NN_UTIL_ENUM_FLAGS(ActorStateFlag)
/// The actor's calc flags of the frame (+0x6a4)
enum class ActorCalcFlag : u32 {
    TimerStep = 1u << 0,       // the frame timer's steps (else the arguments')
    NoHashC = 1u << 3,         // the frame's third flag is not looked at
    ModelOnly = 1u << 6,       // the model's own steps alone this frame
    Skip = 1u << 7,            // nothing this frame
    PostCalc = 1u << 13,       // the post-calc runs
    PostCalcAlways = 0xc000,   // ... whatever the attachments
    ModelBusy = 1u << 29,
};
NN_UTIL_ENUM_FLAGS(ActorCalcFlag)
/// The actor's flags at +0x760
enum class ActorFlag760 : u32 {
    EventSent = 1u << 21,
    KeepShown = 1u << 26,
};
NN_UTIL_ENUM_FLAGS(ActorFlag760)

/// An event's name, hashed
struct ActorEventKey {
    u32 hash;

    s32 Compare(const ActorEventKey& other) const { return hash < other.hash ? -1 : hash > other.hash ? 1 : 0; }
};

/// The actor (an engine actor; its class is not known): the fade's and the model calc's fields
struct GUEST_CLASS() ActorFadeOwner {
    /// whether the actor is awake: its model switch follows flags464 then, and its model units may be among the nearest
    /// (the class's own: its request names no function)
    GUEST_VIRTUAL(0x110) bool IsAwake();
    /// told of a request to delete it, of one that its uses refuse, of one to sleep, of one to stop
    GUEST_VIRTUAL(0xe0) void OnDeleteRequested(s32 kind);
    GUEST_VIRTUAL(0xe8) void OnDeleteRefused();
    GUEST_VIRTUAL(0xf0) void OnSleepRequested(s32 kind);
    GUEST_VIRTUAL(0x100) void OnStopRequested(s32 kind);
    /// the request of the frame for actor_request_a (true: one, its kind in *pKind)
    GUEST_VIRTUAL(0x118) bool GetRequestA(s32* pKind);
    /// the same for actor_request_b
    GUEST_VIRTUAL(0x120) bool GetRequestB(s32* pKind);
    /// the same for actor_request_d (actor_request_b while it sleeps)
    GUEST_VIRTUAL(0x128) bool GetRequestD(s32* pKind);
    /// told when the frame's flag 0xfd709f05 is not set, while awake
    GUEST_VIRTUAL(0x210) void OnCalcUnflagged();
    /// the actor's stamp of the frame: whether it is marked
    GUEST_VIRTUAL(0x2e0) bool IsStampMarked();
    /// the frame timer's group whose rate steps its model units' time (the class's own: the byte at +0xbf)
    GUEST_VIRTUAL(0x1c8) u8 GetTimeGroup();

    u8 reserved000[0x2c];
    ActorState state;                         // +0x2c
    ActorStateFlag stateFlags;                // +0x30
    u8 reserved034[0x270 - 0x34];
    ActorFadeModelHolder* pModelHolder;       // +0x270
    u8 reserved278[0x2c0 - 0x278];
    ActorAttachment* pAttachments[4];         // +0x2c0
    u8 reserved2e0[0x31c - 0x2e0];
    nn::util::Float3 position;                // +0x31c
    nn::util::Float3 rotation[3];             // +0x328: the rows
    nn::util::Float3 scale;                   // +0x34c
    u8 reserved358[0x3b8 - 0x358];
    nn::util::Float3 boundsMin;               // +0x3b8: its box in its space (min above max: none)
    nn::util::Float3 boundsMax;               // +0x3c4
    u8 reserved3d0[8];
    ActorRecord* pRecord;                     // +0x3d8
    u8 reserved3e0[0x464 - 0x3e0];
    u32 flags464;                             // +0x464: bits 0..1: the model's own steps; bit 5: the model switch off
    sead::TreeMap<ActorEventKey, s32> events;   // +0x468
    nn::os::MutexType eventMutex;             // +0x488
    u32 flags4a8;                             // +0x4a8: bit 0: the record's link to update; 12: an event was sent or taken
    u32 request;                              // +0x4ac: bits 0..1 the request function (actor_request_a..c), 2..5 its kind;
                                              // 12..15 how many model units are linked
    u8 reserved4b0[0x518 - 0x4b0];
    u8 flags518;                              // +0x518: bits 0..3: a model-only frame still checks ActorCalcFlag::Skip
    u8 flags519;                              // +0x519: bit 2: the model switch is on
    u8 reserved51a[0x6a4 - 0x51a];
    ActorCalcFlag calcFlags;                  // +0x6a4
    u8 reserved6a8[4];
    u32 calcFrame;                            // +0x6ac: the frame calcFlags were made in
    u8 reserved6b0[0x760 - 0x6b0];
    ActorFlag760 flags760;                    // +0x760
};
static_assert(NN_OFFSETOF(ActorFadeOwner, state) == 0x2c);
static_assert(NN_OFFSETOF(ActorFadeOwner, stateFlags) == 0x30);
static_assert(NN_OFFSETOF(ActorFadeOwner, pModelHolder) == 0x270);
static_assert(NN_OFFSETOF(ActorFadeOwner, pAttachments) == 0x2c0);
static_assert(NN_OFFSETOF(ActorFadeOwner, position) == 0x31c);
static_assert(NN_OFFSETOF(ActorFadeOwner, rotation) == 0x328);
static_assert(NN_OFFSETOF(ActorFadeOwner, scale) == 0x34c);
static_assert(NN_OFFSETOF(ActorFadeOwner, boundsMin) == 0x3b8);
static_assert(NN_OFFSETOF(ActorFadeOwner, pRecord) == 0x3d8);
static_assert(NN_OFFSETOF(ActorFadeOwner, flags464) == 0x464);
static_assert(NN_OFFSETOF(ActorFadeOwner, events) == 0x468);
static_assert(NN_OFFSETOF(ActorFadeOwner, eventMutex) == 0x488);
static_assert(NN_OFFSETOF(ActorFadeOwner, request) == 0x4ac);
static_assert(NN_OFFSETOF(ActorFadeOwner, flags519) == 0x519);
static_assert(NN_OFFSETOF(ActorFadeOwner, calcFlags) == 0x6a4);
static_assert(NN_OFFSETOF(ActorFadeOwner, calcFrame) == 0x6ac);
static_assert(NN_OFFSETOF(ActorFadeOwner, flags760) == 0x760);

/// The fade's flags (+0x48)
enum class ActorModelFadeFlag : u8 {
    Fades = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(ActorModelFadeFlag)

/// An actor model's fade and its transform blocks (f_800cc4b0's object; its class not known)
struct ActorModelFade {
    static constexpr u8 kFrameCounterOff = 0xff;   // the frame counter that never counts

    u8 reserved00[0x10];
    ActorModelParamResource* pParamResource;  // +0x10
    ActorFadeOwner* pOwner;                   // +0x18
    s32 blockCount;                           // +0x20
    u8 pad24[4];
    ActorTransformBlock** ppBlocks;           // +0x28
    u8 reserved30[0x10];
    f32 fade;                                 // +0x40
    f32 targetScale;                          // +0x44: the target mode's scale of the target (cleared each frame)
    ActorModelFadeFlag flags;                 // +0x48
    u8 frameCounter;                          // +0x49
};
static_assert(NN_OFFSETOF(ActorModelFade, pParamResource) == 0x10);
static_assert(NN_OFFSETOF(ActorModelFade, blockCount) == 0x20);
static_assert(NN_OFFSETOF(ActorModelFade, ppBlocks) == 0x28);
static_assert(NN_OFFSETOF(ActorModelFade, fade) == 0x40);
static_assert(NN_OFFSETOF(ActorModelFade, frameCounter) == 0x49);

/// The game state's flags (+0x250): any of the three keeps the blocks written
enum class ActorFadeGameFlag : u16 {
    ForceA = 1u << 4,
    ForceB = 1u << 5,
    ForceC = 1u << 7,
};
NN_UTIL_ENUM_FLAGS(ActorFadeGameFlag)

/// The game state whose flags keep the blocks written while nothing is shown
struct ActorFadeGameState {
    u8 reserved000[0x250];
    ActorFadeGameFlag flags;                  // +0x250
};
static_assert(NN_OFFSETOF(ActorFadeGameState, flags) == 0x250);

__attribute__((weak)) extern const ActorFadeGameState* const s_pActorFadeGameState;

/// The fade's step of the frame: the target mode moves the fade toward the parameter's target, the visibility mode
/// toward the blocks' coverage (and writes the blocks' transforms every eighth frame while it fades), the delegated
/// mode only writes the blocks (actor_model_fade_update_delegated); then the model's alpha (actor_model_fade_update)
GUEST_REPLACE(actor_model_fade_update) void UpdateActorModelFade(ActorModelFade& fade, const f32& frameRate);

}  // namespace game
