// The world's environment: what the weather and the time give the scene, written into it every frame.
#pragma once

#include "gsys/gsys_DofSettings.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvPalette.h"
#include "gsys/gsys_EnvPaletteName.h"
#include "gsys/gsys_EnvBlendType.h"
#include "gsys/gsys_EnvValues.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_NamedCamera.h"
#include "gsys/gsys_WhiteBalance.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Random.h"

namespace gsys {

struct SceneShadingAnalyzer;

/// The scene's object at +0xca8, with the values the world sets
struct WorldCa8 : EnvCa8 {
    u8 reserved1e9[0x1f] = {};
    f32 highlightsContrast = 0.0f;   // +0x208: 1: not active
    u8 reserved20c[0x3c] = {};
    f32 highlightsThreshold = 0.0f;   // +0x248
};
static_assert(NN_OFFSETOF(WorldCa8, highlightsContrast) == 0x208);
static_assert(NN_OFFSETOF(WorldCa8, highlightsThreshold) == 0x248);

extern const agl::utl::ParameterTypeId VolumeFogNoiseParamTypeId;
extern const agl::utl::ParameterTypeId WorldParamTypeId;

/// The parameter object game__world__VolumeFogNoiseParam
struct VolumeFogNoiseParam : agl::utl::InheritedParameterObj<VolumeFogNoiseParam> {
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
/// VolumeFogNoiseParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&VolumeFogNoiseParamTypeId,
                                 agl::utl::Inherit<&VolumeFogNoiseParam::windScale, &VolumeFogNoiseParam::ownWindScale>,
                                 agl::utl::Inherit<&VolumeFogNoiseParam::noise1Scale,
                                                   &VolumeFogNoiseParam::ownNoise1Scale>,
                                 agl::utl::Inherit<&VolumeFogNoiseParam::noise1Velocity,
                                                   &VolumeFogNoiseParam::ownNoise1Velocity>,
                                 agl::utl::Inherit<&VolumeFogNoiseParam::noise1Strength,
                                                   &VolumeFogNoiseParam::ownNoise1Strength>,
                                 agl::utl::Inherit<&VolumeFogNoiseParam::noise1Cutoff,
                                                   &VolumeFogNoiseParam::ownNoise1Cutoff>,
                                 agl::utl::Inherit<&VolumeFogNoiseParam::noise2Scale,
                                                   &VolumeFogNoiseParam::ownNoise2Scale>,
                                 agl::utl::Inherit<&VolumeFogNoiseParam::noise2Velocity,
                                                   &VolumeFogNoiseParam::ownNoise2Velocity>,
                                 agl::utl::Inherit<&VolumeFogNoiseParam::noise2Strength,
                                                   &VolumeFogNoiseParam::ownNoise2Strength>,
                                 agl::utl::Inherit<&VolumeFogNoiseParam::noise2Cutoff,
                                                   &VolumeFogNoiseParam::ownNoise2Cutoff>>
InheritedValues(const VolumeFogNoiseParam*) { return {}; }

/// The parameter object of a world (game__world__WorldParam); the names are its field visitor's
/// (volume_fog_world_param_visit)
struct WorldParam : agl::utl::InheritedParameterObj<WorldParam> {
    u8 reserved028[0x70] = {};
    const VolumeFogNoiseParam* pVolumeFogNoise = nullptr;   // +0x98
    u8 reserved0a0[0x30] = {};
    f32 altitudeOffset = 0.0f;                     // +0xd0
    u8 reserved0d4[0x28] = {};
    f32 postfxViewDirYOffset = 0.0f;               // +0xfc
    f32 postfxZenithAngleScale = 0.0f;             // +0x100
    u8 reserved104[4] = {};
    f32 staticDepthShadowClampMax = 0.0f;          // +0x108
    f32 staticDepthShadowClampMin = 0.0f;          // +0x10c
    f32 staticDepthShadowGaussianNum = 0.0f;       // +0x110
    u8 reserved114[0x10] = {};
    s32 sunriseHour = 0;                           // +0x124
    s32 sunriseMinute = 0;                         // +0x128
    s32 sunsetHour = 0;                            // +0x12c
    s32 sunsetMinute = 0;                          // +0x130
    u8 reserved134[4] = {};
    f32 volumeFogConstantZPow = 0.0f;              // +0x138
    f32 volumeFogEndDistance = 0.0f;               // +0x13c
    nn::util::Float3 volumeFogResScaleConsole{};   // +0x140: rendering mode 1's
    nn::util::Float3 volumeFogResScaleHandheld{};  // +0x14c
    f32 volumeFogStartDistance = 0.0f;             // +0x158
    u8 reserved15c[0x10] = {};
    u8 hasCloudShadow = 0;                         // +0x16c
    u8 reserved16d[3] = {};
    u8 volumeFogEnableConstantZPow = 0;            // +0x170
    u8 volumeFogEnableNoise = 0;                   // +0x171
    u8 reserved172[0x1d] = {};
    u8 ownSunriseHour = 0;                         // +0x18f
    u8 ownSunriseMinute = 0;                       // +0x190
    u8 ownSunsetHour = 0;                          // +0x191
    u8 ownSunsetMinute = 0;                        // +0x192
    u8 reserved193[4] = {};
    u8 ownHasCloudShadow = 0;                      // +0x197
    u8 ownVolumeFogStartDistance = 0;              // +0x198
    u8 ownVolumeFogEndDistance = 0;                // +0x199
    u8 ownVolumeFogEnableNoise = 0;                // +0x19a
    u8 ownVolumeFogNoise = 0;                      // +0x19b
    u8 ownStaticDepthShadowGaussianNum = 0;        // +0x19c
    u8 ownStaticDepthShadowClampMin = 0;           // +0x19d
    u8 ownStaticDepthShadowClampMax = 0;           // +0x19e
    u8 ownAltitudeOffset = 0;                      // +0x19f
    u8 ownPostfxViewDirYOffset = 0;                // +0x1a0
    u8 ownPostfxZenithAngleScale = 0;              // +0x1a1
    u8 ownVolumeFogResScaleConsole = 0;            // +0x1a2
    u8 ownVolumeFogResScaleHandheld = 0;           // +0x1a3
    u8 ownVolumeFogEnableConstantZPow = 0;         // +0x1a4
    u8 ownVolumeFogConstantZPow = 0;               // +0x1a5
};
static_assert(NN_OFFSETOF(WorldParam, pVolumeFogNoise) == 0x98);
static_assert(NN_OFFSETOF(WorldParam, postfxViewDirYOffset) == 0xfc);
static_assert(NN_OFFSETOF(WorldParam, volumeFogConstantZPow) == 0x138);
static_assert(NN_OFFSETOF(WorldParam, volumeFogStartDistance) == 0x158);
static_assert(NN_OFFSETOF(WorldParam, volumeFogEnableConstantZPow) == 0x170);
static_assert(NN_OFFSETOF(WorldParam, ownVolumeFogStartDistance) == 0x198);
static_assert(NN_OFFSETOF(WorldParam, ownVolumeFogConstantZPow) == 0x1a5);
/// WorldParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&WorldParamTypeId,
                                 agl::utl::Inherit<&WorldParam::sunriseHour, &WorldParam::ownSunriseHour>,
                                 agl::utl::Inherit<&WorldParam::sunriseMinute, &WorldParam::ownSunriseMinute>,
                                 agl::utl::Inherit<&WorldParam::sunsetHour, &WorldParam::ownSunsetHour>,
                                 agl::utl::Inherit<&WorldParam::sunsetMinute, &WorldParam::ownSunsetMinute>,
                                 agl::utl::Inherit<&WorldParam::hasCloudShadow, &WorldParam::ownHasCloudShadow>,
                                 agl::utl::Inherit<&WorldParam::volumeFogStartDistance,
                                                   &WorldParam::ownVolumeFogStartDistance>,
                                 agl::utl::Inherit<&WorldParam::volumeFogEndDistance,
                                                   &WorldParam::ownVolumeFogEndDistance>,
                                 agl::utl::Inherit<&WorldParam::volumeFogEnableNoise,
                                                   &WorldParam::ownVolumeFogEnableNoise>,
                                 agl::utl::Inherit<&WorldParam::pVolumeFogNoise, &WorldParam::ownVolumeFogNoise>,
                                 agl::utl::Inherit<&WorldParam::staticDepthShadowGaussianNum,
                                                   &WorldParam::ownStaticDepthShadowGaussianNum>,
                                 agl::utl::Inherit<&WorldParam::staticDepthShadowClampMin,
                                                   &WorldParam::ownStaticDepthShadowClampMin>,
                                 agl::utl::Inherit<&WorldParam::staticDepthShadowClampMax,
                                                   &WorldParam::ownStaticDepthShadowClampMax>,
                                 agl::utl::Inherit<&WorldParam::altitudeOffset, &WorldParam::ownAltitudeOffset>,
                                 agl::utl::Inherit<&WorldParam::postfxViewDirYOffset,
                                                   &WorldParam::ownPostfxViewDirYOffset>,
                                 agl::utl::Inherit<&WorldParam::postfxZenithAngleScale,
                                                   &WorldParam::ownPostfxZenithAngleScale>,
                                 agl::utl::Inherit<&WorldParam::volumeFogResScaleConsole,
                                                   &WorldParam::ownVolumeFogResScaleConsole>,
                                 agl::utl::Inherit<&WorldParam::volumeFogResScaleHandheld,
                                                   &WorldParam::ownVolumeFogResScaleHandheld>,
                                 agl::utl::Inherit<&WorldParam::volumeFogEnableConstantZPow,
                                                   &WorldParam::ownVolumeFogEnableConstantZPow>,
                                 agl::utl::Inherit<&WorldParam::volumeFogConstantZPow,
                                                   &WorldParam::ownVolumeFogConstantZPow>>
InheritedValues(const WorldParam*) { return {}; }

/// The model scene's post effect at +0x1a48
struct EnvPost1a48 {
    static constexpr s32 LayerCount = 4;
    struct Layer {
        nn::util::Float4 color{};               // (0x28 bytes)
        u8 reserved10[0x18] = {};
    };

