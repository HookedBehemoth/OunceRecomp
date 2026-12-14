#pragma once

#include "agl/agl_DrawContext.h"
#include "agl/agl_Parameter.h"
#include "engine/engine_Boundary.h"
#include "engine/engine_Resource.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace nn::util {
struct ResDic;
struct ResString;
}  // namespace nn::util
namespace sead {
class Heap;
}  // namespace sead
namespace gsys {
struct ModelGroup;
struct ModelUnit;
class RenderPipeline;
struct SetupAllocContext;
}  // namespace gsys

namespace game {

extern const agl::utl::ParameterTypeId ActorModelGroupParamTypeId;

/// The group's parameter object (its class not known; each value inherited from the `$parent` unless its own byte
/// is set): times in seconds and switches
struct ActorModelGroupParam : agl::utl::InheritedParameterObj<ActorModelGroupParam> {
    u8 reserved28[0x50 - 0x28];
    f32 seconds50;        // +0x50
    f32 seconds54;        // +0x54
    u8 reserved58[4];
    f32 seconds5c;        // +0x5c
    u8 reserved60[0x18];
    f32 seconds78;        // +0x78
    u8 reserved7c[0x10];
    u8 switch8c;          // +0x8c
    u8 switch8d;          // +0x8d: 1: the value of actor_model_group_param_value
    u8 switch8e;          // +0x8e
    u8 reserved8f[3];
    u8 switch92;          // +0x92
    u8 reserved93[3];
    u8 switch96;          // +0x96
    u8 reserved97;
    u8 ownSwitch92;       // +0x98
    u8 ownSeconds50;      // +0x99
    u8 ownSwitch96;       // +0x9a
    u8 ownSeconds54;      // +0x9b
    u8 reserved9c[0xd];
    u8 ownSeconds5c;      // +0xa9
    u8 ownSwitch8c;       // +0xaa
    u8 ownSwitch8d;       // +0xab
    u8 reservedac;
    u8 ownSwitch8e;       // +0xad
    u8 ownSeconds78;      // +0xae
};
static_assert(NN_OFFSETOF(ActorModelGroupParam, seconds50) == 0x50);
static_assert(NN_OFFSETOF(ActorModelGroupParam, seconds5c) == 0x5c);
static_assert(NN_OFFSETOF(ActorModelGroupParam, seconds78) == 0x78);
static_assert(NN_OFFSETOF(ActorModelGroupParam, switch8c) == 0x8c);
static_assert(NN_OFFSETOF(ActorModelGroupParam, switch92) == 0x92);
static_assert(NN_OFFSETOF(ActorModelGroupParam, switch96) == 0x96);
static_assert(NN_OFFSETOF(ActorModelGroupParam, ownSwitch92) == 0x98);
static_assert(NN_OFFSETOF(ActorModelGroupParam, ownSeconds5c) == 0xa9);
static_assert(NN_OFFSETOF(ActorModelGroupParam, ownSeconds78) == 0xae);
/// ActorModelGroupParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&ActorModelGroupParamTypeId,
                                 agl::utl::Inherit<&ActorModelGroupParam::switch92, &ActorModelGroupParam::ownSwitch92>,
                                 agl::utl::Inherit<&ActorModelGroupParam::seconds50,
                                                   &ActorModelGroupParam::ownSeconds50>,
                                 agl::utl::Inherit<&ActorModelGroupParam::switch96, &ActorModelGroupParam::ownSwitch96>,
                                 agl::utl::Inherit<&ActorModelGroupParam::seconds54,
                                                   &ActorModelGroupParam::ownSeconds54>,
                                 agl::utl::Inherit<&ActorModelGroupParam::seconds5c,
                                                   &ActorModelGroupParam::ownSeconds5c>,
                                 agl::utl::Inherit<&ActorModelGroupParam::switch8c, &ActorModelGroupParam::ownSwitch8c>,
                                 agl::utl::Inherit<&ActorModelGroupParam::switch8d, &ActorModelGroupParam::ownSwitch8d>,
                                 agl::utl::Inherit<&ActorModelGroupParam::switch8e, &ActorModelGroupParam::ownSwitch8e>,
                                 agl::utl::Inherit<&ActorModelGroupParam::seconds78,
                                                   &ActorModelGroupParam::ownSeconds78>>
InheritedValues(const ActorModelGroupParam*) { return {}; }

/// A counted resource of the engine's (as GameBancParamResource): its parameter object at +0x150
template <typename T>
struct CountedParamResource {
    u8 reserved000[0x150];
    const T* pParam;                 // +0x150
    u8 reserved158[0x164 - 0x158];
    u32 refCount;                    // +0x164
};

/// The model file's models (its +0x28) and their dictionary (+0x30)
struct ActorModelFileModel {
    u8 reserved00[0x6c];
    u16 unk6c;                       // +0x6c: nonzero: the group takes its bit
    u8 reserved6e[0x78 - 0x6e];
};
static_assert(sizeof(ActorModelFileModel) == 0x78);

struct ActorModelFile {
    u8 reserved00[0x20];
    const nn::util::ResString* pName;     // +0x20
    const ActorModelFileModel* pModels;   // +0x28
    const nn::util::ResDic* pModelDic;    // +0x30
    u8 reserved38[0xdc - 0x38];
    u16 modelCount;                  // +0xdc
};
static_assert(NN_OFFSETOF(ActorModelFile, pModels) == 0x28);
static_assert(NN_OFFSETOF(ActorModelFile, modelCount) == 0xdc);

struct ActorModelResource {
    u8 reserved00[0x10];
    const ActorModelFile* pFile;     // +0x10
};

/// The model resource's class, as its cast gives it
struct ActorModelResourceObj {
    u8 reserved00[0x28];
    ActorModelResource* pModel;      // +0x28
};

/// What a name query of the model's parameters answers (actor_model_group_param_name)
struct ActorModelNameResult {
    const char* pName;
};

/// A bone record's flags (+0x00)
enum class ActorModelBoneRecordFlag : u32 {
    Ready = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(ActorModelBoneRecordFlag)

/// A bone's record of the group (0x80 bytes; the engine's)
struct ActorModelBoneRecord {
    ActorModelBoneRecordFlag flags;  // +0x00
    u8 reserved04[8];
    f32 time0c;                      // +0x0c
    f32 time10;                      // +0x10
    s32 value14;                     // +0x14
    s32 bone;                        // +0x18
    u8 reserved1c[0xc];
    u32 unk28;                       // +0x28
    u8 unk2c;                        // +0x2c
    u8 pad2d;
    u16 unk2e;                       // +0x2e
    u32 unk30;                       // +0x30
    u8 unk34;                        // +0x34
    u8 pad35;
    u16 unk36;                       // +0x36
    u32 unk38;                       // +0x38
    u8 pad3c[4];
    u64 unk40;                       // +0x40
    gsys::ModelGroup* pGroup;        // +0x48
    s32 unk50;                       // +0x50
    u8 pad54[4];
    u64 unk58;                       // +0x58
    const void* pVtable60;           // +0x60: an engine object's table
    u64 unk68;                       // +0x68
    u64 unk70;                       // +0x70
    u32 unk78;                       // +0x78
    u8 pad7c[4];
};
static_assert(NN_OFFSETOF(ActorModelBoneRecord, bone) == 0x18);
static_assert(NN_OFFSETOF(ActorModelBoneRecord, pGroup) == 0x48);
static_assert(NN_OFFSETOF(ActorModelBoneRecord, pVtable60) == 0x60);
static_assert(sizeof(ActorModelBoneRecord) == 0x80);

/// The model group owner's flags (+0x08): the parameter's switches
enum class ActorModelGroupFlag : u32 {
    Switch8c = 1u << 0,
    Switch8d = 1u << 1,
    Switch96 = 1u << 2,
    Switch92 = 1u << 7,
    Switch8eCleared = (1u << 6) | (1u << 8) | (1u << 10),   // cleared, then switch8e's value at bit 8
};
NN_UTIL_ENUM_FLAGS(ActorModelGroupFlag)

/// An actor's model group with its bones' uniform block (f_83b2e270's object; its class not known)
struct ActorModelGroupOwner {
    enum class Mode : s32 { BlockAndRecords = 0, None = 1, Block = 2 };

