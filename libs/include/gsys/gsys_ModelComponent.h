#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_ModelOptions.h"
#include "gsys/gsys_ModelUnit.h"

/// The game's model component: what it does to its actor's models when it starts (UpdateModelComponent) and in every
/// frame (the wind part). The objects hold the fields read here, not the engine's layouts.
namespace gsys {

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
    ControllerValues<f32> floats;            // +0x120, +0x150
    ControllerValues<u8> bools;              // +0x198, +0x1c8
};

/// The controller parameters' names, hashed
namespace ControllerKey {
constexpr u32 LightTimeTableParamKey = 0xe345550c;   // GameModelController_LightTimeTableParamKey
constexpr u32 MaterialSwitch = 0xfffb1039;           // (the name is unknown)
constexpr u32 GeneralInstanceParam[4] = {0x41135ccd, 0x54d26c4f, 0xda0c3444, 0x61ce2a57};
constexpr u32 LodMaxLevelDistScale = 0x383b8778;     // GameModelController_LodMaxLevelDistScale
constexpr u32 LodStartDistCoef = 0xbddffe56;         // GameModelController_LodStartDistCoef
}  // namespace ControllerKey

// ---- The actor's models ---------------------------------------------------------------------------------------------

/// One unit of a model, in the two views of the one object
struct ModelListUnit {
    SetupUnit* pSetup = nullptr;
    ModelUnit* pModel = nullptr;
};

struct ModelList {
    s32 count = 0;                           // +0x20
    const ModelListUnit* pUnits = nullptr;   // +0x28
    const f32* pPoint = nullptr;             // +0x70: the model's point, once computed
};

struct ChildModelList {
    s32 count = 0;                         // +0x20
    ModelList* const* ppLists = nullptr;   // +0x28
};

/// A node of the environment block's parameters
struct EnvBlockParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x50] = {};   // +0x28
    s32 lodMode = 0;            // +0x78: the LOD offset's mode
    u8 reserved7c[0x18] = {};   // +0x7c
    u8 ownLodMode = 0;          // +0x94
};
static_assert(NN_OFFSETOF(EnvBlockParam, lodMode) == 0x78);
static_assert(NN_OFFSETOF(EnvBlockParam, ownLodMode) == 0x94);

/// The actor's environment block
struct ModelEnvBlock {
    static constexpr s32 NoRecord = -1;
    const EnvBlockParam* pParam = nullptr;   // [[+0x20]+0x150]
    s32 record = NoRecord;                   // +0x28
    s32 table = 0;                           // +0x2c: 0 or the second table
};

struct ModelEnvRecord;   // (not ported)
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

struct ModelActor {
    ActorModel* pModel = nullptr;   // +0x270
    f32 translation[3] = {};        // +0x31c
    f32 rows[3][3] = {};            // +0x328
    f32 boxMin[3] = {};             // +0x3b8
    f32 boxMax[3] = {};             // +0x3c4

    /// The middle of the actor's box, in the world
    void CalcBoxCenter(f32 out[3]) const;
};

namespace ModelComponentFlag {
constexpr u32 WaterVolume0 = 1u << 19;
constexpr u32 WaterVolume1 = 1u << 20;
constexpr u32 EnvRecord = 1u << 23;
constexpr u32 MaterialSetBit2 = 1u << 24;   // a unit's material set has passFlagsAny bit 2
}  // namespace ModelComponentFlag

struct ModelComponent {
    static constexpr s32 NoProbeSlot = -1;
    static constexpr u32 EnvChanged = 1u << 16;   // flags120
    ModelActor* pActor = nullptr;       // +0x18
    s32 envRecord = 0;                  // +0xa4
    u8 envRecordSet = 0;                // +0xe8
    s32 probeSlot = NoProbeSlot;        // +0xf0
    u32 flags120 = 0;                   // +0x120
    u32 flags = 0;                      // +0x128: ModelComponentFlag
};

/// The render scene as the component uses it
struct ModelComponentEnv {
    const ModelManager* pManager = nullptr;       // +0x1e0
    const ModelEnvTable* pTables[2] = {};         // +0x1e8: +0xba8, +0xcc0
    ProbePointManager* pProbePoints = nullptr;    // +0x1e8: +0xc80
    const char* pSwitchParam = nullptr;           // the name of the material parameter of MaterialSwitch
    agl::utl::ParameterTypeId envParamType;       // EnvBlockParam's
};

// Calls that are not ported
void ApplyLightTimeTable(ModelComponent& component, const u32* pKeyHash, ModelList& list);
void RegisterWaterVolumeModel(ModelActor& actor, s32 mode);
void ApplyEnvRecord(ModelEnvRecord& record, SetupUnit& unit);
void ApplyEnvRecord(ModelEnvRecord& record, ModelList& list);
bool IsEnvBlockMaterialReset(const ModelEnvBlock& env);
void ResetModelMaterials(PassMaterialSet& set, s32 unk1, s32 unk2, s32 view);
void SetModelListSwitch(const ModelManager& manager, ModelList& list, u8 value);
void WriteShapeUserParam(SetupUnit& unit, s32 index, const u32 (&words)[4]);
bool IsProbePointFromModel();
void PrepareModelPoint(ModelList& list);
void CalcModelPoint(ModelList& list, f32 out[4]);
void FinishModelList(const ModelManager& manager, ModelList& list);
void UpdateModelListPose(const ModelManager& manager, ModelList& list, const f32 (&zero)[3], f32 unk);
void UpdateModelListBounds(const ModelManager& manager, ModelList& list, const f32 (&box)[6], const f32 (&zero)[3]);

/// model_probe_point_update
void UpdateModelComponent(ModelComponent& component, const ModelComponentEnv& env);

// ---- The wind -------------------------------------------------------------------------------------------------------

/// The component's parameters (game::component::ChemicalParam)
struct ChemicalParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x3c] = {};          // +0x28
    f32 globalWindAffectRatio = 1.0f;  // +0x64
    u8 reserved68 = 0;                 // +0x68
    u8 ownGlobalWindAffectRatio = 0;   // +0x69
};
static_assert(NN_OFFSETOF(ChemicalParam, globalWindAffectRatio) == 0x64);
static_assert(NN_OFFSETOF(ChemicalParam, ownGlobalWindAffectRatio) == 0x69);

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