    u8 reserved000[8] = {};
    u32 viewMask = 0;                           // +0x08: the views it is for
    u8 reserved00c[0x3c] = {};
    f32 threshold = 0.0f;                       // +0x48
    u8 reserved04c[0x3c] = {};
    f32 intensity = 0.0f;                       // +0x88
    u8 reserved08c[0x1c] = {};
    nn::util::Float4 composeColor{};            // +0xa8
    u8 reserved0b8[0x2c0] = {};
    Layer layers[LayerCount];                   // +0x378
    u8 reserved418[0x148] = {};
    f32 clampedLuminance = 0.0f;                // +0x560
    u8 reserved564[0x3c] = {};
    f32 composePower = 0.0f;                    // +0x5a0
    u8 reserved5a4[0x5c] = {};
    struct View {
        static constexpr s32 TextureCount = 5;
        u8 reserved000[0x160] = {};
        void* pTexturesA[TextureCount] = {};    // +0x160: dynamic textures, given back at the view's end
        u8 reserved188[0x388 - 0x188] = {};
        void* pTexturesB[TextureCount] = {};    // +0x388: the same
        u8 reserved3b0[0x5bc - 0x3b0] = {};
        f32 scaleX = 0.0f;                      // +0x5bc: of the view's target to 1920 x 1080
        f32 scaleY = 0.0f;                      // +0x5c0: the same
        u8 reserved5c4[0x14] = {};
    };
    static_assert(NN_OFFSETOF(View, pTexturesA) == 0x160);
    static_assert(NN_OFFSETOF(View, pTexturesB) == 0x388);
    static_assert(sizeof(View) == 0x5d8);
    u32 viewCount = 0;                          // +0x600
    u8 pad604[4] = {};
    View* pViews = nullptr;                     // +0x608
    u8 reserved610[0x1f8] = {};
    u8 isOn = 0;                                // +0x808: 1
};
static_assert(NN_OFFSETOF(EnvPost1a48, isOn) == 0x808);
static_assert(NN_OFFSETOF(EnvPost1a48, viewCount) == 0x600);
static_assert(NN_OFFSETOF(EnvPost1a48, composeColor) == 0xa8);
static_assert(NN_OFFSETOF(EnvPost1a48, layers) == 0x378);
static_assert(NN_OFFSETOF(EnvPost1a48, clampedLuminance) == 0x560);
static_assert(NN_OFFSETOF(EnvPost1a48, composePower) == 0x5a0);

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
    static constexpr u8 Flag_Own = 1u << 0;

