#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_EnvObject.h"
#include "gsys/gsys_PointerRing.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_PtrArray.h"
#include "nn/util/util_EnumFlags.h"

// The placed actors as the scene's parts see them, and the environment objects (lights, effects) hung on their models

namespace gsys {

struct ActorInfoRecord;   // gsys_ModelUnit.h
struct ModelInstance;     // gsys_ModelViews.h
struct ModelUnit;
struct ResourceSlot;
struct SceneActor;

/// What an actor is drawn with
struct SceneActorModel {
    const SceneActor* pActor = nullptr;         // +0x00
    const ModelInstance* pInstance = nullptr;   // +0x08
};

/// An environment object's own part of an attachment: made from a rule's object (an engine class)
struct ActorAttachmentPart {
    /// The fade's step: bit 0 of isShown is its wanted state (f_8077be90, f_8077c000; not ported)
    void SetShown(u32 isShown);
    void UpdateObject(f32 step);

    u8 reserved00[0x66] = {};
    u8 shown = 0;             // +0x66: 0 or 0xff
    u8 flags = 0;             // +0x67: bit 0
    u8 reserved68[0x40] = {};
    void* pObject = nullptr;  // +0xa8
};
static_assert(NN_OFFSETOF(ActorAttachmentPart, shown) == 0x66);
static_assert(NN_OFFSETOF(ActorAttachmentPart, pObject) == 0xa8);

/// The environment objects of an actor
struct ActorAttachment {
    virtual ~ActorAttachment() = default;
    virtual void OnTaken(s32 unk) {}
    virtual void OnFreed() {}

    u8 reserved08[8] = {};
    nn::os::MutexType mutex;                          // +0x10
    sead::OffsetList<ActorAttachmentPart> parts{};    // +0x30
    SceneActor* pActor = nullptr;                     // +0x48
    const ActorInfoRecord* pInfo = nullptr;           // +0x50: the actor's
    u32 frame = 0;                                    // +0x58: when the actor was last seen
    u8 isPlain = 0;                                   // +0x5c: the actor's SceneActor::State_PlainMask is State_Plain

    /// The parts' fades (f_8077bd60). A positive step shows or hides them by isPlain.
    void Update(f32 step);
};
static_assert(NN_OFFSETOF(ActorAttachment, parts) == 0x30);
static_assert(NN_OFFSETOF(ActorAttachment, frame) == 0x58);
static_assert(NN_OFFSETOF(ActorAttachment, isPlain) == 0x5c);

/// An actor (0x100 bytes)
struct SceneActor {
    static constexpr u32 State_Listed = 1u << 4;
    static constexpr u32 State_Plain = 0x3000;
    static constexpr u32 State_PlainMask = 0x803681;
    static constexpr u32 State_Placed = 0x800;
    static constexpr u32 State_PlacedMask = 0x800f83;
    static constexpr u32 State_Unk14 = 1u << 14;
    static constexpr u32 Flag_Unk19 = 1u << 19;
    static constexpr u32 Flag_Unk21 = 1u << 21;        // its model's info has its second set flags changed
    static constexpr s32 ModelCount = 2;

    /// What an actor without environment objects has in place of an attachment
    static ActorAttachment* NoAttachment() { return reinterpret_cast<ActorAttachment*>(~u64{0}); }

    ActorAttachment* pAttachment = nullptr;      // +0x00: null: not looked at yet
    u8 reserved08[0xc] = {};
    u32 flags = 0;                               // +0x14: Flag_* (changed by several threads)
    nn::util::Float3 position{};                 // +0x18
    u8 reserved24[0x34] = {};
    const ActorInfoRecord* pInfo = nullptr;      // +0x58
    u8 reserved60[8] = {};
    const ResourceSlot* pSlot = nullptr;         // +0x68: its model's resource
    const SceneActorModel* pModels[ModelCount] = {};   // +0x70: by the frame
    u8 reserved80[8] = {};
    u64 id = 0;                                  // +0x88
    u8 reserved90[8] = {};
    u32 state = 0;                               // +0x98: State_* (changed by several threads)
    u8 reserved9c[0x14] = {};
    agl::utl::BymlIter params;                   // +0xb0
    u8 reservedC0[0x40] = {};

