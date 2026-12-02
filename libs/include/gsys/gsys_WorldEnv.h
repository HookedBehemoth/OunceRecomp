// The world's environment: what the weather and the time give the scene, written into it every frame.
#pragma once

#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvPalette.h"
#include "gsys/gsys_EnvBlendType.h"
#include "gsys/gsys_EnvValues.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_NamedCamera.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Random.h"

namespace gsys {

struct SceneShadingAnalyzer;

/// The scene's object at +0xca8, with the values the world sets
struct WorldCa8 : EnvCa8 {
    u8 reserved1e9[0x1f] = {};
    f32 unk208 = 0.0f;                  // +0x208: 1: not active
    u8 reserved20c[0x3c] = {};
    f32 unk248 = 0.0f;                  // +0x248
};
static_assert(NN_OFFSETOF(WorldCa8, unk208) == 0x208);
static_assert(NN_OFFSETOF(WorldCa8, unk248) == 0x248);

extern const agl::utl::ParameterTypeId VolumeFogNoiseParamTypeId;
extern const agl::utl::ParameterTypeId WorldParamTypeId;

/// The parameter object game__world__VolumeFogNoiseParam
struct VolumeFogNoiseParam : agl::utl::ParameterObjHeader {
    u8 reserved028[0x10] = {};
    f32 noise1Cutoff = 0.0f;                 // +0x38
    nn::util::Float3 noise1Scale{};          // +0x3c
    f32 noise1Strength = 0.0f;               // +0x48
    nn::util::Float3 noise1Velocity{};       // +0x4c
    f32 noise2Cutoff = 0.0f;                 // +0x58
    nn::util::Float3 noise2Scale{};          // +0x5c
    f32 noise2Strength = 0.0f;               // +0x68
    nn::util::Float3 noise2Velocity{};       // +0x6c
    f32 windScale = 0.0f;                    // +0x78
    u8 ownWindScale = 0;                     // +0x7c
    u8 ownNoise1Scale = 0;                   // +0x7d
    u8 ownNoise1Velocity = 0;                // +0x7e
    u8 ownNoise1Strength = 0;                // +0x7f
    u8 ownNoise1Cutoff = 0;                  // +0x80
    u8 ownNoise2Scale = 0;                   // +0x81
    u8 ownNoise2Velocity = 0;                // +0x82
    u8 ownNoise2Strength = 0;                // +0x83
    u8 ownNoise2Cutoff = 0;                  // +0x84
};
static_assert(NN_OFFSETOF(VolumeFogNoiseParam, noise2Velocity) == 0x6c);
static_assert(NN_OFFSETOF(VolumeFogNoiseParam, ownWindScale) == 0x7c);

/// The parameter object of a world (game__world__WorldParam)
struct WorldParam : agl::utl::ParameterObjHeader {
    u8 reserved028[0x70] = {};
    const VolumeFogNoiseParam* pVolumeFogNoise = nullptr;   // +0x98
    u8 reserved0a0[0x30] = {};
    f32 unkD0 = 0.0f;                              // +0xd0
    u8 reserved0d4[0x28] = {};
    f32 unkFc = 0.0f;                              // +0xfc
    f32 unk100 = 0.0f;                             // +0x100
    u8 reserved104[4] = {};
    f32 staticDepthShadowClampMax = 0.0f;          // +0x108
    f32 staticDepthShadowClampMin = 0.0f;          // +0x10c
    f32 unk110 = 0.0f;                             // +0x110
    u8 reserved114[0x24] = {};
    f32 volumeFogConstantZPow = 0.0f;              // +0x138
    f32 volumeFogEndDistance = 0.0f;               // +0x13c
    nn::util::Float3 volumeFogResScale1{};         // +0x140: rendering mode 1's
    nn::util::Float3 volumeFogResScale{};          // +0x14c
    f32 volumeFogStartDistance = 0.0f;             // +0x158
    u8 reserved15c[0x14] = {};
    u8 volumeFogEnableConstantZPow = 0;            // +0x170
    u8 volumeFogEnableNoise = 0;                   // +0x171
    u8 reserved172[0x26] = {};
    u8 ownVolumeFogStartDistance = 0;              // +0x198
    u8 ownVolumeFogEndDistance = 0;                // +0x199
    u8 ownVolumeFogEnableNoise = 0;                // +0x19a
    u8 ownVolumeFogNoise = 0;                      // +0x19b
    u8 ownUnk110 = 0;                              // +0x19c
    u8 ownStaticDepthShadowClampMin = 0;           // +0x19d
    u8 ownStaticDepthShadowClampMax = 0;           // +0x19e
    u8 ownUnkD0 = 0;                               // +0x19f
    u8 ownUnkFc = 0;                               // +0x1a0
    u8 ownUnk100 = 0;                              // +0x1a1
    u8 ownVolumeFogResScale1 = 0;                  // +0x1a2
    u8 ownVolumeFogResScale = 0;                   // +0x1a3
    u8 ownVolumeFogEnableConstantZPow = 0;         // +0x1a4
    u8 ownVolumeFogConstantZPow = 0;               // +0x1a5
};
static_assert(NN_OFFSETOF(WorldParam, pVolumeFogNoise) == 0x98);
static_assert(NN_OFFSETOF(WorldParam, unkFc) == 0xfc);
static_assert(NN_OFFSETOF(WorldParam, volumeFogConstantZPow) == 0x138);
static_assert(NN_OFFSETOF(WorldParam, volumeFogStartDistance) == 0x158);
static_assert(NN_OFFSETOF(WorldParam, volumeFogEnableConstantZPow) == 0x170);
static_assert(NN_OFFSETOF(WorldParam, ownVolumeFogStartDistance) == 0x198);
static_assert(NN_OFFSETOF(WorldParam, ownVolumeFogConstantZPow) == 0x1a5);

/// The model scene's post effect at +0x1a48
struct EnvPost1a48 {
    static constexpr s32 LayerCount = 4;
    struct Layer {
        nn::util::Float4 color{};               // (0x28 bytes)
        u8 reserved10[0x18] = {};
    };