    u8 reserved000[0x2b0] = {};
    f32 brightness = 0.0f;                      // +0x2b0: the stars' own times the world's
    u8 reserved2b4[0xfc] = {};
    f32 speed = 0.0f;                           // +0x3b0
    u8 reserved3b4[0x18c] = {};
    f32 phase = 0.0f;                           // +0x540: wraps at 1 / speed
    u8 reserved544[0x1bc] = {};
    u8 isOn = 0;                                // +0x700
    u8 reserved701[0xcb] = {};
    nn::util::Float4 color{};                   // +0x7cc: the scene's parameter's (without Flag_Own)
    f32 yRotation = 0.0f;                       // +0x7dc: the same (StarYRotation)
    f32 appliedBrightness = 0.0f;               // +0x7e0: what the world wrote last
    f32 ownBrightness = 0.0f;                   // +0x7e4
    u8 flags = 0;                               // +0x7e8: Flag_*

    /// The frame's step (f_831f9f40)
    void Update(const RenderPipeline& pipeline, f32 frameStep);
};
static_assert(NN_OFFSETOF(EnvStars, isOn) == 0x700);
static_assert(NN_OFFSETOF(EnvStars, ownBrightness) == 0x7e4);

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

extern const agl::utl::ParameterTypeId DofLensParamTypeId;

/// What the lens focuses on when nothing asks for a focus
struct DofLensParam : agl::utl::InheritedParameterObj<DofLensParam> {
    u8 reserved028[0x10] = {};
    f32 level = 0.0f;                   // +0x38
    f32 distance = 0.0f;                // +0x3c
    f32 fNumber = 0.0f;                 // +0x40
    u8 useFarMax = 0;                   // +0x44
    u8 ownDistance = 0;                 // +0x45
    u8 ownFNumber = 0;                  // +0x46
    u8 ownLevel = 0;                    // +0x47
    u8 ownUseFarMax = 0;                // +0x48
};
static_assert(NN_OFFSETOF(DofLensParam, fNumber) == 0x40);
/// DofLensParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&DofLensParamTypeId,
                                 agl::utl::Inherit<&DofLensParam::distance, &DofLensParam::ownDistance>,
                                 agl::utl::Inherit<&DofLensParam::fNumber, &DofLensParam::ownFNumber>,
                                 agl::utl::Inherit<&DofLensParam::level, &DofLensParam::ownLevel>,
                                 agl::utl::Inherit<&DofLensParam::useFarMax, &DofLensParam::ownUseFarMax>>
InheritedValues(const DofLensParam*) { return {}; }

/// The weather manager's part that is used here
struct WorldManager {
    u8 reserved000[0x4e8] = {};
    sead::Random random;                // +0x4e8
    u8 reserved4f8[0x80] = {};
    void* pActorLink = nullptr;         // +0x578
    u8 reserved580[8] = {};
    const ParamResource<DofLensParam>* pLensParam = nullptr;   // +0x588
    u8 reserved590[0x31e8] = {};
    EnvPaletteName palette;             // +0x3778: in place of the weather's
};
static_assert(NN_OFFSETOF(WorldManager, pLensParam) == 0x588);
static_assert(NN_OFFSETOF(WorldManager, palette) == 0x3778);
static_assert(NN_OFFSETOF(WorldManager, random) == 0x4e8);

__attribute__((weak)) extern WorldManager* const s_pWorldManager;
__attribute__((weak)) extern f32* const s_pRainRate;
__attribute__((weak)) extern WorldGsys* const s_pWorldGsys;
__attribute__((weak)) extern const s16 s_SkyObjectId;
__attribute__((weak)) extern const char* const s_pJobPalettePath;

/// The model scene's object at +0x19c0, with the values the world sets
struct World19c0 {
    u8 reserved000[0x3a0] = {};
    nn::util::Float2 animTransVel{};             // +0x3a0
    u8 reserved3a8[0x78] = {};
    nn::util::Float2 biasTrans{};                // +0x420
};
static_assert(NN_OFFSETOF(World19c0, biasTrans) == 0x420);

/// Two override settings and how far it is from the one to the other
struct EnvSettingsRequest {
    u8 reserved000[8] = {};
    sead::FixedSafeString<0x100> name;           // +0x008: empty: none
    sead::FixedSafeString<0x100> previousName;   // +0x118
    f32 weight = 0.0f;                           // +0x228
    f32 frames = 0.0f;                           // +0x22c: below 0: the weight is given
};
static_assert(NN_OFFSETOF(EnvSettingsRequest, weight) == 0x228);

/// What the game asks for a frame, in place of the world's own values (NaN: none)
struct WorldEnvOverride {
    static constexpr u64 Flag_RestartsClouds = 1ull << 0;
    static constexpr u64 Flag_CloudTranslation = 1ull << 1;
    static constexpr u64 Flag_FullDepthShadow = 1ull << 2;   // nothing is taken off the depth shadow words
    static constexpr u64 Flag_Focus = 1ull << 4;
    static constexpr u64 Flag_Vignetting = 1ull << 5;
    static constexpr u64 Flag_VignettingReturns = 1ull << 6;
    static constexpr u64 Flag_Palette = 1ull << 8;
    static constexpr u64 Flag_AreaPalette = 1ull << 9;
    static constexpr u64 Flag_WeightedPalette = 1ull << 10;
    static constexpr u64 Flag_AreaLayer = 1ull << 12;
    static constexpr u64 Flag_FirstLayer = 1ull << 13;
    static constexpr u64 Flag_EventLayer = 1ull << 14;
    static constexpr u64 Flag_LocalLayer = 1ull << 15;
    static constexpr u64 Flag_SkyFogLimit = 1ull << 17;
    static constexpr u64 Flag_KeepsCloudFlags = 1ull << 18 | 1ull << 27;   // each of the two
    static constexpr u64 Flag_JumpsPalette = 1ull << 21 | 1ull << 25;      // each of the two
    static constexpr u64 Flag_NoCloudShadow = 1ull << 22;
    static constexpr u64 Flag_ActorLayer = 1ull << 28;
    static constexpr u64 Flag_NoLocalLayer = 1ull << 29;
    static constexpr u64 Flag_HidesSkyObject = 1ull << 36;
    static constexpr u64 Flag_ActorFocus = 1ull << 39;
    static constexpr u64 Flag_ActorVignetting = 1ull << 40;
    static constexpr u64 Flag_FocusReturns = 1ull << 41;
    static constexpr u64 Flag_JumpsLocalLayers = 1ull << 42;

