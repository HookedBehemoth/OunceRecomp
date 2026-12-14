#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_ModelOptions.h"
#include "gsys/gsys_ModelUnit.h"

/// The game's model component: what it does to its actor's models when it starts (UpdateModelComponent) and in every
// DEVIATION(model-component-own-fields)
/// frame (the wind part). The objects hold the fields read here, not the engine's layouts.
namespace gsys {

struct ModelUnit;
struct WaterVolumeObject;

// ---- The controller parameters of a model's resource ----------------------------------------------------------------

/// A typed list of values with a hash index of their names
template <typename T>
struct ControllerValues {
    struct Slot {
        u32 key = 0;     // murmur3 of the name; 0: empty
        s32 index = 0;   // into pValues
    };
    s32 count = 0;
    const T* pValues = nullptr;
    const Slot* pSlots = nullptr;
    u32 slotCount = 0;

    /// The value of a name; null when there is none
    const T* Find(u32 key) const {
        if (pSlots == nullptr || slotCount == 0) return nullptr;
        const u32 first = key % slotCount;
        for (u32 i = 0; i < slotCount; ++i) {
            const Slot& slot = pSlots[(first + i) % slotCount];
            if (slot.key == 0) return nullptr;
            if (slot.key != key) continue;
            return slot.index >= 0 && slot.index < count && pValues ? &pValues[slot.index] : nullptr;
        }
        return nullptr;
    }
    T Get(u32 key, T fallback) const {
        const T* pValue = Find(key);
        return pValue ? *pValue : fallback;
    }
};

struct ModelControllerParams {
    ControllerValues<const char*> strings;   // +0x10, +0x60
    ControllerValues<s32> ints;              // +0xa8, +0xd8
    ControllerValues<f32> floats;            // +0x120, +0x150
    ControllerValues<u8> bools;              // +0x198, +0x1c8
};

/// The controller parameters' names, hashed
namespace ControllerKey {
constexpr u32 LightTimeTableParamKey = 0xe345550c;   // GameModelController_LightTimeTableParamKey
constexpr u32 MaterialSwitch = 0xfffb1039;           // (the name is unknown)
constexpr u32 GeneralInstanceParam[4] = {0x41135ccd, 0x54d26c4f, 0xda0c3444, 0x61ce2a57};
constexpr u32 WaterFogType = 0x97ec0313;             // WaterFogType
constexpr u32 CausticsRatio = 0x3f97d6c6;            // CausticsRatio
constexpr u32 IsMainVolume = 0x342d0969;             // IsMainVolume
constexpr u32 IsFollowMainVolumeHeight = 0x14fe5870; // IsFollowMainVolumeHeight
constexpr u32 LodMaxLevelDistScale = 0x383b8778;     // GameModelController_LodMaxLevelDistScale
constexpr u32 LodStartDistCoef = 0xbddffe56;         // GameModelController_LodStartDistCoef
}  // namespace ControllerKey

// ---- The actor's models ---------------------------------------------------------------------------------------------

/// A node hung on a unit of a model
struct ModelListNode {
    u32 lightTimeKey = 0;              // +0xb8: the hash of the model's light time table key
    ModelListNode* pNext = nullptr;    // (the engine's list is circular; null ends it here)
};

/// One unit of a model, in the three views of the one object
struct ModelListUnit {
    SetupUnit* pSetup = nullptr;
    ModelUnit* pModel = nullptr;
    PassUnit* pPass = nullptr;
    ModelUnit* pPrepare = nullptr;
    ModelListNode* pNodes = nullptr;   // the entry's list at +0x20
};

struct ModelList {
    s32 count = 0;                           // +0x20
    const ModelListUnit* pUnits = nullptr;   // +0x28
    s32 pointUnitCount = 0;                  // +0x30
    const ModelListUnit* pPointUnits = nullptr;   // +0x38: the units its point is computed from
    const f32* pPoint = nullptr;             // +0x70: the model's point, once computed
    f32 scale[3] = {};                       // +0x228
};

struct ChildModelList {
    s32 count = 0;                         // +0x20
    ModelList* const* ppLists = nullptr;   // +0x28
};

/// A node of the environment block's parameters
struct EnvBlockParam : agl::utl::InheritedParameterObj<EnvBlockParam> {
    u8 reserved28[0x50] = {};   // +0x28
    s32 lodMode = 0;            // +0x78: the LOD offset's mode
    u8 reserved7c[0x10] = {};   // +0x7c
    u8 materialReset = 0;       // +0x8c: bit 0
    u8 noMaterialReset = 0;     // +0x8d: bit 0: overrides materialReset
    u8 reserved8e[6] = {};      // +0x8e
    u8 ownLodMode = 0;          // +0x94
    u8 ownNoMaterialReset = 0;  // +0x95
    u8 ownMaterialReset = 0;    // +0x96
};
static_assert(NN_OFFSETOF(EnvBlockParam, lodMode) == 0x78);
static_assert(NN_OFFSETOF(EnvBlockParam, ownLodMode) == 0x94);
/// EnvBlockParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<nullptr,
                                 agl::utl::Inherit<&EnvBlockParam::lodMode, &EnvBlockParam::ownLodMode>,
                                 agl::utl::Inherit<&EnvBlockParam::noMaterialReset, &EnvBlockParam::ownNoMaterialReset>,
                                 agl::utl::Inherit<&EnvBlockParam::materialReset, &EnvBlockParam::ownMaterialReset>>
InheritedValues(const EnvBlockParam*) { return {}; }

/// The actor's environment block
struct ModelEnvBlock {
    static constexpr s32 NoRecord = -1;
    const EnvBlockParam* pParam = nullptr;   // [[+0x20]+0x150]
    s32 record = NoRecord;                   // +0x28
    s32 table = 0;                           // +0x2c: 0 or the second table
};

/// A record of the environment's table
struct ModelEnvRecord {
    static constexpr s32 Kind13 = 13;
    s32 kind = 0;       // +0x7e8: 13: ModelInfoFlag::EnvRecord13
    s32 localShadowLight = 0;   // +0x824: into ModelInfo::localShadowLight
};

struct ModelEnvTable {
    u32 count = 0;                              // +0xa88
    ModelEnvRecord* const* ppRecords = nullptr; // +0xa90
};

struct ActorModel {
    bool hasResource = false;                          // +0x00
    const ModelControllerParams* pController = nullptr;   // [+0x00]+0x10 (or the engine's default object)
    ModelList* pList = nullptr;                        // +0x08: its model list
    const ChildModelList* pChildren = nullptr;         // +0x1d0
    const ModelEnvBlock* pEnv = nullptr;               // +0x2d0
    u64 probePointFromModel = 0;                       // +0x3b0