    u8 reserved000[0x48] = {};
    f32 unk48 = 0.0f;                           // +0x48
    u8 reserved04c[0x3c] = {};
    f32 unk88 = 0.0f;                           // +0x88
    u8 reserved08c[0x1c] = {};
    nn::util::Float4 unkA8{};                   // +0xa8
    u8 reserved0b8[0x2c0] = {};
    Layer layers[LayerCount];                   // +0x378
    u8 reserved418[0x148] = {};
    f32 unk560 = 0.0f;                          // +0x560
    u8 reserved564[0x3c] = {};
    f32 unk5a0 = 0.0f;                          // +0x5a0
};
static_assert(NN_OFFSETOF(EnvPost1a48, unkA8) == 0xa8);
static_assert(NN_OFFSETOF(EnvPost1a48, layers) == 0x378);
static_assert(NN_OFFSETOF(EnvPost1a48, unk560) == 0x560);
static_assert(NN_OFFSETOF(EnvPost1a48, unk5a0) == 0x5a0);

/// The shared state with the colors the world sets
struct WorldGsys : RmGsys {
    struct CloudWind {
        u8 isSet = 0;
        u8 pad1[3] = {};
        f32 x = 0.0f;
        f32 y = 0.0f;
    };

    nn::util::Float4 colors[4] = {};            // +0xeea4
    u8 reservedEee4[0x3ec] = {};
    CloudWind cloudWinds[2];                    // +0xf2d0: by frame
};
static_assert(NN_OFFSETOF(WorldGsys, colors) == 0xeea4);
static_assert(NN_OFFSETOF(WorldGsys, cloudWinds) == 0xf2d0);

/// A thing drawn in the sky, far from the camera
struct SkyObject {
    struct Node {
        static constexpr u32 Flag_Changed = 1u << 0;
        u8 reserved000[0x270] = {};
        u32 flags = 0;                          // +0x270
    };
    struct Transform {
        u8 reserved000[0x118] = {};
        nn::util::Float3 position{};            // +0x118
    };
    struct Model {
        static constexpr u32 Flag_Changed = 1u << 0;
        u8 reserved000[0xbd0] = {};
        u32 flags = 0;                          // +0xbd0
    };