    /// A focus for the lens
    struct Focus {
        DofFocus::Lens lens{};          // +0x00
        u32 slot = 0;                   // +0x1c
        u8 isStill = 0;                 // +0x20: 1: nothing moves with the heat
        u8 pad21[3] = {};
    };
    struct Palette {
        EnvPaletteName name;            // +0x000
        u8 reserved120[4] = {};
        f32 weight = 0.0f;              // +0x124
        u8 reserved128[8] = {};
    };
    static_assert(sizeof(Palette) == 0x130);

    u64 flags = 0;                      // +0x0: Flag_*
    u8 reserved0008[4] = {};
    u32 cloudSeed = 0;                  // +0x000c
    nn::util::Float2 cloudPosition{};   // +0x0010
    nn::util::Float2 cloudTranslation{};   // +0x0018
    Focus focus;                        // +0x0020
    DofVignetting vignetting;           // +0x0044
    s32 vignettingFrames = 0;           // +0x007c: Flag_VignettingReturns
    Palette palette;                    // +0x0080
    Palette weightedPalette;            // +0x01b0
    EnvPaletteLayer areaLayer;          // +0x02e0
    EnvPaletteLayer firstLayer;         // +0x0410
    EnvPaletteLayer eventLayer;         // +0x0540
    EnvPaletteLayer localLayer;         // +0x0670
    EnvPaletteName areaPalette;         // +0x07a0
    EnvPaletteName areaPalette2;        // +0x08c0
    EnvPaletteSpeed areaPaletteSpeed{}; // +0x09e0
    u8 reserved09e4[0xc] = {};
    f32 skyFogLimitSpeed = 0.0f;        // +0x09f0
    f32 skyFogMaxDensity = 0.0f;        // +0x09f4
    f32 skyFogUnk8c = 0.0f;             // +0x09f8
    f32 skyFogMinStart = 0.0f;          // +0x09fc
    f32 skyFogMinEnd = 0.0f;            // +0x0a00
    u8 reserved0a04[0xc] = {};
    EnvPaletteName regionPalette;       // +0x0a10
    EnvPaletteName actorPalette;        // +0x0b30
    EnvPaletteSpeed paletteSpeed{};     // +0x0c50
    u8 reserved0c54[4] = {};
    EnvPaletteName regionPalette2;      // +0x0c58: what the first blends from
    f32 regionWeight = 0.0f;            // +0x0d78: below 0: none
    u8 reserved0d7c[4] = {};
    EnvSettingsRequest settings;        // +0x0d80
    EnvPaletteSpeed actorLayerSpeed{};  // +0x0fb0
    u8 reserved0fb4[4] = {};
    EnvLayerName actorLayer;            // +0x0fb8
    f32 skyMieSymmetrical = 0.0f;       // +0x10d8
    f32 skyMieAmplifier = 0.0f;         // +0x10dc
    u8 reserved10e0[0x40] = {};
    f32 depthShadowScale = 0.0f;        // +0x1120
    f32 depthShadowOff = 0.0f;          // +0x1124
    u8 reserved1128[4] = {};
    f32 sceneDb4 = 0.0f;                // +0x112c
    u8 reserved1130[0xc] = {};
    Focus actorFocus;                   // +0x113c
    DofVignetting actorVignetting;      // +0x1160
    u8 reserved1198[4] = {};
    s32 focusFrames = 0;                // +0x119c: Flag_FocusReturns
};
static_assert(NN_OFFSETOF(WorldEnvOverride, focus) == 0x20);
static_assert(NN_OFFSETOF(WorldEnvOverride, vignetting) == 0x44);
static_assert(NN_OFFSETOF(WorldEnvOverride, weightedPalette) == 0x1b0);
static_assert(NN_OFFSETOF(WorldEnvOverride, localLayer) == 0x670);
static_assert(NN_OFFSETOF(WorldEnvOverride, areaPaletteSpeed) == 0x9e0);
static_assert(NN_OFFSETOF(WorldEnvOverride, regionPalette) == 0xa10);
static_assert(NN_OFFSETOF(WorldEnvOverride, paletteSpeed) == 0xc50);
static_assert(NN_OFFSETOF(WorldEnvOverride, regionWeight) == 0xd78);
static_assert(NN_OFFSETOF(WorldEnvOverride, actorLayer) == 0xfb8);
static_assert(NN_OFFSETOF(WorldEnvOverride, skyMieAmplifier) == 0x10dc);
static_assert(NN_OFFSETOF(WorldEnvOverride, actorVignetting) == 0x1160);
static_assert(sizeof(WorldEnvOverride) == 0x11a0);

/// The running event's part that sets the environment
struct WorldEnvEvent {
    u8 reserved000[0x70] = {};
    EnvSettingsRequest settings;        // +0x070
    u8 reserved2a0[0xc8] = {};
    EnvPaletteName palette;             // +0x368
    EnvLayerName areaLayer;             // +0x488
    EnvLayerName localLayer;            // +0x5a8
    EnvLayerName eventLayer;            // +0x6c8
};
static_assert(NN_OFFSETOF(WorldEnvEvent, palette) == 0x368);
static_assert(NN_OFFSETOF(WorldEnvEvent, eventLayer) == 0x6c8);

/// Where the sun and the moon go
struct WorldSunMotion {
    f32 azimuth = 0.0f;                 // +0x00: of the sunrise
    f32 sunElevation = 0.0f;            // +0x04
    f32 moonElevation = 0.0f;           // +0x08
    f32 minLightElevation = 0.0f;       // +0x0c: the main light's least
    f32 minSkyElevation = 0.0f;         // +0x10: the sky's light's least (Apply's)
    f32 sunModify = 0.0f;               // +0x14: below 1 the sun stays low longer
    f32 moonModify = 0.0f;              // +0x18
};
static_assert(sizeof(WorldSunMotion) == 0x1c);

/// A frame's clock and player words
struct WorldEnvFrame {
    u8 jumpsLight = 0;                  // +0x00: the main light has its direction at once
    u8 pad01[3] = {};
    f32 frames = 0.0f;                  // +0x04: of 1 / 30 s
    f32 lightningStep = 0.0f;           // +0x08
    f32 directLightStep = 0.0f;         // +0x0c: frames for a light that has turned far
    u8 reserved10[0xc] = {};
    nn::util::Float3 skyObjectOrigin{}; // +0x1c: x NaN: the sky object is hidden
    WorldSunMotion sunMotion;           // +0x28
    u8 hasDirection = 0;                // +0x44
    u8 pad45[3] = {};
    nn::util::Float3 direction{};       // +0x48: to the light, with hasDirection
};
static_assert(NN_OFFSETOF(WorldEnvFrame, sunMotion) == 0x28);
static_assert(sizeof(WorldEnvFrame) == 0x54);

/// The frame's main parts
struct WorldEnvState {
    u8 isReset = 0;                     // +0x00: everything is at its target at once
    u8 isSkipped = 0;                   // +0x01: the time goes fast
    u8 unk02 = 0;
    u8 unk03 = 0;
    u8 isShaded = 0;                    // +0x04
    u8 hidesSunAndMoon = 0;             // +0x05
    u8 pad06[2] = {};
    const WorldEnvEvent* pEvent = nullptr;   // +0x08
    s32 skyMode = 0;                    // +0x10
    s32 timeOfDay = 0;                  // +0x14: in seconds
    s32 fixedBody = 0;                  // +0x18: with a fixed direction, FixedBody
    WorldEnvFrame frame;                // +0x1c
};
static_assert(NN_OFFSETOF(WorldEnvState, frame) == 0x1c);
static_assert(sizeof(WorldEnvState) == 0x70);

struct WorldEnvLightning {
    u8 strikes = 0;                     // +0x00
    u8 pad01[3] = {};
    nn::util::Float3 direction{};       // +0x04
    nn::util::Float4 color{};           // +0x10
    u32 unk20 = 0;
};
static_assert(sizeof(WorldEnvLightning) == 0x24);

/// The weather's words
struct WorldEnvWeather {
    f32 unk00[8] = {};                  // +0x00
    u8 reserved20[8] = {};
    f32 unk28[20] = {};                 // +0x28
    nn::util::Float2 windDirection{};   // +0x78
    f32 windSpeed = 0.0f;               // +0x80
    u8 reserved84[4] = {};
    u8 movesModelPart = 0;              // +0x88
    u8 pad89[3] = {};
};
static_assert(NN_OFFSETOF(WorldEnvWeather, windDirection) == 0x78);
static_assert(sizeof(WorldEnvWeather) == 0x8c);

/// What the update takes from the game
struct WorldEnvInput {
    enum FixedBody : s32 {
        FixedBody_Sun = 0,
        FixedBody_Moon = 1,
    };

