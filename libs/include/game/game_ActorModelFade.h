#pragma once

#include "agl/agl_Parameter.h"
#include "engine/engine_Boundary.h"
#include "game/game_ProcLink.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_BoundBox.h"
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

/// What of the model state changed and is not in the materials yet (+0x120)
enum class ActorFadeModelFlag : u32 {
    HiddenChanged = 1u << 0,
    KindChanged = 1u << 1,          // (the alpha's change does it)
    BlendColorAChanged = 1u << 2,
    Unk74Changed = 1u << 3,
    CastsChanged = 1u << 4,
    BlendColorBChanged = 1u << 6,
    FrameCountChanged = 1u << 7,
    AlphaChanged = 1u << 8,
    FadeStateChanged = 1u << 9,
    ShownMaxChanged = 5u << 8,      // (with the alpha's; its own bit lasts until the next frame, for the linked models)
    ShownMaxOnly = 1u << 10,
    FirstViewChanged = 1u << 11,
    TakesAll = 1u << 12,            // the next inheritance takes everything
    ShownChanged = 1u << 13,
    DamageChanged = 1u << 14,
    StunChanged = 1u << 15,
    ShadowLightChanged = 1u << 16,
    GlassTruthChanged = 1u << 17,
    SmallViewChanged = 1u << 18,
    PetrifiedChanged = 1u << 19,
    ErosionChanged = 1u << 20,
    RainWetChanged = 1u << 21,
    RainWetMaskChanged = 1u << 22,
    WaterWetChanged = 1u << 23,
    GhostChanged = 1u << 24,
    CharaLightChanged = 1u << 25,
    State24Changed = 1u << 26,
    WarpChanged = 1u << 27,
    WarpKindChanged = 1u << 28,
    StopEffectChanged = 1u << 29,
    CausticsChanged = 1u << 30,
    DirtChanged = 1u << 31,
};
NN_UTIL_ENUM_FLAGS(ActorFadeModelFlag)
/// The model's state bits (+0x128)
enum class ActorFadeModelState : u32 {
    Unk1 = 1u << 1,
    Busy = 1u << 2,         // shownMax rises to 1; the actor keeps ActorCalcFlag::ModelBusy while it is set
    Falls = 1u << 3,        // shownMax falls to 0
    NoShownStep = 0xc,      // either bit: the shown value is not stepped
    FadesWhole = 1u << 4,   // the models fade though the alpha is 1
    NoFade = 1u << 5,       // the alpha alone, the models do not fade
    ShadowRises = 1u << 6,  // unk84 follows shownMax while it rises
    ShownMax = 1u << 7,     // shownMax bounds the shown value (else 1); unk84 follows it while it falls
    TimeLights = 1u << 8,   // the models' lights go off while they are hidden
    RaisesLod = 1u << 10,
    ForcedLod = 1u << 11,
    TimeLightsOff = 1u << 12,
    TakesAll = 1u << 13,    // as ActorFadeModelFlag::TakesAll
    WaitsForFade = 1u << 14,   // the body's request waits until nothing is shown
    GlassTruth = 1u << 16,  // the lens of truth decides over glassTruthRatio
    HiddenWithoutTruth = 1u << 17,
    OwnShadowLight = 1u << 23,   // shadowLight is the actor's own light in the local shadow, not one it is a caster of
    CastsInC = 1u << 24,    // the models are among the local shadow's casters of its second gate
    EyeOuter = 1u << 25,    // the scene's pool gives the model an outer eye while it fades
};
NN_UTIL_ENUM_FLAGS(ActorFadeModelState)
/// What waits for the next step (+0x130)
enum class ActorFadeModelPending : u32 {
    RaiseLod = 1u << 0,
    ForceLod = 1u << 1,
    ResetLod = 1u << 2,
    LeavesShadowLight = 1u << 3,
};
NN_UTIL_ENUM_FLAGS(ActorFadeModelPending)

/// The model state of an actor: what its models' materials show of the actor
struct ActorFadeModel {
    static constexpr s32 NoIndex = -1;
    static constexpr u8 NoForcedLod = 0xff;
    static constexpr s32 WetParamCount = 3;