    bool HasAttachment() const { return pAttachment != nullptr && pAttachment != NoAttachment(); }
};
static_assert(sizeof(SceneActor) == 0x100);
static_assert(NN_OFFSETOF(SceneActor, flags) == 0x14);
static_assert(NN_OFFSETOF(SceneActor, position) == 0x18);
static_assert(NN_OFFSETOF(SceneActor, pInfo) == 0x58);
static_assert(NN_OFFSETOF(SceneActor, pModels) == 0x70);
static_assert(NN_OFFSETOF(SceneActor, id) == 0x88);
static_assert(NN_OFFSETOF(SceneActor, state) == 0x98);
static_assert(NN_OFFSETOF(SceneActor, params) == 0xb0);

// ---- The rules which actors get an environment object ----------------------------------------------------------------

extern const agl::utl::ParameterTypeId ActorAttachmentParamTypeId;

struct ActorAttachmentParam : agl::utl::InheritedParameterObj<ActorAttachmentParam> {
    /// What of the actor the rule's key is compared with
    enum Target : s32 {
        Target_All = 0,
        Target_ModelName = 1,
        Target_ActorFile = 2,
        Target_ActorId = 3,
    };

    u8 reserved28[0x20] = {};
    const char* pBoneName = nullptr;   // +0x48: "": the rule is off
    u8 reserved50[8] = {};
    u64 actorId = 0;                   // +0x58
    u8 reserved60[0x1c] = {};
    s32 target = Target_All;           // +0x7c
    u8 reserved80[4] = {};
    u8 isLast = 0;                     // +0x84: bit 0: no rule after it is looked at for the bone
    u8 isWholeName = 0;                // +0x85: 1; else the bone's name starts with pBoneName
    u8 reserved86[7] = {};
    u8 ownBoneName = 0;                // +0x8d
    u8 ownIsWholeName = 0;             // +0x8e
    u8 ownIsLast = 0;                  // +0x8f
    u8 ownTarget = 0;                  // +0x90
    u8 reserved91[2] = {};
    u8 ownActorId = 0;                 // +0x93
};
static_assert(NN_OFFSETOF(ActorAttachmentParam, pBoneName) == 0x48);
static_assert(NN_OFFSETOF(ActorAttachmentParam, actorId) == 0x58);
static_assert(NN_OFFSETOF(ActorAttachmentParam, target) == 0x7c);
static_assert(NN_OFFSETOF(ActorAttachmentParam, isLast) == 0x84);
static_assert(NN_OFFSETOF(ActorAttachmentParam, ownBoneName) == 0x8d);
static_assert(NN_OFFSETOF(ActorAttachmentParam, ownActorId) == 0x93);
/// ActorAttachmentParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&ActorAttachmentParamTypeId,
                                 agl::utl::Inherit<&ActorAttachmentParam::pBoneName,
                                                   &ActorAttachmentParam::ownBoneName>,
                                 agl::utl::Inherit<&ActorAttachmentParam::isWholeName,
                                                   &ActorAttachmentParam::ownIsWholeName>,
                                 agl::utl::Inherit<&ActorAttachmentParam::isLast, &ActorAttachmentParam::ownIsLast>,
                                 agl::utl::Inherit<&ActorAttachmentParam::target, &ActorAttachmentParam::ownTarget>,
                                 agl::utl::Inherit<&ActorAttachmentParam::actorId, &ActorAttachmentParam::ownActorId>>
InheritedValues(const ActorAttachmentParam*) { return {}; }

/// The object a rule makes parts from (an engine class)
struct ActorAttachmentSource {
    /// A part for the bone, into the attachment; false: the bone's name ends in "_End" (f_8002c370; not ported)
    bool AddPart(ActorAttachment& attachment, const ModelUnit& model, s32 bone, const char* pBoneName);
};

struct ActorAttachmentRule {
    const ActorAttachmentParam* pParam = nullptr;   // +0x00
    char* pKey = nullptr;                           // +0x08: a string buffer, cut at its end
    s32 keySize = 0;                                // +0x10
    u8 reserved14[0x44] = {};
    ActorAttachmentSource* pSource = nullptr;       // +0x58

    bool IsFor(const SceneActor& actor, const ModelUnit& model) const;
    bool IsForBone(const char* pName) const;
};
static_assert(sizeof(ActorAttachmentRule) == 0x60);
static_assert(NN_OFFSETOF(ActorAttachmentRule, pSource) == 0x58);

// ---- The fades of environment objects --------------------------------------------------------------------------------

/// EnvFadeLight::flags450
enum class EnvFadeLightFlag450 : u8 {
    None = 0,
    Unk1 = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(EnvFadeLightFlag450)

/// A light as the fades write it
struct EnvFadeLight : EnvObject {
    static constexpr s32 Kind_OffAtOne = 4;       // off at intensity 1; kinds 0 and 1 at 0, the others never
    static constexpr s32 Kind_LastOffAtZero = 1;