    WorldEnvState state;                // +0x000
    EnvPaletteName palette;             // +0x070
    WorldEnvWeather weather;            // +0x190
    u8 modelPartTransform[0x30] = {};   // +0x21c
    u8 pad24c[4] = {};
    u64 modelPartKey = 0;               // +0x250
    WorldEnvLightning lightning;        // +0x258
};
static_assert(NN_OFFSETOF(WorldEnvInput, palette) == 0x70);
static_assert(NN_OFFSETOF(WorldEnvInput, modelPartTransform) == 0x21c);
static_assert(NN_OFFSETOF(WorldEnvInput, lightning) == 0x258);

/// The main light, which goes dark before it turns far
struct MainLightState {
    enum State : s32 {
        State_Start = 0,
        State_On = 1,
        State_GoesOut = 2,
        State_ComesBack = 3,
    };
    struct Target {
        nn::util::Float3 direction{};
        nn::util::Float4 color{};
        f32 intensity = 0.0f;
    };

    nn::util::Float3 direction{};        // +0x00
    nn::util::Float3 toLight{};          // +0x0c
    nn::util::Float4 color{};            // +0x18
    f32 intensity = 0.0f;                // +0x28
    f32 darkness = 0.0f;                 // +0x2c: 1: out
    State state = State_Start;           // +0x30
    u8 isFixed = 0;                      // +0x34: the target does not go with the time
    u8 turnsFar = 0;                     // +0x35
    u8 followsTime = 0;                  // +0x36
    u8 pad37 = 0;