    ModelList* GetList() const { return pList; }
};

struct ModelActorResource {
    const ActorInfoSwitches* pRow = nullptr;   // [+0x58]: its actor info record's switches
    u64 unk88 = 0;                            // +0x88
};

struct ModelActor {
    ActorModel* pModel = nullptr;   // +0x270
    f32 translation[3] = {};        // +0x31c
    f32 rows[3][3] = {};            // +0x328
    f32 boxMin[3] = {};             // +0x3b8
    f32 boxMax[3] = {};             // +0x3c4
    const ModelActorResource* pResource = nullptr;   // +0x3d8

    /// The middle of the actor's box, in the world
    void CalcBoxCenter(f32 out[3]) const;
};

namespace ModelComponentFlag {
constexpr u32 LightTimeTable = 1u << 8;
constexpr u32 EnvRatio = 1u << 16;         // envRatio was set from the model: 0 (with EnvRatioZero) or 1 (EnvRatioOne)
constexpr u32 EnvRatioZero = 1u << 17;
constexpr u32 EnvRatioOne = 1u << 18;
constexpr u32 WaterVolume0 = 1u << 19;
constexpr u32 WaterVolume1 = 1u << 20;
constexpr u32 EnvRecord = 1u << 23;
constexpr u32 MaterialSetBit2 = 1u << 24;   // a unit's material set has passFlagsAny bit 2
}  // namespace ModelComponentFlag

struct ModelComponent {
    static constexpr s32 NoProbeSlot = -1;
    static constexpr u32 EnvChanged = 1u << 16;   // flags120
    static constexpr u32 EnvRatioChanged = 0x22100u;   // flags120
    ModelActor* pActor = nullptr;       // +0x18
    f32 envRatio = 0.0f;                // +0xa0
    s32 envRecord = 0;                  // +0xa4
    u8 envRecordSet = 0;                // +0xe8
    s32 probeSlot = NoProbeSlot;        // +0xf0
    u32 flags120 = 0;                   // +0x120
    u32 flags = 0;                      // +0x128: ModelComponentFlag
};

/// The render scene as the component uses it
struct ModelComponentEnv {
    const ModelManager* pManager = nullptr;       // +0x1e0
    const u8* pSetup = nullptr;                   // +0x1e0: the same object, as FinishModelInstanceSetup takes it
    const nn::g3d::ShapeMemberTable* pShapeMembers = nullptr;   // the shape blocks' members
    const ModelEnvTable* pTables[2] = {};         // +0x1e8: +0xba8, +0xcc0
    ProbePointManager* pProbePoints = nullptr;    // +0x1e8: +0xc80
    const char* pSwitchParam = nullptr;           // the name of the material parameter of MaterialSwitch
    agl::utl::ParameterTypeId envParamType;       // EnvBlockParam's
    WaterVolumeObject* pWaterVolumes = nullptr;   // +0x1e8: +0xc60
};

/// A scene as IsProbePointFromModel reads it
struct ProbePointScene {
    s32 unk254 = 0;   // +0x254: 1: the points are the models'
};

struct ProbePointSceneList {
    s32 count = 0;                              // +0xeb0
    ProbePointScene* const* ppScenes = nullptr; // +0xeb8
    u32 current = 0;                            // +0xf18
};

// ---- gsys_ModelComponent.cpp ----

/// The model's light time table key, and the flags its infos ask for
void ApplyLightTimeTable(ModelComponent& component, const u32* pKeyHash, ModelList& list);
bool IsEnvBlockMaterialReset(const ModelEnvBlock& env, const agl::utl::ParameterTypeId& type);
bool IsProbePointFromModel();

// ---- gsys_ModelList.cpp ----

/// The spheres of the units the model's point is computed from, when they are out of date
void PrepareModelPoint(ModelList& list);

// ---- gsys_WaterVolumeRegister.cpp ----

/// A volume for the actor; mode bit 0: the second kind
void RegisterWaterVolumeModel(WaterVolumeObject& volumes, ModelActor& actor, s32 mode);

// Calls that are not ported
/// Null without one
const ProbePointSceneList* GetProbePointSceneList();

// ---- gsys_ModelList.cpp ----

/// The record into the unit: its materials no longer ask for the casts it has in the passes (f_8050fb60, f_831e6570)
void ApplyEnvRecord(const ModelEnvRecord& record, PassUnit& unit, const u8* pSetup);
void ApplyEnvRecord(const ModelEnvRecord& record, ModelList& list, const u8* pSetup);
/// A variant flag of every material of the set (f_80946670)
void SetModelVariantFlagAll(PassMaterialSet& set, u32 flag, u32 value, s32 view);
/// The switch parameter, 1 or 0, of every material (f_831f0050)
void SetModelListSwitch(ModelList& list, const char* pName, u8 value);
/// A row into the unit's shape blocks (shape_user_param_write)
void WriteShapeUserParam(const ModelListUnit& unit, s32 index, const u32 (&words)[4], const nn::g3d::ShapeMemberTable& table);
/// The sphere around the units' spheres: each in turn, starting from the first (f_807e5bb0)
void CalcModelPoint(const ModelList& list, f32 out[4]);
/// The rows of the shape blocks of every model unit: the scale and its largest component (f_80511d50); row 5
/// (f_8050ee60); the box and row 4 (f_800a8e20)
void WriteModelListScale(ModelList& list, const nn::g3d::ShapeMemberTable& table);
void WriteModelListParams(ModelList& list, const f32 (&value)[3], f32 w, const nn::g3d::ShapeMemberTable& table);
void WriteModelListBounds(ModelList& list, const f32 (&box)[6], const f32 (&row4)[3], const nn::g3d::ShapeMemberTable& table);

/// model_probe_point_update
void UpdateModelComponent(ModelComponent& component, const ModelComponentEnv& env);

// ---- The wind -------------------------------------------------------------------------------------------------------

/// The component's parameters (game::component::ChemicalParam)
struct ChemicalParam : agl::utl::InheritedParameterObj<ChemicalParam> {
    u8 reserved28[0x3c] = {};          // +0x28
    f32 globalWindAffectRatio = 1.0f;  // +0x64
    u8 reserved68 = 0;                 // +0x68
    u8 ownGlobalWindAffectRatio = 0;   // +0x69
};
static_assert(NN_OFFSETOF(ChemicalParam, globalWindAffectRatio) == 0x64);
static_assert(NN_OFFSETOF(ChemicalParam, ownGlobalWindAffectRatio) == 0x69);
/// ChemicalParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<nullptr,
                                 agl::utl::Inherit<&ChemicalParam::globalWindAffectRatio,
                                                   &ChemicalParam::ownGlobalWindAffectRatio>>
InheritedValues(const ChemicalParam*) { return {}; }

/// A wind vector; x is NaN without one
struct WindVector {
    f32 x, y, z;
    static WindVector None();
    bool IsNone() const;
    f32 CalcLength() const;
    /// Takes in one more wind: the first as it is, each next one half and half
    void Add(const WindVector& wind);
};

/// One wind the component is in
struct WindElement {
    WindVector winds[2];   // +0x98, +0x190
    s8 current = 0;        // +0x261
    const WindVector& GetWind() const { return winds[static_cast<u8>(current) < 2 ? current : 0]; }
};

struct ModelWindInput {
    ModelList* pList = nullptr;
    const ChemicalParam* pParam = nullptr;
    agl::utl::ParameterTypeId paramType;
    f32 ratioScale = 1.0f;      // (another object's, when its flag is set)
    bool noWind = false;        // (another object's flag)
    const char* pRatioParam = nullptr;      // "p_world_wind_affect_ratio"
    const char* pStrengthParam = nullptr;   // the second parameter's name
};

/// The values the materials have; NaN before the first
struct ModelWindState {
    f32 ratio;      // +0x15c
    f32 strength;   // +0x160
};

/// model_component_calc's wind part: the models' materials get the ratio and the wind's strength when they changed
void UpdateModelWind(const ModelWindInput& input, const WindVector& wind, ModelWindState& state);

}  // namespace gsys