    u8 reservedFd[0x1b3] = {};
    s32 kind = 0;                                 // +0x2b0
    u8 reserved2b4[0x1c] = {};
    nn::util::Float4 color{};                     // +0x2d0
    u8 reserved2e0[0x18] = {};
    f32 intensity = 0.0f;                         // +0x2f8
    u8 reserved2fc[0x154] = {};
    EnvFadeLightFlag450 flags450 = EnvFadeLightFlag450::None;  // +0x450
};
static_assert(NN_OFFSETOF(EnvFadeLight, kind) == 0x2b0);
static_assert(NN_OFFSETOF(EnvFadeLight, color) == 0x2d0);
static_assert(NN_OFFSETOF(EnvFadeLight, intensity) == 0x2f8);
static_assert(NN_OFFSETOF(EnvFadeLight, flags450) == 0x450);

struct EnvLightFade {
    EnvFadeLight* pLight = nullptr;   // +0x00
    nn::util::Float4 colorEnd{};      // +0x08
    nn::util::Float4 colorStart{};    // +0x18
    f32 intensityEnd = 0.0f;          // +0x28
    f32 intensityStart = 0.0f;        // +0x2c
    f32 time = 0.0f;                  // +0x30
    f32 duration = 0.0f;              // +0x34

    /// The light's values after the step; false: the fade is over
    bool Update(f32 step);
};
static_assert(NN_OFFSETOF(EnvLightFade, duration) == 0x34);

/// The light of a scene kind (an engine class; its virtual +0x20 casts it and +0x30 names its kind)
struct EnvSceneLight {
    static constexpr s32 Kind_Rate = 4;

    s32 GetKind();
    /// Its value +0x274 as the class of Kind_Rate
    f32& GetRate();

    u8 reserved00[0x18] = {};
    nn::util::Float4 color{};   // +0x18: of brightness 1
    f32 unk28 = 0.0f;           // +0x28
    f32 unk2c = 0.0f;           // +0x2c
};
static_assert(NN_OFFSETOF(EnvSceneLight, color) == 0x18);
static_assert(NN_OFFSETOF(EnvSceneLight, unk2c) == 0x2c);

struct EnvSceneLightFade {
    EnvSceneLight* pLight = nullptr;   // +0x00
    nn::util::Float4 colorEnd{};       // +0x08
    nn::util::Float4 colorStart{};     // +0x18
    f32 unk28End = 0.0f;               // +0x28
    f32 unk28Start = 0.0f;             // +0x2c
    f32 unk2cEnd = 0.0f;               // +0x30
    f32 unk2cStart = 0.0f;             // +0x34
    f32 time = 0.0f;                   // +0x38
    f32 duration = 0.0f;               // +0x3c
    f32 rateEnd = 0.0f;                // +0x40
    f32 rateStart = 0.0f;              // +0x44
    u8 hasColor = 0;                   // +0x48: 1
    u8 hasUnk28 = 0;                   // +0x49
    u8 hasUnk2c = 0;                   // +0x4a

    bool Update(f32 step);
};
static_assert(NN_OFFSETOF(EnvSceneLightFade, time) == 0x38);
static_assert(NN_OFFSETOF(EnvSceneLightFade, hasColor) == 0x48);

// ---- The light time tables: a color and a strength by the time of day ------------------------------------------------

extern const agl::utl::ParameterTypeId LightTimeParamTypeId;

struct LightTimeParam : agl::utl::InheritedParameterObj<LightTimeParam> {
    u8 reserved28[0x18] = {};
    nn::util::Float4 color{};   // +0x40
    u8 reserved50[4] = {};
    f32 strength = 0.0f;        // +0x54
    u8 reserved58[7] = {};
    u8 ownColor = 0;            // +0x5f
    u8 ownStrength = 0;         // +0x60
};
static_assert(NN_OFFSETOF(LightTimeParam, color) == 0x40);
static_assert(NN_OFFSETOF(LightTimeParam, strength) == 0x54);
static_assert(NN_OFFSETOF(LightTimeParam, ownColor) == 0x5f);
/// LightTimeParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&LightTimeParamTypeId,
                                 agl::utl::Inherit<&LightTimeParam::color, &LightTimeParam::ownColor>,
                                 agl::utl::Inherit<&LightTimeParam::strength, &LightTimeParam::ownStrength>>
InheritedValues(const LightTimeParam*) { return {}; }

struct LightTimeEntry {
    s32 start = 0;                           // +0x00: in seconds of the day
    s32 length = 0;                          // +0x04
    const LightTimeParam* pParam = nullptr;  // +0x08
    const LightTimeEntry* pNext = nullptr;   // +0x10: what it goes over to
};
static_assert(NN_OFFSETOF(LightTimeEntry, pNext) == 0x10);

struct LightTimeTable {
    sead::PtrArray<const LightTimeEntry> entries{};   // +0x000
    u8 reserved010[0x310] = {};
    nn::util::Float4 color{};                         // +0x320
    f32 strength = 0.0f;                              // +0x330