    u8 reserved000[0x18];
    ActorFadeOwner* pActor;          // +0x18
    nn::util::Float4 blendColorA;    // +0x20: p_model_blend_color is the two colours by their weights (w)
    nn::util::Float4 blendColorB;    // +0x30
    nn::util::Float4 waterWet[WetParamCount];   // +0x40: p_local_water_wet_param0 to 2
    u8 reserved070[4];
    f32 unk74;                       // +0x74
    f32 alphaScale;                  // +0x78: times alpha
    f32 alpha;                       // +0x7c
    f32 shownMax;                    // +0x80
    f32 unk84;                       // +0x84: 1, or shownMax (ActorFadeModelState::ShadowRises, ShownMax)
    f32 shown;                       // +0x88: stepped by 1/6 a frame toward shownMax or 0 (SetActorModelShown); of the shadow
    f32 frameCount;                  // +0x8c: p_frame_count_coef
    f32 unk90;                       // +0x90
    f32 unk94;                       // +0x94
    f32 damageRatio;                 // +0x98: p_damage_ratio
    f32 stunRatio;                   // +0x9c: p_stun_ratio
    f32 glassTruthRatio;             // +0xa0: times the alpha and the shadow
    s32 shadowLight;                 // +0xa4: a slot of the local shadow, or NoIndex
    s32 smallViewSubIndex;           // +0xa8
    f32 petrifiedRatio;              // +0xac: p_death_petrified_ratio
    f32 erosionRatio;                // +0xb0: p_death_erosion_ratio
    f32 rainWetRatio;                // +0xb4: p_local_rain_wet_ratio
    f32 rainWetMaskRatio;            // +0xb8: p_local_rain_wet_mask_ratio
    f32 ghostRatio;                  // +0xbc: p_gohst_efficiency_ratio
    f32 warpRatio;                   // +0xc0
    f32 stopEffectRatio;             // +0xc4: p_stop_effect_ratio
    f32 stopEffectColorScale;        // +0xc8: p_stop_effect_color_scale
    f32 causticsRatio;               // +0xcc: p_chara_reflection_caustics_ratio, _start_height_ratio, _end_height_ratio
    f32 causticsStartHeightRatio;    // +0xd0
    f32 causticsEndHeightRatio;      // +0xd4
    f32 dirtRatio;                   // +0xd8: p_dirt_effect_ratio
    s32 warpKind;                    // +0xdc: of WarpParam::WarpUnitParam
    u16 materialGroupId;             // +0xe0
    u8 shownKind;                    // +0xe2: how shownKindAlpha moves (a row of the table in game_ActorModelState.cpp)
    u8 forcedLod;                    // +0xe3
    u8 hiddenBits;                   // +0xe4: any: hidden
    u8 isInFirstView;                // +0xe5
    u8 isCaster;                     // +0xe6: the materials cast far shadows (gsys::ViewEntryFlag::FarCast)
    u8 reserved0e7;
    u8 usesShadowLight;              // +0xe8: 1: the models cast in shadowLight
    u8 isInSmallView;                // +0xe9
    u8 isInSmallViewOnly;            // +0xea
    u8 hasNoCharaLight;              // +0xeb: 1: p_chara_light_mask_valid_ratio is 0
    u8 hasState24;                   // +0xec: gsys::MaterialState::Summary40Bit
    u8 reserved0ed[3];
    s32 probePoint;                  // +0xf0: of gsys::LightProbePoints
    nn::util::Float3 position;       // +0xf4: the shape blocks' (Row_Params)
    sead::BoundBox3f bounds;         // +0x100: the same, from the position
    f32 shownKindAlpha;              // +0x118: times the alpha
    f32 shownStep;                   // +0x11c: of shownMax and shownKindAlpha in a frame
    ActorFadeModelFlag flags;        // +0x120
    u32 written;                     // +0x124: a bit for each part (ActorModelPart) the materials have
    ActorFadeModelState state;       // +0x128
    u8 reserved12c[4];
    ActorFadeModelPending pending;   // +0x130
    u8 unk134;                       // +0x134: zeroed by each step
    u8 reserved135;
    u8 showsTimeLights;              // +0x136: 1: the lights are on again with the next step
    u8 reserved137[0x258 - 0x137];
    u32 scaleHash;                   // +0x258: of the groups' scales, as the shape blocks have them
    u8 reserved25c[4];
    ProcLink link;                   // +0x260: the actor whose model state it takes over
    u8 reserved278[0x2a8 - 0x278];
    u32 inheritedParts;              // +0x2a8: a bit for each ActorModelPart
    u8 reserved2ac[4];
    s32 eyeOuter;                    // +0x2b0: of gsys::EyeOuterPool, or NoIndex
};
static_assert(NN_OFFSETOF(ActorFadeModel, pActor) == 0x18);
static_assert(NN_OFFSETOF(ActorFadeModel, waterWet) == 0x40);
static_assert(NN_OFFSETOF(ActorFadeModel, alpha) == 0x7c);
static_assert(NN_OFFSETOF(ActorFadeModel, shownMax) == 0x80);
static_assert(NN_OFFSETOF(ActorFadeModel, shown) == 0x88);
static_assert(NN_OFFSETOF(ActorFadeModel, shadowLight) == 0xa4);
static_assert(NN_OFFSETOF(ActorFadeModel, warpKind) == 0xdc);
static_assert(NN_OFFSETOF(ActorFadeModel, hiddenBits) == 0xe4);
static_assert(NN_OFFSETOF(ActorFadeModel, position) == 0xf4);
static_assert(NN_OFFSETOF(ActorFadeModel, flags) == 0x120);
static_assert(NN_OFFSETOF(ActorFadeModel, state) == 0x128);
static_assert(NN_OFFSETOF(ActorFadeModel, pending) == 0x130);
static_assert(NN_OFFSETOF(ActorFadeModel, showsTimeLights) == 0x136);
static_assert(NN_OFFSETOF(ActorFadeModel, scaleHash) == 0x258);
static_assert(NN_OFFSETOF(ActorFadeModel, link) == 0x260);
static_assert(NN_OFFSETOF(ActorFadeModel, inheritedParts) == 0x2a8);
static_assert(NN_OFFSETOF(ActorFadeModel, eyeOuter) == 0x2b0);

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
struct ActorLinkedLight;
struct ActorPhysicsBodies;
struct ActorReplacedTexture;
struct ActorWetness;

