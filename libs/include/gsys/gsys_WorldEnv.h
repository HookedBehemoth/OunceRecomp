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
#include "nn/util/util_EnumFlags.h"
#include "settings/PrequelDofMgrParam.h"
#include "settings/VolumeFogNoiseParam.h"
#include "settings/WorldParam.h"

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

using game::gfx::VolumeFogNoiseParam;
using game::wm::WorldParam;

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

/// EnvStars::flags
enum class EnvStarsFlag : u8 {
    None = 0,
    Own = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(EnvStarsFlag)

/// The scene's stars (+0xc38)
struct EnvStars {
    u8 reserved000[0x2b0] = {};
    f32 brightness = 0.0f;                      // +0x2b0: the stars' own times the world's
    u8 reserved2b4[0xfc] = {};
    f32 speed = 0.0f;                           // +0x3b0
    u8 reserved3b4[0x18c] = {};
    f32 phase = 0.0f;                           // +0x540: wraps at 1 / speed
    u8 reserved544[0x1bc] = {};
    u8 isOn = 0;                                // +0x700
    u8 reserved701[0xcb] = {};
    nn::util::Float4 color{};                   // +0x7cc: the scene's parameter's (without EnvStarsFlag::Own)
    agl::utl::Degree yRotation{};               // +0x7dc: the same (StarYRotation)
    f32 appliedBrightness = 0.0f;               // +0x7e0: what the world wrote last
    f32 ownBrightness = 0.0f;                   // +0x7e4
    EnvStarsFlag flags = EnvStarsFlag::None;    // +0x7e8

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

struct World;      // gsys_World.h
struct WorldMgr;   // gsys_WorldMgr.h

/// A reference to an actor
struct WorldActorRef {
    void* pActor = nullptr;
    u8 isHeld = 0;
    u8 pad9[7] = {};
};

// The engine's (not ported): an actor of a link, its release, its model (null: none), the parts of a model by a key,
// and putting a transform into a part.
WorldActorRef AcquireWorldActor(World* pWorld);
void ReleaseWorldActor(WorldActorRef& actor);
void* GetActorModel(void* pActor);
void FindModelParts(void* pModel, const void* pKey, ModelPartHandle parts[2], s32 kind);
void SetModelPartTransform(const ModelPartHandle parts[2], const void* pTransform);

using game::wm::PrequelDofMgrParam;

extern f32* const s_pRainRate;
extern WorldGsys* const s_pWorldGsys;
extern const s16 s_SkyObjectId;
extern const char* const s_pJobPalettePath;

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

/// WorldEnvOverride::flags
enum class WorldEnvOverrideFlag : u64 {
    None = 0,
    RestartsClouds = 1ull << 0,
    CloudTranslation = 1ull << 1,
    // (what is asked for one frame: the others stay asked)
    ForOneFrame = 0x1f812027fffb,
    FullDepthShadow = 1ull << 2,                 // nothing is taken off the depth shadow words
    Focus = 1ull << 4,
    Vignetting = 1ull << 5,
    VignettingReturns = 1ull << 6,
    Palette = 1ull << 8,
    AreaPalette = 1ull << 9,
    WeightedPalette = 1ull << 10,
    AreaLayer = 1ull << 12,
    FirstLayer = 1ull << 13,
    EventLayer = 1ull << 14,
    LocalLayer = 1ull << 15,
    SkyFogLimit = 1ull << 17,
    KeepsCloudFlags = 1ull << 18 | 1ull << 27,   // each of the two
    JumpsPalette = 1ull << 21 | 1ull << 25,   // each of the two
    HasPosition = 1ull << 20,                    // the position given is the environment's
    NoCloudShadow = 1ull << 22,
    TimeStands = 1ull << 23,
    ActorLayer = 1ull << 28,
    NoLocalLayer = 1ull << 29,
    HidesSkyObject = 1ull << 36,
    ActorFocus = 1ull << 39,
    ActorVignetting = 1ull << 40,
    FocusReturns = 1ull << 41,
    JumpsLocalLayers = 1ull << 42,
};
NN_UTIL_ENUM_FLAGS(WorldEnvOverrideFlag)

/// What the game asks for a frame, in place of the world's own values (NaN: none)
struct WorldEnvOverride {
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