    /// isFixed: the direction is not the time's
    void Update(const Target& target, f32 frames, f32 turnFrames, bool isFixed, bool jumps, bool isSkipped);

private:
    void SetTarget(const Target& target);
    f32 DotDirection(const Target& target) const;
};
static_assert(NN_OFFSETOF(MainLightState, darkness) == 0x2c);
static_assert(sizeof(MainLightState) == 0x38);

struct WorldEnv : EnvWorldParams {
    enum class LightMode : u32 {
        Override = 0,   // the override settings decide
        Off = 1,
        On = 2,
    };
    static constexpr u32 Flag_NoFog = 1u << 0;
    static constexpr u32 Flag_NoCloudShadow = 1u << 1;
    static constexpr u32 Flag_HidesSunAndMoon = 1u << 2;
    static constexpr u32 Flag_NoDepthShadow = 1u << 3;
    static constexpr u32 Flag_NoVolumeFog = 1u << 4;
    static constexpr u32 Flag_SettingsFromFile = 1u << 5;
    static constexpr u32 Flag_OwnDiffuseAmbient = 1u << 6;
    static constexpr u32 Flag_OwnCloudTranslation = 1u << 9;
    static constexpr u32 Flag_RestartsClouds = 1u << 10;
    static constexpr u32 Flag_OwnLightYaw = 1u << 11;
    static constexpr u32 Flag_OwnLightPitch = 1u << 12;
    static constexpr u32 Flag_TurnsLight = 1u << 13;
    static constexpr u32 Flag_OwnFocus = 1u << 14;
    static constexpr u32 Flag_EventPalette = 1u << 16;       // an event had it: the palettes after it come at once
    static constexpr u32 Flag_EventAreaLayer = 1u << 17;
    static constexpr u32 Flag_EventLocalLayer = 1u << 18;
    static constexpr u32 Flag_EventLayer = 1u << 19;

    /// Indices in paletteSpeeds
    enum PaletteSpeedIndex : s32 {
        PaletteSpeedIndex_Palette = 0,
        PaletteSpeedIndex_AreaLayer = 1,
        PaletteSpeedIndex_LocalLayer = 2,
        PaletteSpeedIndex_EventLayer = 3,
    };