    u8 reserved000[0x40] = {};
    Node* pNode = nullptr;                      // +0x40
    u8 reserved048[0x18] = {};
    u8 isVisible = 0;                           // +0x60
    u8 reserved061[0xb7] = {};
    Transform* pTransform = nullptr;            // +0x118
    u8 reserved120[0x518] = {};
    Model* pModel = nullptr;                    // +0x638
    u8 reserved640[0xac] = {};
    nn::util::Float3 color{};                   // +0x6ec
    f32 colorScale = 0.0f;                      // +0x6f8

    void SetVisible(bool visible);
};
static_assert(NN_OFFSETOF(SkyObject, pTransform) == 0x118);
static_assert(NN_OFFSETOF(SkyObject, pModel) == 0x638);
static_assert(NN_OFFSETOF(SkyObject, color) == 0x6ec);

/// Objects by id: a list of the ids in use and a table from ids to objects
struct SkyObjectRegistry {
    static constexpr u32 IdCountMax = 0x80;
    struct Entry {
        u16 index = 0;
        u16 isUsed = 0;
    };
    struct Table {
        u8 reserved00[0x18] = {};
        u32 entryCount = 0;                     // +0x18
        u8 pad1c[4] = {};
        const Entry* pEntries = nullptr;        // +0x20
        u8 reserved28[8] = {};
        void* const* ppObjects = nullptr;       // +0x30
    };

    u8 reserved000[0x340] = {};
    const Table* pTable = nullptr;              // +0x340
    s32 idCount = 0;                            // +0x348
    u8 reserved34c[8] = {};
    s32 ids[IdCountMax] = {};                   // +0x354

    /// The object with the id; when the id is not listed, the first listed id's
    void* Find(s16 id) const;
};
static_assert(NN_OFFSETOF(SkyObjectRegistry, idCount) == 0x348);
static_assert(NN_OFFSETOF(SkyObjectRegistry, ids) == 0x354);

/// The object as a SkyObject, null when it is not one (the engine's virtual cast)
SkyObject* CastToSkyObject(void* pObject);

/// A part of the day, in seconds
struct DayWindow {
    static constexpr s32 SecondsPerDay = 86400;

    s32 begin = 0;    // a time of day
    s32 length = 0;

    static DayWindow Between(s32 begin, s32 end);
    /// The time of day of a time that may be before or after today
    static s32 Wrap(s32 seconds);
    static s32 GetSecondsBetween(s32 begin, s32 end);
    /// How much of it is over at a time (0: none, 1: all)
    f32 GetProgress(s32 seconds) const;
    bool Contains(s32 seconds) const { return GetSecondsBetween(begin, Wrap(seconds)) < length; }
};

/// The scene's stars (+0xc38)
struct EnvStars {
    u8 reserved000[0x2b0] = {};
    f32 brightness = 0.0f;                      // +0x2b0: the stars' own times the world's
    u8 reserved2b4[0x44c] = {};
    u8 isOn = 0;                                // +0x700
    u8 reserved701[0xdf] = {};
    f32 appliedBrightness = 0.0f;               // +0x7e0: what the world wrote last
    f32 ownBrightness = 0.0f;                   // +0x7e4
};
static_assert(NN_OFFSETOF(EnvStars, isOn) == 0x700);
static_assert(NN_OFFSETOF(EnvStars, ownBrightness) == 0x7e4);

struct EnvWhiteBalance {
    u8 reserved00[0xc0] = {};
    f32 temperature = 0.0f;                     // +0xc0
    f32 tint = 0.0f;                            // +0xc4
};
static_assert(NN_OFFSETOF(EnvWhiteBalance, temperature) == 0xc0);

/// The settings of one projected shadow
struct CloudShadowSettings {
    nn::util::Float4 color{};                   // +0x00
    nn::util::Float2 unk10{};                   // +0x10
    nn::util::Float2 unk18{};                   // +0x18
    f32 unk20 = 0.0f;                           // +0x20
    f32 unk24 = 0.0f;                           // +0x24
    f32 unk28 = 0.0f;                           // +0x28
    s32 unk2c = 0;                              // +0x2c
    s32 unk30 = 0;                              // +0x30
    u8 isOn = 0;                                // +0x34
    u8 unk35 = 0;                               // +0x35
    u8 unk36 = 0;                               // +0x36
    u8 pad37 = 0;
};
static_assert(sizeof(CloudShadowSettings) == 0x38);

/// The projected shadows of every view (+0xb38). The masks tell the slots that were set.
struct CloudShadowSet {
    static constexpr u32 SlotCount = 5;