    u8 reserved00[8];
    ActorModelGroupFlag flags;                    // +0x08
    u8 reserved0c[4];
    u16 unk10;                                    // +0x10
    u8 reserved12[2];
    u8 unk14;                                     // +0x14
    u8 reserved15[3];
    Mode mode;                                    // +0x18
    u8 reserved1c[4];
    sead::Heap* pHeap;                            // +0x20
    gsys::ModelGroup* pGroup;                     // +0x28
    engine::res::Handle handle;                   // +0x30
    f32 frames58;                                 // +0x58
    f32 frames5c;                                 // +0x5c
    u8 reserved60[4];
    f32 frames64;                                 // +0x64
    f32 frames68;                                 // +0x68
    s32 value6c;                                  // +0x6c
    f32 frames70;                                 // +0x70
    u8 reserved74[0x14];
    agl::UniformBlock block;                      // +0x88
    u32 recordCount;                              // +0x110
    u8 reserved114[4];
    ActorModelBoneRecord* pRecords;               // +0x118
};
static_assert(NN_OFFSETOF(ActorModelGroupOwner, mode) == 0x18);
static_assert(NN_OFFSETOF(ActorModelGroupOwner, handle) == 0x30);
static_assert(NN_OFFSETOF(ActorModelGroupOwner, frames58) == 0x58);
static_assert(NN_OFFSETOF(ActorModelGroupOwner, frames70) == 0x70);
static_assert(NN_OFFSETOF(ActorModelGroupOwner, block) == 0x88);
static_assert(NN_OFFSETOF(ActorModelGroupOwner, pRecords) == 0x118);

struct ActorModelGpuHeapHolder {
    u8 reserved00[0x38];
    sead::Heap* pGpuHeap;                         // +0x38
};
__attribute__((weak)) extern const ActorModelGpuHeapHolder* const s_pActorModelGpuHeapHolder;
__attribute__((weak)) extern const void* const pActorModelBoneRecordVtable[];

using ActorModelGroupParamResource = CountedParamResource<ActorModelGroupParam>;
using ActorModelNameResource = CountedParamResource<void>;

/// The owner's model group made of its model resource (one model's bit from the file's dictionary by the name the
/// parameters give), the parameter's times and switches, then by the mode its bones' block (each bone's word 1, 1,
/// 1, 1, flushed) and the bones' records (actor_model_group_init); false: an unknown mode, or a group of one bone
GUEST_REPLACE(actor_model_group_init) bool InitActorModelGroup(ActorModelGroupOwner& owner,
                                                               ActorModelNameResource* const& pNameResource,
                                                               ActorModelGroupParamResource* const& pParamResource,
                                                               gsys::RenderPipeline* pPipeline, s32 mode,
                                                               ActorModelGroupParamResource* const& pRecordResource);

// The game's functions it calls
GUEST_CALL(actor_model_group_param_name) const ActorModelNameResult* GetActorModelGroupName(const void* pParam);
GUEST_CALL(actor_model_group_param_value) const s32* GetActorModelGroupValue(const ActorModelGroupParam* pParam);
GUEST_CALL(model_group_setup) void SetUpModelGroup(gsys::ModelGroup* pGroup, ActorModelResource* pModel,
                                                   const void* pName, const gsys::SetupAllocContext* pContext);
GUEST_CALL(model_unit_bind_block) void BindModelUnitBlock(gsys::ModelUnit* pUnit, s32 kind, agl::UniformBlock* pBlock,
                                                          s32 unk);
/// (the record, a handle of the resource it may take, the heap)
GUEST_CALL(actor_model_bone_record_bind) void BindActorModelBoneRecord(ActorModelBoneRecord* pRecord,
                                                                       ActorModelGroupParamResource** ppResource,
                                                                       sead::Heap* pHeap);

}  // namespace game