    WorldEnvOverrideFlag flags = WorldEnvOverrideFlag::None;  // +0x0
    u8 reserved0008[4] = {};
    u32 cloudSeed = 0;                  // +0x000c
    nn::util::Float2 cloudPosition{};   // +0x0010
    nn::util::Float2 cloudTranslation{};   // +0x0018
    Focus focus;                        // +0x0020
    DofVignetting vignetting;           // +0x0044
    s32 vignettingFrames = 0;           // +0x007c: WorldEnvOverrideFlag::VignettingReturns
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
    s32 focusFrames = 0;                // +0x119c: WorldEnvOverrideFlag::FocusReturns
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
    u8 reserved000[0x10] = {};
    s32 paletteSet = 0;                 // +0x010: -1: none
    u8 reserved014[0x2c] = {};
    s32 startHour = 0;                  // +0x040: the time stands at it; below 0: none
    u8 reserved044[0x2c] = {};
    EnvSettingsRequest settings;        // +0x070
    u8 reserved2a0[0xc8] = {};
    EnvPaletteName palette;             // +0x368
    EnvLayerName areaLayer;             // +0x488
    EnvLayerName localLayer;            // +0x5a8
    EnvLayerName eventLayer;            // +0x6c8
};
static_assert(NN_OFFSETOF(WorldEnvEvent, startHour) == 0x40);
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
    nn::util::Float3 position{};        // +0x10: World::position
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
    u8 wasReset = 0;                    // +0x02: WorldFlag::ResetsAfterFrames
    u8 isTimeSet = 0;                   // +0x03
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
    f32 firstColors[8] = {};            // +0x00: World::GetWeatherColor(4) and (5)
    u32 pair[2] = {};                   // +0x20: World::GetWeatherPair(3)
    f32 colors[20] = {};                // +0x28: World::GetWeatherColor(6) to (9)
    nn::util::Float2 windDirection{};   // +0x78
    f32 windSpeed = 0.0f;               // +0x80
    f32 windScale = 1.0f;               // +0x84: (inferred)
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
    const char* pModelPartName = nullptr;   // +0x250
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

/// WorldEnv::flagsCf8
enum class WorldEnvFlag : u32 {
    None = 0,
    NoFog = 1u << 0,
    NoCloudShadow = 1u << 1,
    HidesSunAndMoon = 1u << 2,
    NoDepthShadow = 1u << 3,
    NoVolumeFog = 1u << 4,
    SettingsFromFile = 1u << 5,
    OwnDiffuseAmbient = 1u << 6,
    OwnCloudTranslation = 1u << 9,
    RestartsClouds = 1u << 10,
    OwnLightYaw = 1u << 11,
    OwnLightPitch = 1u << 12,
    TurnsLight = 1u << 13,
    OwnFocus = 1u << 14,
    EventPalette = 1u << 16,  // an event had it: the palettes after it come at once
    EventAreaLayer = 1u << 17,
    EventLocalLayer = 1u << 18,
    EventLayer = 1u << 19,
};
NN_UTIL_ENUM_FLAGS(WorldEnvFlag)

struct WorldEnv : EnvWorldParams {
    enum class LightMode : u32 {
        Override = 0,   // the override settings decide
        Off = 1,
        On = 2,
    };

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
    const char* pModelPartName = nullptr;      // +0xaa0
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
    nn::util::Float3 savedLeavesViewPos{};     // +0xb44: while EnvWorldParamsFlag::LeavesProjectorReplaced is set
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
    f32 appliedReservedCa4 = 0.0f;             // +0xca4: only forgotten, never set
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
    WorldEnvFlag flagsCf8 = WorldEnvFlag::None;  // +0xcf8
    u8 reservedCfc[4] = {};
    LightMode characterLightMode{};            // +0xd00
    f32 ownFocusDistance = 0.0f;               // +0xd04: WorldEnvFlag::OwnFocus
    f32 ownFocusFNumber = 0.0f;                // +0xd08
    f32 ownFocusLevel = 0.0f;                  // +0xd0c
    nn::util::Float2 ownCloudTranslation{};    // +0xd10: WorldEnvFlag::OwnCloudTranslation
    u32 ownCloudSeed = 0;                      // +0xd18: WorldEnvFlag::RestartsClouds
    nn::util::Float2 ownCloudPosition{};       // +0xd1c
    agl::utl::Degree ownLightYaw{};            // +0xd24
    agl::utl::Degree ownLightPitch{};          // +0xd28
    f32 ownLightYawStep = 0.0f;                // +0xd2c: degrees a frame, with WorldEnvFlag::TurnsLight
    agl::utl::Degree ownLightTurn{};           // +0xd30
    f32 ownDiffuseAmbient = 0.0f;              // +0xd34

    GUEST_CALL() void UpdateOfGame(const WorldEnvInput& input, const WorldEnvOverride& override);
    /// The same (not connected). A frame of the weather and the time, under the mutex (gsys::WorldEnv::UpdateOfGame)
    void Update(const WorldEnvInput& input, const WorldEnvOverride& override);
    /// Everything below, under the mutex, when the world is active (scene_env_wm_apply)
    void Apply(const WorldEnvOverride& override);

    /// The values that were applied are not in the scene any more: each is applied again 
    GUEST_REPLACE() void ForgetApplied();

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
    bool UpdateDofFocus(const WorldMgr& manager, const WorldEnvOverride& override);
    void UpdateDofVignetting(const DofSettings* pSettings, const WorldEnvOverride& override);
    void SetDofFocus(const WorldEnvOverride::Focus& focus);
    void SetDofIndirect(bool isStill);
    void SetOwnDofFocus();

    bool HasOverrides() const;
    void ApplyMainLight(EnvLightState& light, WorldMgr& manager);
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
    void ApplyModelPart(WorldMgr& manager) const;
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
/// The scene's light colour from a color temperature (nothing is done when these are the last ones)
void SetSceneLightTemperature(RmScene& scene, f32 kelvin, f32 tint, f32 scale);

}  // namespace gsys