    struct Motion {
        u32 unk00[7] = {};                      // +0x00 (copied as it is)
        u8 reserved1c[4] = {};
        f32 unk20 = 0.0f;                       // +0x20
    };
    struct Extra {
        u32 unk00[9] = {};                      // (copied as it is)
    };
    struct View {
        Motion motions[SlotCount];              // +0x000
        u32 motionMask = 0;                     // +0x0b4
        u8 reserved0b8[4] = {};
        CloudShadowSettings settings[SlotCount];  // +0x0bc
        u32 settingsMask = 0;                   // +0x1d4
        u8 reserved1d8[4] = {};
        Extra extras[SlotCount];                // +0x1dc
        u32 extraMask = 0;                      // +0x290
        u8 reserved294[0x4c] = {};
    };

    u8 reserved00[8] = {};
    s32 viewCount = 0;                          // +0x08
    u8 pad0c[4] = {};
    View* pViews = nullptr;                     // +0x10

    /// Sets a shadow's settings for a view, -1: all (not ported)
    void SetSettings(const CloudShadowSettings& settings, u32 slot, s32 viewIndex);
};
static_assert(NN_OFFSETOF(CloudShadowSet::View, motionMask) == 0xb4);
static_assert(NN_OFFSETOF(CloudShadowSet::View, settings) == 0xbc);
static_assert(NN_OFFSETOF(CloudShadowSet::View, settingsMask) == 0x1d4);
static_assert(NN_OFFSETOF(CloudShadowSet::View, extras) == 0x1dc);
static_assert(NN_OFFSETOF(CloudShadowSet::View, extraMask) == 0x290);
static_assert(sizeof(CloudShadowSet::View) == 0x2e0);

/// Where a model's parts are, for the engine's functions below
struct ModelPartHandle {
    s8 pool = -1;
    s16 index = -1;
    u32 generation = 0;
};
static_assert(sizeof(ModelPartHandle) == 8);

/// A reference to an actor
struct WorldActorRef {
    void* pActor = nullptr;
    u8 isHeld = 0;
    u8 pad9[7] = {};
};

// The engine's (not ported): an actor of a link, its release, its model (null: none), the parts of a model by a key,
// and putting a transform into a part.
WorldActorRef AcquireWorldActor(void* pLink);
void ReleaseWorldActor(WorldActorRef& actor);
void* GetActorModel(void* pActor);
void FindModelParts(void* pModel, const void* pKey, ModelPartHandle parts[2], s32 kind);
void SetModelPartTransform(const ModelPartHandle parts[2], const void* pTransform);

/// The weather manager's part that is used here
struct WorldManager {
    u8 reserved000[0x4e8] = {};
    sead::Random random;                // +0x4e8
    u8 reserved4f8[0x80] = {};
    void* pActorLink = nullptr;         // +0x578
};
static_assert(NN_OFFSETOF(WorldManager, random) == 0x4e8);

/// The engine globals the world's environment is written to
struct WorldEnvGlobals {
    EnvPlayer* pPlayer = nullptr;
    const RmRoot* pRoot = nullptr;
    WorldManager* pManager = nullptr;
    f32* pRainRate = nullptr;
    WorldGsys* pGsys = nullptr;
    const CameraManager* pCameraManager = nullptr;
    s16 skyObjectId = 0;
};

/// The model scene's object at +0x19c0, with the values the world sets
struct World19c0 {
    u8 reserved000[0x3a0] = {};
    nn::util::Float2 unk3a0{};          // +0x3a0
    u8 reserved3a8[0x78] = {};
    nn::util::Float2 unk420{};          // +0x420
};
static_assert(NN_OFFSETOF(World19c0, unk420) == 0x420);

/// Values the game sets for a frame, in place of the world's (NaN: none)
struct WorldEnvOverride {
    static constexpr u8 Flag_FullDepthShadow = 1u << 2;   // nothing is taken off the depth shadow words