/// The actor's components (actor +0x270); each null when the actor has none
struct ActorFadeModelHolder {
    const ActorController* pController;      // +0x000
    ActorModelSource* pModelSource;          // +0x008
    ActorCalcBody* pBody;                    // +0x010
    u8 reserved018[0x68 - 0x18];
    ActorModelSwitch* pSwitch;               // +0x068
    ActorModelSwitchTarget* pSwitchTarget;   // +0x070: what a switch's actor sets
    u8 reserved078[0x90 - 0x78];
    const ActorLinkedLight* pLinkedLight;    // +0x090
    u8 reserved098[0xb0 - 0x98];
    ActorModelUnitA* pUnitA;                 // +0x0b0
    ActorModelUnitB* pUnitB;                 // +0x0b8
    u8 reserved0c0[0x108 - 0xc0];
    ActorModelFade* pFade;                   // +0x108
    u8 reserved110[0x198 - 0x110];
    const ActorPhysicsBodies* pPhysicsBodies;   // +0x198
    u8 reserved1a0[0x1d0 - 0x1a0];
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
    u8 reserved370[0x398 - 0x370];
    const ActorReplacedTexture* pReplacedTexture;   // +0x398
    u8 reserved3a0[8];
    ActorEventLink* pEventLink;              // +0x3a8
    ActorOpaqueComponent* pComponent3b0;     // +0x3b0: the models take their light at the models' middle
    u8 reserved3b8[0x3d0 - 0x3b8];
    ActorProcWatch* pProcWatch;              // +0x3d0
    u8 reserved3d8[0x420 - 0x3d8];
    ActorOpaqueComponent* pComponent420;     // +0x420: f_802320b0's
    u8 reserved428[0x458 - 0x428];
    ActorPartFlags* pPartFlags;              // +0x458
    const ActorWetness* pWetness;            // +0x460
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
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pLinkedLight) == 0x90);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pPhysicsBodies) == 0x198);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pReplacedTexture) == 0x398);
static_assert(NN_OFFSETOF(ActorFadeModelHolder, pWetness) == 0x460);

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
    /// the request of the frame for game::RequestActorA (true: one, its kind in *pKind)
    GUEST_VIRTUAL(0x118) bool GetRequestA(s32* pKind);
    /// the same for game::RequestActorB
    GUEST_VIRTUAL(0x120) bool GetRequestB(s32* pKind);
    /// the same for game::RequestActorD (game::RequestActorB while it sleeps)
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
    u8 reserved034[0x260 - 0x34];
    const char* pName;                        // +0x260
    u8 reserved268[8];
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
    u32 request;                              // +0x4ac: bits 0..1 the request function (game::RequestActorA..c), 2..5 its kind;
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

extern const ActorFadeGameState* const s_pActorFadeGameState;

/// The fade's parameters, or null (their count taken and given back as the game does)
const ActiveCameraAlphaParam* GetActorModelFadeParam(const ActorModelFade& fade);

/// The fade's step of the frame: the target mode moves the fade toward the parameter's target, the visibility mode
/// toward the blocks' coverage (and writes the blocks' transforms every eighth frame while it fades), the delegated
/// mode only writes the blocks (actor_model_fade_update_delegated); then the model's alpha
GUEST_REPLACE() void UpdateActorModelFade(ActorModelFade& fade, const f32& frameRate);

}  // namespace game