    f32 unk6b8 = 0.0f;                         // +0x6b8: 0 (-1 EV) to 1 (0 EV)
    f32 exposureScale = 0.0f;                  // +0x6bc
    f32 baseExposureScale = 0.0f;              // +0x6c0
    nn::util::Float3 sunTarget{};              // +0x6c4: skyObjectTarget, smoothed
    nn::util::Float3 moonTarget{};             // +0x6d0: the moon's, smoothed
    MainLightState mainLight;                  // +0x6dc
    u8 reserved714[4] = {};
    CharaLightUpdater charaLights[3];          // +0x718
    WorldEnvState state;                       // +0x850: the frame's
    EnvPaletteName palette;                    // +0x8c0
    WorldEnvWeather weather;                   // +0x9e0
    u8 modelPartTransform[0x30] = {};
    u8 padA9c[4] = {};          // +0xa6c
    u64 modelPartKey = 0;                      // +0xaa0
    WorldEnvLightning frameLightning;          // +0xaa8
    u8 padAcc[4] = {};
    nn::util::Float4 lightningColor{};         // +0xad0: the last one's
    nn::util::Float3 lightningDirection{};     // +0xae0
    f32 shadowFade = 0.0f;                     // +0xaec: takes the shadows away
    f32 lightningTime = 0.0f;                  // +0xaf0: what is left of it
    f32 lightning = 0.0f;                      // +0xaf4: the main light's flash
    f32 skyFogOverride = 0.0f;                 // +0xaf8: to fixed sky fog values
    nn::util::Float3 skyObjectTarget{};        // +0xafc: to the sun, which may be under the horizon
    nn::util::Float3 sunVisibleDirection{};    // +0xb08: to the sun, at the horizon while it is down
    nn::util::Float3 moonDirection{};          // +0xb14
    nn::util::Float3 moonVisibleDirection{};   // +0xb20
    nn::util::Float3 sunDirection{};           // +0xb2c: to the one of the two that is up
    nn::util::Float3 lightDirection{};         // +0xb38: the main light's
    nn::util::Float3 savedLeavesViewPos{};     // +0xb44: while EnvWorldParams::Flag_LeavesProjectorReplaced is set
    nn::util::Float3 savedLeavesViewAt{};      // +0xb50
    // +0xb5c: 0 to 1 and back to 0 around the moment the light goes from the sun to the moon, or back
    f32 sunMoonSwitch = 0.0f;
    f32 sunMoonSwitchRest = 0.0f;              // +0xb60: 1 - sunMoonSwitch
    f32 twilight = 0.0f;                       // +0xb64: 1 when the sun or the moon goes down
    f32 shade = 0.0f;                          // +0xb68: to 1 while isShaded
    f32 unkB6c = 0.0f;                         // +0xb6c: always 1; its reader is not known
    f32 cloudShadowRate = 0.0f;                // +0xb70: the cloud shadow
    f32 depthShadowScale = 0.0f;               // +0xb74: to 0
    f32 softShadowRate = 0.0f;                 // +0xb78: eased towards the weather setting's
    nn::util::Float3 dayParts{};               // +0xb7c: the parts of the morning, the day and the evening
    f32 dofHeat = 0.0f;                        // +0xb88: the indirect texture's translation
    EnvPaletteSpeed paletteSpeeds[4] = {};     // +0xb8c: kept: the palette's, the area's, the local and event layers'
    DofFocus::Lens dofFocus{};                 // +0xb9c
    DofFocus::Lens dofKeptLens{};              // +0xbb8: what the lens comes back from
    f32 dofLensBlend = 0.0f;                   // +0xbd4
    f32 dofLensStep = 0.0f;                    // +0xbd8
    DofVignetting dofVignetting;               // +0xbdc
    DofVignetting dofKeptVignetting;           // +0xc14
    f32 dofVignettingBlend = 0.0f;             // +0xc4c
    f32 dofVignettingStep = 0.0f;              // +0xc50
    DofIndirect dofIndirect;                   // +0xc54
    u32 dofSlot = 0;                           // +0xc78
    u8 hasDofVignetting = 0;             // +0xc7c
    u8 reservedC7d[3] = {};
    f32 skyFogLimit = 0.0f;                    // +0xc80: to the limits below
    f32 skyFogLimitSpeed = 0.0f;               // +0xc84
    f32 skyFogMaxDensity = 0.0f;               // +0xc88
    f32 skyFogUnk8c = 0.0f;                    // +0xc8c
    f32 skyFogMinStart = 0.0f;                 // +0xc90
    f32 skyFogMinEnd = 0.0f;                   // +0xc94
    f32 appliedLightDarkness = 0.0f;           // +0xc98
    f32 appliedDiffuseAmbient = 0.0f;          // +0xc9c: NaN: none yet
    f32 appliedSpecularAmbient = 0.0f;         // +0xca0
    u8 reservedCa4[4] = {};
    f32 appliedExposure = 0.0f;                // +0xca8: 0 for NaN
    f32 appliedRainExposure = 0.0f;            // +0xcac
    f32 appliedRainUnused = 0.0f;              // +0xcb0: always 0
    f32 appliedBlendWeight = 0.0f;             // +0xcb4
    f32 appliedCloudRatio = 0.0f;              // +0xcb8
    f32 appliedCloudShadowRate = 0.0f;         // +0xcbc
    f32 appliedDepthShadowOff = 0.0f;          // +0xcc0
    f32 appliedDepthShadowScale = 0.0f;        // +0xcc4
    f32 appliedSoftShadowRate = 0.0f;          // +0xcc8
    f32 appliedDb4 = 0.0f;                     // +0xccc
    DayWindow sunTime;                         // +0xcd0
    DayWindow moonTime;                        // +0xcd8
    u8 reservedCe0[0x10] = {};
    const void* pSelf = nullptr;               // +0xcf0
    u32 flagsCf8 = 0;                          // +0xcf8
    u8 reservedCfc[4] = {};
    LightMode characterLightMode{};            // +0xd00
    f32 ownFocusDistance = 0.0f;               // +0xd04: Flag_OwnFocus
    f32 ownFocusFNumber = 0.0f;                // +0xd08
    f32 ownFocusLevel = 0.0f;                  // +0xd0c
    nn::util::Float2 ownCloudTranslation{};    // +0xd10: Flag_OwnCloudTranslation
    u32 ownCloudSeed = 0;                      // +0xd18: Flag_RestartsClouds
    nn::util::Float2 ownCloudPosition{};       // +0xd1c
    f32 ownLightYaw = 0.0f;                    // +0xd24: in degrees
    f32 ownLightPitch = 0.0f;                  // +0xd28
    f32 ownLightYawStep = 0.0f;                // +0xd2c: a frame, with Flag_TurnsLight
    f32 ownLightTurn = 0.0f;                   // +0xd30
    f32 ownDiffuseAmbient = 0.0f;              // +0xd34