    u8 flags = 0;                       // +0x0
    u8 reserved0001[0x10d7] = {};
    f32 sky698 = 0.0f;                  // +0x10d8
    f32 sky6b8 = 0.0f;                  // +0x10dc
    u8 reserved10e0[0x40] = {};
    f32 depthShadowScale = 0.0f;        // +0x1120
    f32 depthShadowOff = 0.0f;          // +0x1124
    u8 reserved1128[4] = {};
    f32 sceneDb4 = 0.0f;                // +0x112c
};
static_assert(NN_OFFSETOF(WorldEnvOverride, sky6b8) == 0x10dc);

struct WorldEnv : EnvWorldParams {
    enum class LightMode : u32 {
        Override = 0,   // the override settings decide
        Off = 1,
        On = 2,
    };
    static constexpr u32 Flag_NoFog = 1u << 0;
    static constexpr u32 Flag_NoDepthShadow = 1u << 3;
    static constexpr u32 Flag_NoVolumeFog = 1u << 4;
    static constexpr u32 Flag_OwnDiffuseAmbient = 1u << 6;

    u8 reserved6b8[4] = {};
    f32 exposureScale = 0.0f;                  // +0x6bc
    f32 baseExposureScale = 0.0f;              // +0x6c0
    u8 reserved6c4[0x18] = {};
    nn::util::Float3 mainLightDirection{};     // +0x6dc
    u8 reserved6e8[0xc] = {};
    nn::util::Float4 mainLightColor{};         // +0x6f4
    f32 mainLightIntensity = 0.0f;             // +0x704
    f32 unk708 = 0.0f;                         // +0x708
    u8 reserved70c[0xc] = {};
    CharaLightUpdater charaLights[3];          // +0x718
    u8 unk850 = 0;                             // +0x850
    u8 reserved851[0xf] = {};
    s32 skyMode = 0;                           // +0x860: 1 and 3: there are stars
    s32 timeOfDay = 0;                         // +0x864: in seconds
    u8 reserved868[0x20] = {};
    nn::util::Float3 skyObjectOrigin{};        // +0x888: x NaN: the sky object is hidden
    u8 reserved894[0x10] = {};
    f32 sunHeightAngle = 0.0f;                 // +0x8a4
    u8 reserved8a8[0x138] = {};
    f32 unk9e0[8] = {};                        // +0x9e0
    u8 reservedA00[8] = {};
    f32 unkA08[20] = {};                       // +0xa08
    u8 reservedA58[0x10] = {};
    u8 movesModelPart = 0;                     // +0xa68
    u8 reservedA69[3] = {};
    u8 modelPartTransform[0x34] = {};          // +0xa6c
    u8 modelPartKey[0x30] = {};                // +0xaa0
    nn::util::Float4 lightningColor{};         // +0xad0
    u8 reservedAe0[0xc] = {};
    f32 shadowFade = 0.0f;                     // +0xaec: takes the shadows away
    f32 unkAf0 = 0.0f;                         // +0xaf0
    f32 lightning = 0.0f;                      // +0xaf4: the main light's flash
    f32 skyFogOverride = 0.0f;                 // +0xaf8: to fixed sky fog values
    nn::util::Float3 skyObjectTarget{};        // +0xafc
    u8 reservedB08[0x24] = {};
    nn::util::Float3 sunDirection{};           // +0xb2c: to the sun
    u8 reservedB38[0xc] = {};
    nn::util::Float3 savedA18Unk138{};         // +0xb44: while Flag_A18Replaced is set
    nn::util::Float3 savedA18Unk160{};         // +0xb50
    f32 skyB5c = 0.0f;                         // +0xb5c
    u8 reservedB60[0x10] = {};
    f32 unkB70 = 0.0f;                         // +0xb70
    f32 depthShadowScale = 0.0f;               // +0xb74
    f32 unkB78 = 0.0f;                         // +0xb78
    nn::util::Float3 unkB7c{};                 // +0xb7c
    u8 reservedB88[0x14] = {};
    u32 cloudShadowMotion[7] = {};             // +0xb9c
    u8 reservedBb8[0x24] = {};
    CloudShadowSettings cloudShadowSettings;   // +0xbdc
    u8 reservedC14[0x40] = {};
    CloudShadowSet::Extra cloudShadowExtra;    // +0xc54
    u32 cloudShadowSlot = 0;                   // +0xc78
    u8 hasCloudShadowSettings = 0;             // +0xc7c
    u8 reservedC7d[3] = {};
    f32 skyFogLimit = 0.0f;                    // +0xc80: to the limits below
    u8 reservedC84[4] = {};
    f32 skyFogMaxDensity = 0.0f;               // +0xc88
    u8 reservedC8c[4] = {};
    f32 skyFogMinStart = 0.0f;                 // +0xc90
    f32 skyFogMinEnd = 0.0f;                   // +0xc94
    f32 appliedDa4 = 0.0f;                     // +0xc98
    f32 appliedDiffuseAmbient = 0.0f;          // +0xc9c: NaN: none yet
    f32 appliedSpecularAmbient = 0.0f;         // +0xca0
    u8 reservedCa4[8] = {};
    f32 appliedRainExposure = 0.0f;            // +0xcac
    f32 appliedRainUnused = 0.0f;              // +0xcb0: always 0
    f32 appliedBlendWeight = 0.0f;             // +0xcb4
    f32 appliedCloudRatio = 0.0f;              // +0xcb8
    f32 applied5c4 = 0.0f;                     // +0xcbc
    f32 appliedDepthShadowOff = 0.0f;          // +0xcc0
    f32 appliedDepthShadowScale = 0.0f;        // +0xcc4
    f32 appliedUnkB78 = 0.0f;                  // +0xcc8
    f32 appliedDb4 = 0.0f;                     // +0xccc
    s32 skyObjectTime = 0;                     // +0xcd0: in seconds
    s32 skyObjectTimeOffset = 0;               // +0xcd4
    u8 reservedCd8[0x20] = {};
    u32 flagsCf8 = 0;                          // +0xcf8
    u8 reservedCfc[4] = {};
    LightMode characterLightMode{};            // +0xd00
    u8 reservedD04[0x30] = {};
    f32 ownDiffuseAmbient = 0.0f;              // +0xd34