    /// The values at a time of day, in seconds
    void Update(s32 time);
};
static_assert(NN_OFFSETOF(LightTimeTable, color) == 0x320);
static_assert(NN_OFFSETOF(LightTimeTable, strength) == 0x330);

// ---- The lists of actors ---------------------------------------------------------------------------------------------

/// A list of the frame's actors, in two copies that take turns
struct SceneActorList {
    struct Copy {
        u32 count = 0;                  // +0x00
        u8 pad04[4] = {};
        SceneActor** ppActors = nullptr;   // +0x08
        u8 reserved10[0x10] = {};
    };
    static_assert(sizeof(Copy) == 0x20);

    u8 reserved00[0x30] = {};
    Copy copies[2];                     // +0x30
    u8 reserved70[0x40] = {};
    u8 copyIndex = 0;                   // +0xb0: bit 0

    const Copy& GetCopy() const { return copies[copyIndex & 1]; }
};
static_assert(NN_OFFSETOF(SceneActorList, copyIndex) == 0xb0);

/// What the models' manager knows of the frame
struct SceneModelFrame {
    u8 reserved000[0x528] = {};
    u8 copyIndex = 0;   // +0x528: of SceneActor::pModels
};

/// A resource slot of the manager (its owner is of another class than ResourceOwner)
struct SceneModelSlotOwner {
    u8 reserved000[0x500] = {};
    const u8* pLoaded = nullptr;   // +0x500
};

struct SceneActorBucket {
    u32 capacity = 0;                // +0x00
    u8 pad04[4] = {};
    SceneActor* pActors = nullptr;   // +0x08
    u32 unk10 = 0;                   // +0x10
    s32 count = 0;                   // +0x14
    u8 reserved18[0x40] = {};
};
static_assert(sizeof(SceneActorBucket) == 0x58);
static_assert(NN_OFFSETOF(SceneActorBucket, count) == 0x14);

struct SceneActorBuckets {
    s32 count = 0;                        // +0x0
    u8 pad04[4] = {};
    SceneActorBucket* pBuckets = nullptr; // +0x8
};

/// *[g_84c9e238]
struct SceneModelManager {
    u8 reserved000[8] = {};
    const SceneModelFrame* pFrame = nullptr;   // +0x008
    u8 reserved010[0xa0] = {};
    u32 slotCount = 0;                         // +0x0b0: an index past it uses slot 0
    u8 pad0b4[4] = {};
    const ResourceSlot* pSlots = nullptr;      // +0x0b8
    u8 reserved0c0[8] = {};
    SceneActorBuckets buckets[2];              // +0x0c8
    u8 reserved0e8[0x10] = {};
    sead::OffsetList<SceneActor> made{};       // +0x0f8: the actors made at run time (their node follows them)
    u8 reserved110[0x18] = {};
    nn::os::MutexType madeMutex;               // +0x128

    const SceneActorModel* GetModel(const SceneActor& actor) const;
    /// The ready model of an actor kind, null without one
    const ModelUnit* GetReadyModel(const ActorInfoRecord& info) const;
};
static_assert(NN_OFFSETOF(SceneModelManager, slotCount) == 0xb0);
static_assert(NN_OFFSETOF(SceneModelManager, buckets) == 0xc8);
static_assert(NN_OFFSETOF(SceneModelManager, made) == 0xf8);
static_assert(NN_OFFSETOF(SceneModelManager, madeMutex) == 0x128);

/// ModelUnitGroup::flags241
enum class ModelUnitGroupFlag241 : u8 {
    None = 0,
    HasObjects = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(ModelUnitGroupFlag241)

/// The models' units as the environment objects are hung on them (engine functions; not ported)
struct ModelUnitGroup {
    u8 reserved000[0x241] = {};
    ModelUnitGroupFlag241 flags241 = ModelUnitGroupFlag241::None;  // +0x241
};
static_assert(NN_OFFSETOF(ModelUnitGroup, flags241) == 0x241);
struct ModelUnitRegistry {
    u8 reserved00[0xc0] = {};
    nn::os::MutexType mutex;                       // +0xc0
    sead::OffsetList<ModelUnitGroup> groups{};     // +0xe0
};
static_assert(NN_OFFSETOF(ModelUnitRegistry, groups) == 0xe0);

__attribute__((weak)) extern const SceneActorList* const s_pSceneActors;
__attribute__((weak)) extern const SceneModelManager* const s_pSceneModels;
__attribute__((weak)) extern ModelUnitRegistry* const s_pModelUnitRegistry;
__attribute__((weak)) extern const u32* const s_pSceneFrameCounter;

}  // namespace gsys