    /// A frame of the weather and the time, under the mutex (scene_env_wm_update)
    void Update(const WorldEnvInput& input, const WorldEnvOverride& override);
    /// Everything below, under the mutex, when the world is active (scene_env_wm_apply)
    void Apply(const WorldEnvOverride& override);

    void ApplyExposure();
    void ApplyLights();
    void ApplySkyFog();
    void ApplyVolumeFog();
    void ApplyPost();
    void ApplySkyObject();
    void ApplyShadows(const WorldEnvOverride& override);
    void ApplyViews(const WorldEnvOverride& override);
    void ApplyStars();
    void ApplyDofSettings();
    void ApplyWeather();
    void ApplySky(const WorldEnvOverride& override);

private:
    /// The light's direction as it goes with the time, and what the frame found about it
    struct LightMotion {
        bool isFixed = true;    // not the time's
        bool jumps = false;
    };

    void SetInput(const WorldEnvInput& input);
    void UpdateDay();
    void UpdateSunMotion();
    void SelectPalettes(const WorldEnvOverride& override);
    void SelectPalette(EnvPaletteRequest* pRequest, const WorldEnvOverride& override);
    void SelectAreaLayer(EnvPaletteRequest* pRequest, const WorldEnvOverride& override);
    void SelectFirstLayer(EnvPaletteRequest* pRequest, const WorldEnvOverride& override) const;
    void SelectEventLayer(EnvPaletteRequest* pRequest, const WorldEnvOverride& override);
    void SelectLocalLayer(EnvPaletteRequest* pRequest, const WorldEnvOverride& override);
    void UpdateExposure(RmScene& scene);
    void UpdateShade();
    void UpdateSettings(const WorldEnvOverride& override);
    bool UpdateSettings(const EnvSettingsRequest& request);
    void UpdateLightning(const WorldEnvLightning& strike);
    LightMotion UpdateFixedDirection();
    LightMotion UpdateTimeDirection();
    void UpdateTwilight();
    nn::util::Float3 CalcSunDirection(bool isVisible) const;
    nn::util::Float3 CalcMoonDirection(bool isVisible) const;
    nn::util::Float3 CalcLightDirection() const;
    void SetOverrideDirection();
    void SetOverrideSkyDirections();
    void UpdateMainLight(LightMotion motion);
    void UpdateSkyObject(const WorldEnvOverride& override);
    void UpdateClouds(const WorldEnvInput& input, const WorldEnvOverride& override);
    void UpdateSunAndMoonFlags(const WorldEnvOverride& override);
    void UpdateFades();
    void UpdateDayParts();
    void UpdateSkyFogLimit(const WorldEnvOverride& override);
    void UpdateDof(const WorldEnvOverride& override);
    void KeepDof(const DofSettings& settings, const WorldEnvOverride& override);
    bool UpdateDofFocus(const WorldManager& manager, const WorldEnvOverride& override);
    void UpdateDofVignetting(const DofSettings* pSettings, const WorldEnvOverride& override);
    void SetDofFocus(const WorldEnvOverride::Focus& focus);
    void SetDofIndirect(bool isStill);
    void SetOwnDofFocus();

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
    void ApplyLeavesProjector(RmScene& scene);
    f32 CalcStarBrightness() const;
    void SetDofOverrides(DofSettings& dof) const;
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
static_assert(NN_OFFSETOF(WorldEnv, mainLight) == 0x6dc);
static_assert(NN_OFFSETOF(WorldEnv, state) == 0x850);
static_assert(NN_OFFSETOF(WorldEnv, charaLights) == 0x718);
static_assert(NN_OFFSETOF(WorldEnv, lightningColor) == 0xad0);
static_assert(NN_OFFSETOF(WorldEnv, palette) == 0x8c0);
static_assert(NN_OFFSETOF(WorldEnv, weather) == 0x9e0);
static_assert(NN_OFFSETOF(WorldEnv, lightDirection) == 0xb38);
static_assert(NN_OFFSETOF(WorldEnv, dofHeat) == 0xb88);
static_assert(NN_OFFSETOF(WorldEnv, dofVignetting) == 0xbdc);
static_assert(NN_OFFSETOF(WorldEnv, dofVignettingStep) == 0xc50);
static_assert(NN_OFFSETOF(WorldEnv, skyFogLimit) == 0xc80);
static_assert(NN_OFFSETOF(WorldEnv, appliedExposure) == 0xca8);
static_assert(NN_OFFSETOF(WorldEnv, sunTime) == 0xcd0);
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
s32 GetEnvInt(const EnvOverrideValues& values, s32 index);
/// The override settings' vector of two (not ported)
nn::util::Float2 GetEnvVector2(const EnvOverrideValues& values, s32 index);
/// The scene's light colour from a color temperature (nothing is done when these are the last ones)
void SetSceneLightTemperature(RmScene& scene, f32 kelvin, f32 tint, f32 scale);

}  // namespace gsys