    /// Everything below, under the mutex, when the world is active (scene_env_wm_apply)
    void Apply(const WorldEnvGlobals& globals, const WorldEnvOverride& override);

    void ApplyExposure(const WorldEnvGlobals& globals);
    void ApplyLights(const WorldEnvGlobals& globals);
    void ApplySkyFog(const WorldEnvGlobals& globals);
    void ApplyVolumeFog(const WorldEnvGlobals& globals);
    void ApplyPost(const WorldEnvGlobals& globals);
    void ApplySkyObject(const WorldEnvGlobals& globals);
    void ApplyShadows(const WorldEnvGlobals& globals, const WorldEnvOverride& override);
    void ApplyViews(const WorldEnvGlobals& globals, const WorldEnvOverride& override);
    void ApplyStars(const WorldEnvGlobals& globals);
    void ApplyCloudShadows(const WorldEnvGlobals& globals);
    void ApplyWeather(const WorldEnvGlobals& globals);
    void ApplySky(const WorldEnvGlobals& globals, const WorldEnvOverride& override);

private:
    template <typename V>
    const V& GetParam(V WorldParam::*pValue, u8 WorldParam::*pOwn) const {
        return agl::utl::GetInheritedValue(pParamResource->pParam, pValue, pOwn, WorldParamTypeId);
    }
    bool HasOverrides() const;
    void ApplyMainLight(EnvLightState& light, WorldManager& manager);
    void ApplyCharaLights(const EnvPlayer& player);
    void ApplyCharaLightFlags(RmScene& scene, const RmRoot& root);
    void ApplyLightColor(RmScene& scene);
    void ApplyAmbient(RmScene& scene);
    void ApplyHemisphere(RmScene& scene);
    void ApplySkyColors(RmSkyGround& sky);
    void ApplySkyDistanceFog(RmSkyGround& sky, const EnvSkyFog* pFog);
    void PlaceSkyObject(SkyObject& object, const NamedCamera& camera) const;
    f32 CalcSkyObjectIntensity(const RmScene* pScene);
    void ApplyShadowFade(const RmRoot& root);
    void ApplyDepthShadow(RmScene& scene, const WorldEnvOverride& override);
    void ApplyLocalShadow(RmScene& scene, LocalShadowManager& shadow);
    void ApplyLocalShadowOverrides(LocalShadowManager& shadow) const;
    void ApplyA18(RmScene& scene);
    f32 CalcStarBrightness() const;
    void SetCloudShadowOverrides(CloudShadowSet& shadows) const;
    void ApplyViewWords(RmScene& scene, const RmModelScene& mainScene) const;
    void ApplyRain(RmScene& scene);
    void ApplyModelPart(WorldManager& manager) const;
    void ApplyCloudRatio(RmScene& scene);
    void ApplyOverrideWords(RmScene& scene) const;
    void SetVolumeFogNoise(VolumeFogRecord& record) const;
    void SetVolumeFogSets(VolumeFogRecord& record);
    void ApplyBlendedLight(RmScene& scene, EnvLight& light);
};
static_assert(NN_OFFSETOF(WorldEnv, exposureScale) == 0x6bc);
static_assert(NN_OFFSETOF(WorldEnv, mainLightDirection) == 0x6dc);
static_assert(NN_OFFSETOF(WorldEnv, mainLightIntensity) == 0x704);
static_assert(NN_OFFSETOF(WorldEnv, charaLights) == 0x718);
static_assert(NN_OFFSETOF(WorldEnv, lightningColor) == 0xad0);
static_assert(NN_OFFSETOF(WorldEnv, skyFogLimit) == 0xc80);
static_assert(NN_OFFSETOF(WorldEnv, appliedDiffuseAmbient) == 0xc9c);
static_assert(NN_OFFSETOF(WorldEnv, flagsCf8) == 0xcf8);
static_assert(NN_OFFSETOF(WorldEnv, ownDiffuseAmbient) == 0xd34);

/// Puts the exposure into the scene and its parameters (exposure_env_set, not ported)
void SetSceneExposure(RmScene& scene, f32 ev, f32 scale, f32 baseScale, bool isForced);
/// Set the material parameters p_dynamic_diffuse_ambient_intensity and its specular one (not ported)
void SetDiffuseAmbientIntensity(RmScene& scene, f32 intensity);
void SetSpecularAmbientIntensity(RmScene& scene, f32 intensity);
/// Puts 1 - off and 1 - scale into the material parameters p_dynamic_depth_shadow_off and _scale (not ported)
void SetDepthShadowWords(RmScene& scene, f32 off, f32 scale);
/// The override settings' integer value (not ported)
s32 GetEnvInt(const EnvValues448& values, s32 index);
/// The override settings' vector of two (not ported)
nn::util::Float2 GetEnvVector2(const EnvValues448& values, s32 index);
/// The scene's unkEd4 from a color temperature (nothing is done when these are the last ones)
void SetSceneLightTemperature(RmScene& scene, f32 kelvin, f32 tint, f32 scale);

}  // namespace gsys
