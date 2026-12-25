#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_ViewCamera.h"
#include "agl/agl_Parameter.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_TextureSampling.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_FluidArea.h"
#include "gsys/gsys_FluidPushQueue.h"
#include "gsys/gsys_FogRecord.h"
#include "agl/agl_Layer.h"
#include "gsys/gsys_Occluder.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_PointerRing.h"
#include "gsys/gsys_RenderPassKey.h"
#include "gsys/gsys_SceneActors.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_PtrArray.h"
#include "nn/util/util_EnumFlags.h"

namespace agl {
struct JobHolder;
class UniformBlock;
}  // namespace agl

namespace sead {
class Camera;
class LookAtCamera;
class PerspectiveProjection;
}  // namespace sead

namespace agl {
class ShaderStorageBlock;
struct ViewFrustumCluster;
}  // namespace agl

namespace agl::env {
struct CubeProbeCopy;
}  // namespace agl::env

namespace gsys {

struct CameraManager;
struct FocusSet;
struct LodParam;
struct BakeLightResourceManager;
struct FluidView;
struct RmScene;
struct SunShadow;
struct VfxGsysState;
struct VfxManager;
struct WaterObject878;

// ---- The environment's parameter objects ----------------------------------------------------------------------------
//
// The game's reflected parameter objects (agl::utl::InheritedParameterObj): each value has an own byte, a value not set
// in an object is its $parent's. Each class's InheritedValues pairs its values with their own bytes; a value is read
// with Inherited<&Class::value>() (the engine's getters of a value are noted at its entry); the parent casts take the
// type ids below.

/// The type ids of the parameter classes (the type statics the engine's casts take): the env parameter classes
/// (ModelSceneEnvParam, its WaterFogParam entries, the ModelLodParam: one type, three statics g_84ca99b8 / g_84ca99e0 /
/// g_84ca99f0), the stage's GameBancParam (g_84c9e838), the stage's SceneShadowSetting and ShadowBoxParam objects (one
/// type, statics g_84ca9a58 / g_84ca9b08) and the shadow caster (g_84c9fea0).
extern const agl::utl::ParameterTypeId EnvParamTypeId;
extern const agl::utl::ParameterTypeId GameBancParamTypeId;
extern const agl::utl::ParameterTypeId SceneShadowParamTypeId;
extern const agl::utl::ParameterTypeId ShadowCasterTypeId;

/// A list of parameter objects: groups of objects, each group pointing at the next.
template <typename T>
struct ParamObjGroup {
    u8 reserved00[8] = {};
    u32 count = 0;                          // +0x08
    u8 pad0c[4] = {};
    const T* const* ppObjs = nullptr;       // +0x10
    const ParamObjGroup* pNext = nullptr;   // +0x18
};

/// A WaterFogParam: the fog of one water type (its slot in the light slots and the fog records). The names are its
/// field visitor's.
struct WaterFogParam : agl::utl::InheritedParameterObj<WaterFogParam> {
    u8 reserved28[0x10] = {};
    f32 ambientLightAttenuationStrength = 0.0f; // +0x38
    nn::util::Float4 color{};                   // +0x3c: rgb and the exponent a (the scale 10^(8a - 7))
    nn::util::Float4 emissionColor{};           // +0x4c: rgb and the exponent a
    f32 farDensity = 0.0f;                      // +0x5c
    f32 farFadeEnd = 0.0f;                      // +0x60
    f32 farFadeStart = 0.0f;                    // +0x64
    f32 mainLightAttenuationStrength = 0.0f;    // +0x68
    f32 mieAnisotropy = 0.0f;                   // +0x6c
    nn::util::Float4 mulColor{};                // +0x70: rgb and the exponent a
    f32 nearDensity = 0.0f;                     // +0x80
    f32 nearFadeEnd = 0.0f;                     // +0x84
    f32 nearFadeStart = 0.0f;                   // +0x88
    s32 type = 0;                               // +0x8c: WaterFogType, the slot / record index
    u8 ownType = 0;                             // +0x90
    u8 ownMulColor = 0;                         // +0x91
    u8 ownColor = 0;                            // +0x92
    u8 ownMieAnisotropy = 0;                    // +0x93
    u8 ownEmissionColor = 0;                    // +0x94
    u8 ownNearDensity = 0;                      // +0x95
    u8 ownNearFadeStart = 0;                    // +0x96
    u8 ownNearFadeEnd = 0;                      // +0x97
    u8 ownFarDensity = 0;                       // +0x98
    u8 ownFarFadeStart = 0;                     // +0x99
    u8 ownFarFadeEnd = 0;                       // +0x9a
    u8 ownMainLightAttenuationStrength = 0;     // +0x9b
    u8 ownAmbientLightAttenuationStrength = 0;  // +0x9c
};
static_assert(NN_OFFSETOF(WaterFogParam, ambientLightAttenuationStrength) == 0x38);
static_assert(NN_OFFSETOF(WaterFogParam, color) == 0x3c);
static_assert(NN_OFFSETOF(WaterFogParam, mainLightAttenuationStrength) == 0x68);
static_assert(NN_OFFSETOF(WaterFogParam, mulColor) == 0x70);
static_assert(NN_OFFSETOF(WaterFogParam, type) == 0x8c);
static_assert(NN_OFFSETOF(WaterFogParam, ownType) == 0x90);
static_assert(NN_OFFSETOF(WaterFogParam, ownAmbientLightAttenuationStrength) == 0x9c);
/// WaterFogParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&EnvParamTypeId,
                                 agl::utl::Inherit<&WaterFogParam::type, &WaterFogParam::ownType>,
                                 agl::utl::Inherit<&WaterFogParam::mulColor, &WaterFogParam::ownMulColor>,
                                 agl::utl::Inherit<&WaterFogParam::color, &WaterFogParam::ownColor>,
                                 agl::utl::Inherit<&WaterFogParam::mieAnisotropy, &WaterFogParam::ownMieAnisotropy>,
                                 agl::utl::Inherit<&WaterFogParam::emissionColor, &WaterFogParam::ownEmissionColor>,
                                 agl::utl::Inherit<&WaterFogParam::nearDensity, &WaterFogParam::ownNearDensity>,
                                 agl::utl::Inherit<&WaterFogParam::nearFadeStart, &WaterFogParam::ownNearFadeStart>,
                                 agl::utl::Inherit<&WaterFogParam::nearFadeEnd, &WaterFogParam::ownNearFadeEnd>,
                                 agl::utl::Inherit<&WaterFogParam::farDensity, &WaterFogParam::ownFarDensity>,
                                 agl::utl::Inherit<&WaterFogParam::farFadeStart, &WaterFogParam::ownFarFadeStart>,
                                 agl::utl::Inherit<&WaterFogParam::farFadeEnd, &WaterFogParam::ownFarFadeEnd>,
                                 agl::utl::Inherit<&WaterFogParam::mainLightAttenuationStrength,
                                                   &WaterFogParam::ownMainLightAttenuationStrength>,
                                 agl::utl::Inherit<&WaterFogParam::ambientLightAttenuationStrength,
                                                   &WaterFogParam::ownAmbientLightAttenuationStrength>>
InheritedValues(const WaterFogParam*) { return {}; }

/// The scene's ModelSceneEnvParam ([[scene+0xd28]+0x150]). The names are its field visitor's (f_831c3660).
struct ModelSceneEnvParam : agl::utl::InheritedParameterObj<ModelSceneEnvParam> {
    u8 reserved28[0x10] = {};
    const WaterFogParam* pWaterFog = nullptr;     // +0x38: the water fog the item's fog words move toward
    u8 reserved40[8] = {};
    ParamObjGroup<WaterFogParam> waterFogs;       // +0x48: one per water type
    u8 reserved68[0x38] = {};
    f32 bakeShadowStartDist = 0.0f;               // +0xa0
    nn::util::Float4 causticsColor{};             // +0xa4
    u8 reservedB4[8] = {};
    nn::util::Float3 causticsDir{};               // +0xbc
    f32 causticsFrameCycle = 0.0f;                // +0xc8
    nn::util::Float3 causticsReflectionDir{};     // +0xcc
    f32 causticsReflectionFrameCycle = 0.0f;      // +0xd8
    f32 causticsReflectionUvScale = 0.0f;         // +0xdc
    f32 causticsUvScale = 0.0f;                   // +0xe0
    u8 reservedE4[0xc] = {};
    f32 dynamicDepthShadowFadeOutDist = 0.0f;     // +0xf0
    u8 reservedF4[0x2c] = {};
    f32 localShadowOffsetDepthNrmWeight = 0.0f;   // +0x120
    f32 localShadowOffsetLight = 0.0f;            // +0x124
    f32 localShadowOffsetLightV = 0.0f;           // +0x128
    f32 localShadowOffsetPowNL = 0.0f;            // +0x12c
    u8 reserved130[4] = {};
    f32 mainCharaLightDampWidth = 0.0f;           // +0x134
    u8 reserved138[0x24] = {};
    f32 rainFallIntensity = 0.0f;                 // +0x15c
    f32 shadowOffsetDepthNrmWeight = 0.0f;        // +0x160
    f32 shadowOffsetLight = 0.0f;                 // +0x164
    f32 shadowOffsetLightV = 0.0f;                // +0x168
    f32 shadowOffsetPowNL = 0.0f;                 // +0x16c
    f32 shadowOffsetSkinScale = 0.0f;             // +0x170
    f32 shadowOffsetViewzScale = 0.0f;            // +0x174
    u8 reserved178[8] = {};
    f32 ssaoDistDampWidth = 0.0f;                 // +0x180
    u8 reserved184[4] = {};
    nn::util::Float4 starColor{};                 // +0x188
    f32 starYRotation = 0.0f;                     // +0x198
    f32 staticShadowEndDist = 0.0f;               // +0x19c: StaticDepthShadowEndDist
    u8 reserved1a0[0x10] = {};
    u8 ownMainCharaLightDampWidth = 0;            // +0x1b0
    u8 reserved1b1[2] = {};
    u8 ownCausticsColor = 0;                      // +0x1b3
    u8 reserved1b4[2] = {};
    u8 ownCausticsUvScale = 0;                    // +0x1b6
    u8 ownCausticsReflectionUvScale = 0;          // +0x1b7
    u8 ownCausticsFrameCycle = 0;                 // +0x1b8
    u8 ownCausticsDir = 0;                        // +0x1b9
    u8 ownCausticsReflectionFrameCycle = 0;       // +0x1ba
    u8 ownCausticsReflectionDir = 0;              // +0x1bb
    u8 ownWaterFogs = 0;                          // +0x1bc
    u8 reserved1bd[0x15] = {};
    u8 ownSsaoDistDampWidth = 0;                  // +0x1d2
    u8 reserved1d3[3] = {};
    u8 ownWaterFog = 0;                           // +0x1d6
    u8 reserved1d7[4] = {};
    u8 ownStaticShadowEndDist = 0;                // +0x1db
    u8 ownBakeShadowStartDist = 0;                // +0x1dc
    u8 reserved1dd[5] = {};
    u8 ownStarColor = 0;                          // +0x1e2
    u8 ownStarYRotation = 0;                      // +0x1e3
    u8 reserved1e4[2] = {};
    u8 ownShadowOffsetLightV = 0;                 // +0x1e6
    u8 ownShadowOffsetLight = 0;                  // +0x1e7
    u8 ownShadowOffsetPowNL = 0;                  // +0x1e8
    u8 ownShadowOffsetDepthNrmWeight = 0;         // +0x1e9
    u8 ownShadowOffsetViewzScale = 0;             // +0x1ea
    u8 ownShadowOffsetSkinScale = 0;              // +0x1eb
    u8 ownLocalShadowOffsetLightV = 0;            // +0x1ec
    u8 ownLocalShadowOffsetLight = 0;             // +0x1ed
    u8 ownLocalShadowOffsetPowNL = 0;             // +0x1ee
    u8 ownLocalShadowOffsetDepthNrmWeight = 0;    // +0x1ef
    u8 ownDynamicDepthShadowFadeOutDist = 0;      // +0x1f0
    u8 ownRainFallIntensity = 0;                  // +0x1f1
};
static_assert(NN_OFFSETOF(ModelSceneEnvParam, pWaterFog) == 0x38);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, waterFogs) == 0x48);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, bakeShadowStartDist) == 0xa0);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, causticsDir) == 0xbc);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, dynamicDepthShadowFadeOutDist) == 0xf0);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, mainCharaLightDampWidth) == 0x134);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, rainFallIntensity) == 0x15c);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, shadowOffsetViewzScale) == 0x174);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, staticShadowEndDist) == 0x19c);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, ownMainCharaLightDampWidth) == 0x1b0);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, ownWaterFogs) == 0x1bc);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, ownSsaoDistDampWidth) == 0x1d2);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, ownWaterFog) == 0x1d6);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, ownStaticShadowEndDist) == 0x1db);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, ownShadowOffsetLightV) == 0x1e6);
static_assert(NN_OFFSETOF(ModelSceneEnvParam, ownRainFallIntensity) == 0x1f1);
/// ModelSceneEnvParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&EnvParamTypeId,
                                 agl::utl::Inherit<&ModelSceneEnvParam::mainCharaLightDampWidth,
                                                   &ModelSceneEnvParam::ownMainCharaLightDampWidth>,   // f_80494300
                                 agl::utl::Inherit<&ModelSceneEnvParam::causticsColor,
                                                   &ModelSceneEnvParam::ownCausticsColor>,   // f_80499790
                                 agl::utl::Inherit<&ModelSceneEnvParam::causticsUvScale,
                                                   &ModelSceneEnvParam::ownCausticsUvScale>,   // f_804997f0
                                 agl::utl::Inherit<&ModelSceneEnvParam::causticsReflectionUvScale,
                                                   &ModelSceneEnvParam::ownCausticsReflectionUvScale>,   // f_80499850
                                 agl::utl::Inherit<&ModelSceneEnvParam::causticsFrameCycle,
                                                   &ModelSceneEnvParam::ownCausticsFrameCycle>,   // f_8049a730
                                 agl::utl::Inherit<&ModelSceneEnvParam::causticsDir,
                                                   &ModelSceneEnvParam::ownCausticsDir>,   // f_8049aed0
                                 // f_8049af90:
                                 agl::utl::Inherit<&ModelSceneEnvParam::causticsReflectionFrameCycle,
                                                   &ModelSceneEnvParam::ownCausticsReflectionFrameCycle>,
                                 agl::utl::Inherit<&ModelSceneEnvParam::causticsReflectionDir,
                                                   &ModelSceneEnvParam::ownCausticsReflectionDir>,   // f_8049af30
                                 // scene_env_param_node_list:
                                 agl::utl::Inherit<&ModelSceneEnvParam::waterFogs, &ModelSceneEnvParam::ownWaterFogs>,
                                 agl::utl::Inherit<&ModelSceneEnvParam::ssaoDistDampWidth,
                                                   &ModelSceneEnvParam::ownSsaoDistDampWidth>,   // f_804998b0
                                 agl::utl::Inherit<&ModelSceneEnvParam::pWaterFog, &ModelSceneEnvParam::ownWaterFog>,
                                 // gfx_msep_static_shadow_end_dist:
                                 agl::utl::Inherit<&ModelSceneEnvParam::staticShadowEndDist,
                                                   &ModelSceneEnvParam::ownStaticShadowEndDist>,
                                 // gfx_msep_bake_shadow_start_dist:
                                 agl::utl::Inherit<&ModelSceneEnvParam::bakeShadowStartDist,
                                                   &ModelSceneEnvParam::ownBakeShadowStartDist>,
                                 agl::utl::Inherit<&ModelSceneEnvParam::starColor, &ModelSceneEnvParam::ownStarColor>,
                                 agl::utl::Inherit<&ModelSceneEnvParam::starYRotation,
                                                   &ModelSceneEnvParam::ownStarYRotation>,
                                 agl::utl::Inherit<&ModelSceneEnvParam::shadowOffsetLightV,
                                                   &ModelSceneEnvParam::ownShadowOffsetLightV>,   // f_804942a0
                                 agl::utl::Inherit<&ModelSceneEnvParam::shadowOffsetLight,
                                                   &ModelSceneEnvParam::ownShadowOffsetLight>,   // f_80499bb0
                                 agl::utl::Inherit<&ModelSceneEnvParam::shadowOffsetPowNL,
                                                   &ModelSceneEnvParam::ownShadowOffsetPowNL>,   // f_80494240
                                 agl::utl::Inherit<&ModelSceneEnvParam::shadowOffsetDepthNrmWeight,
                                                   &ModelSceneEnvParam::ownShadowOffsetDepthNrmWeight>,   // f_80499c10
                                 // gfx_msep_shadow_offset_viewz_scale:
                                 agl::utl::Inherit<&ModelSceneEnvParam::shadowOffsetViewzScale,
                                                   &ModelSceneEnvParam::ownShadowOffsetViewzScale>,
                                 agl::utl::Inherit<&ModelSceneEnvParam::shadowOffsetSkinScale,
                                                   &ModelSceneEnvParam::ownShadowOffsetSkinScale>,
                                 agl::utl::Inherit<&ModelSceneEnvParam::localShadowOffsetLightV,
                                                   &ModelSceneEnvParam::ownLocalShadowOffsetLightV>,   // f_80499970
                                 agl::utl::Inherit<&ModelSceneEnvParam::localShadowOffsetLight,
                                                   &ModelSceneEnvParam::ownLocalShadowOffsetLight>,   // f_804999d0
                                 agl::utl::Inherit<&ModelSceneEnvParam::localShadowOffsetPowNL,
                                                   &ModelSceneEnvParam::ownLocalShadowOffsetPowNL>,   // f_80499a30
                                 // f_80499a90:
                                 agl::utl::Inherit<&ModelSceneEnvParam::localShadowOffsetDepthNrmWeight,
                                                   &ModelSceneEnvParam::ownLocalShadowOffsetDepthNrmWeight>,
                                 agl::utl::Inherit<&ModelSceneEnvParam::dynamicDepthShadowFadeOutDist,
                                                   &ModelSceneEnvParam::ownDynamicDepthShadowFadeOutDist>,
                                 agl::utl::Inherit<&ModelSceneEnvParam::rainFallIntensity,
                                                   &ModelSceneEnvParam::ownRainFallIntensity>>
InheritedValues(const ModelSceneEnvParam*) { return {}; }

struct SceneShadingAnalyzerParam;
struct SceneShadingAnalyzer;   // gsys_SceneShadingAnalyzer.h

/// A parameter resource: the parameter object at +0x150 ([scene+0xd28] the env parameter's, [scene+0xd50] the
/// ModelLodParam's).
template <typename T>
struct ParamResource {
    u8 reserved00[0x150] = {};
    const T* pParam = nullptr;  // +0x150
};

// The mutex that guards the scene's shader parameters (an OS mutex; the engine's functions).
struct RmMutex {
    u8 storage[0x20] = {};

    void Lock();
    void Unlock();
};
static_assert(sizeof(RmMutex) == 0x20);

struct ResolutionControl;
struct RenderSizeParam;
struct RmModelScene;
struct RmCascadeRecord;
struct EnvEf8;
struct GameBancParamResource;

// ---- The environment update (scene_env_procedural_update) -----------------------------------------------
//
// UpdateSceneEnv fills the per-view environment item of the model scene's environment (RmScene: the item's
// procedural part is c6 gsys_environment's tail, docs/graphics/blocks-environment.md) and the scene / model scene state
// around it, by phase: 0 the item (the sky copy and fog, the scalar inputs, the light slots, the stage section, the
// water fog and the fog sets, the caustics, the player and wind words, the shadow / camera / view tail), 1 the lights
// and the view record's light set and split distances, 2 frame and view record flags, 3 and 4 engine calls. A word
// whose meaning is unknown is unkXX, by its offset.

enum class EnvRenderFlag : u64 {   // RmScene::renderFlags
    None = 0,
    ApplyRenderingMode = 1ull << 1,   // the scene's updates run
    Lights = ApplyRenderingMode,   // the effects can make lights (f_82bea580), and the GPU culling runs
    ThreeQuarters = 1ull << 3,   // the picture's size is fixed at three quarters of the base size
    Half = 1ull << 4,   // at half of it
    SizeChanged = 1ull << 6,   // the base size is set again
    ModeChanged = 1ull << 10,   // the resolution's choice starts again
    DynamicResolution = 1ull << 11,
    UseExposureScale = 1ull << 12,   // baseExposureScale is exposureScale
    SkipD60Update = 1ull << 13,   // the D60 records' sampled view is not synced
    NoOccluderThreshold = 1ull << 17,
    ProbeAtScene = 1ull << 18,
    Unk20 = 1ull << 20,   // rendering modes Viewer, 4 and 5; alone: the cube probe's copy always moves
    Unk21 = 1ull << 21,   // with Unk20: not that; its writer is not known
    PictureChanged = 1ull << 25,
    FrameFlagUnk0 = 1ull << 26,   // with the view state: EnvFrameFlag::Unk0
    Item21c = 1ull << 40,   // RmItem::unk21c = 1
    Item218 = 1ull << 41,   // RmItem::unk218 = 1
};
NN_UTIL_ENUM_FLAGS(EnvRenderFlag)
constexpr s32 EnvRenderFlagBit_C10Unk2c = 23;   // EnvC10::unk2c unless EnvFlag::C10FromEnv

enum class EnvLodFlag : u32 {   // RmScene::lodFlags
    None = 0,
    StaticDepthShadow = 1u << 0,   // SceneShadowSetting::isEnableStaticDepthShadow
    Unk1 = 1u << 1,   // as StaticDepthShadow for the local shadow's fade; its writer is not known
    StaticLocalDepthShadow = 1u << 2,   // SceneShadowSetting::isEnableStaticLocalDepthShadow
    HoldsResolution = 1u << 5,   // the resolution's level is held
};
NN_UTIL_ENUM_FLAGS(EnvLodFlag)

enum class EnvFlag : u32 {   // RmScene::envFlags
    None = 0,
    C10FromEnv = 1u << 5,   // EnvC10::unk2c is bit EnvFlagBit_C10Value
    OverrideCharaLightSpecular = 1u << 9,   // the next two in place of the scene's values
    CharaLightSpecularOn = 1u << 10,
    CharaLightSubSpecularOn = 1u << 11,
    ClearUnk80 = 1u << 12,   // EnvProcedural::unk80 = 0
    NoStaticShadow = 3u << 13,   // the static depth shadow is off
    KeepsNoseShadowDeformRatio = 1u << 18,   // the world leaves the scene's value
    SkyFogOff = 1u << 17,   // the item's skyFogOn is 0
};
NN_UTIL_ENUM_FLAGS(EnvFlag)
constexpr s32 EnvFlagBit_C10Value = 6;

enum class EnvFrameFlag : u8 {   // RmModelScene::flags2ee2
    None = 0,
    Unk0 = 1u << 0,
    Unk1 = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(EnvFrameFlag)

/// The stage mode (RmScene::stageMode, GameBancParam::mode); FromParam takes the stage's (Mode3 when the flag table
/// or the game state says so).
enum class StageMode : u32 {
    Mode1 = 1,
    Mode2 = 2,
    Mode3 = 3,
    FromParam = 4,
};

/// The view's camera record ([view+0x18] + n * 0x480): its world matrix (the last column the position) and the camera
/// at +0x60 (the shadow updates' camera, copied into the scene).
struct EnvCameraRecord {
    nn::util::MatrixRowMajor4x3f viewMatrix{};   // +0x0: world to view
    nn::util::MatrixRowMajor4x3f worldMatrix{};  // +0x30
    ViewCamera camera{};                          // +0x60
    u8 reserved3d8[0xa8] = {};
};
static_assert(NN_OFFSETOF(EnvCameraRecord, worldMatrix) == 0x30);
static_assert(NN_OFFSETOF(EnvCameraRecord, camera) == 0x60);
static_assert(sizeof(EnvCameraRecord) == 0x480);

/// The view's state *[view+0x600]: each gate bit enables reading a value bit of the same word.
struct EnvViewState {
    static constexpr u32 GateA0 = 1u << 8;     // flagsA: value bit 22
    static constexpr u32 GateA1 = 1u << 3;     // flagsA: value bit 23
    static constexpr u32 GateB0 = 1u << 10;    // flagsB: value bit 22
    static constexpr u32 GateB1 = 1u << 0;     // flagsB: value bit 23
    static constexpr s32 Value0Bit = 22;       // EnvFrameFlag::Unk0
    static constexpr s32 Value1Bit = 23;       // EnvFrameFlag::Unk1

    u8 reserved00[0x14] = {};
    u32 flagsA = 0;            // +0x14
    u8 reserved18[0x14] = {};
    s32 countA = 0;            // +0x2c
    u8 reserved30[0xe4] = {};
    u32 flagsB = 0;            // +0x114
    u8 reserved118[0x14] = {};
    s32 countB = 0;            // +0x12c
};
static_assert(NN_OFFSETOF(EnvViewState, flagsA) == 0x14);
static_assert(NN_OFFSETOF(EnvViewState, countA) == 0x2c);
static_assert(NN_OFFSETOF(EnvViewState, flagsB) == 0x114);
static_assert(NN_OFFSETOF(EnvViewState, countB) == 0x12c);

/// EnvView::setupFlags
enum class EnvViewSetupFlag : u32 {
    None = 0,
    ClearedByPhase1 = 1u << 4,
    SetByPhase1 = (1u << 7) | (1u << 8),
};
NN_UTIL_ENUM_FLAGS(EnvViewSetupFlag)

/// A view of the model scene (the update's a1[8]).
struct EnvView {
    u8 reserved00[8] = {};
    u8 index = 0;                                  // +0x8
    u8 reserved09[0xf] = {};
    const EnvCameraRecord* pCameras = nullptr;     // +0x18
    u8 reserved20[0x4c8] = {};
    f32 unk4e8 = 0.0f;                             // +0x4e8
    f32 unk4ec = 0.0f;                             // +0x4ec
    u8 reserved4f0[0xe0] = {};
    EnvViewSetupFlag setupFlags = EnvViewSetupFlag::None;  // +0x5d0
    u8 reserved5d4[0x2c] = {};
    const EnvViewState* pState = nullptr;          // +0x600
    u8 reserved608[0x4ed7] = {};
    s8 record3280Index = 0;                        // +0x54df
    u8 cameraIndex = 0;                            // +0x54e0
    u8 reserved54e1[0x11f] = {};

    void RefreshSetup(s32 a1, s32 a2, s32 a3, s32 a4, const void* p5, const void* p6);   // ubo_view_m19_write
};
static_assert(NN_OFFSETOF(EnvView, index) == 0x8);
static_assert(NN_OFFSETOF(EnvView, pCameras) == 0x18);
static_assert(NN_OFFSETOF(EnvView, unk4e8) == 0x4e8);
static_assert(NN_OFFSETOF(EnvView, setupFlags) == 0x5d0);
static_assert(NN_OFFSETOF(EnvView, pState) == 0x600);
static_assert(NN_OFFSETOF(EnvView, record3280Index) == 0x54df);
static_assert(NN_OFFSETOF(EnvView, cameraIndex) == 0x54e0);
static_assert(sizeof(EnvView) == 0x5600);

/// The scene's light state ([scene+0x9a8]).
struct EnvLightState {
    u8 reserved00[0x60] = {};
    u8 enabled = 0;                  // +0x60: 1: the light is on
    u8 reserved61[0xc7] = {};
    nn::util::Float3 color{};        // +0x128 (times intensity)
    f32 colorW = 0.0f;               // +0x134: (times intensity too)
    u8 reserved138[0x18] = {};
    nn::util::Float4 secondColor{};  // +0x150
    u8 reserved160[0x18] = {};
    f32 intensity = 0.0f;            // +0x178
    u8 reserved17c[0x1c] = {};
    nn::util::Float3 direction{};    // +0x198
    u8 reserved1a4[0xc] = {};
};
static_assert(NN_OFFSETOF(EnvLightState, color) == 0x128);
static_assert(NN_OFFSETOF(EnvLightState, intensity) == 0x178);
static_assert(NN_OFFSETOF(EnvLightState, direction) == 0x198);
static_assert(sizeof(EnvLightState) == 0x1b0);

/// A light of the scene's light slots: whether it is on and its direction in each view.
struct EnvLight : EnvLightState {
    u8 reserved1b0[0x18] = {};
    u32 viewCount = 0;                                    // +0x1c8
    u8 pad1cc[4] = {};
    const nn::util::Float3* pViewDirections = nullptr;    // +0x1d0: by view

    const nn::util::Float3& GetDirection(u32 viewIndex) const {
        return pViewDirections[viewIndex < viewCount ? viewIndex : 0];
    }
};
static_assert(NN_OFFSETOF(EnvLight, enabled) == 0x60);
static_assert(NN_OFFSETOF(EnvLight, viewCount) == 0x1c8);
static_assert(NN_OFFSETOF(EnvLight, pViewDirections) == 0x1d0);

/// The leaves' shadow projector ([scene+0xa18], a ProjectorParam object)
struct EnvProjector {
    u8 reserved000[0x138] = {};
    nn::util::Float3 viewPos{};      // +0x138
    u8 reserved144[0x1c] = {};
    nn::util::Float3 viewAt{};       // +0x160
};
static_assert(NN_OFFSETOF(EnvProjector, viewPos) == 0x138);
static_assert(NN_OFFSETOF(EnvProjector, viewAt) == 0x160);

/// The sky's distance fog ([scene+0x9f0])
struct EnvSkyFog {
    u8 reserved00[0x118] = {};
    f32 start = 0.0f;                // +0x118
    u8 reserved11c[0x1c] = {};
    f32 end = 0.0f;                  // +0x138
    u8 reserved13c[0x3c] = {};
    nn::util::Float4 color{};        // +0x178: w: the density
};
static_assert(NN_OFFSETOF(EnvSkyFog, start) == 0x118);
static_assert(NN_OFFSETOF(EnvSkyFog, end) == 0x138);
static_assert(NN_OFFSETOF(EnvSkyFog, color) == 0x178);

/// The scene's light slots ([scene+0x9a8]), named by the lights of EnvObjMgrParam's list (dir_main, dir_chara, ...)
/// that env_light_set_fill puts there: the character lights by the palette's values, the rest by the list's order
/// (inferred).
struct EnvLights {
    const EnvLightState* pMain = nullptr;    // +0x0 (an EnvLight)
    const EnvLight* pChara = nullptr;  // +0x8
    const EnvLight* pCharaSub = nullptr;     // +0x10
    const EnvLight* pCharaFieldObj = nullptr;  // +0x18
    const EnvLight* pCharaItem = nullptr;    // +0x20
    const EnvLight* pCharaItemSub = nullptr;  // +0x28
    const EnvLight* pCloudProjector = nullptr;  // +0x30
    const EnvLight* pStaticShadow = nullptr;  // +0x38
    const EnvLight* pAddSpec = nullptr;  // +0x40: its direction is blended with the main light's
};
static_assert(sizeof(EnvLights) == 0x48);

/// A texture of an area, ready to be read
struct FluidAreaSampler {
    agl::TextureSamplerData sampler;   // a texture sampler
    s32 isThere = 0;                   // +0xf8: more than 0
    u8 reservedfc[4] = {};
};
static_assert(sizeof(FluidAreaSampler) == 0x100);

/// EnvFluid::flags
enum class EnvFluidFlag : u32 {
    None = 0,
    Highest = 1u << 0,                 // the area's quality is taken
    Stopped = 1u << 1,                 // no step
    Run = 1u << 3,                     // the simulation runs this frame
    DrawsFog = 1u << 6,
    DrawsDepth = 1u << 7,   // the volume's depth, for the fog
    HasHeightMap = 1u << 9,
    FogEnabled = 1u << 10,
    DrawsVolume = 1u << 12,   // (meaning U: needed for the two above)
    OcarinaEvent = 1u << 13,   // the "Dm_SY_Ocarina" event runs
    Resting = 1u << 14,   // the grid is left where it is
    NoStep = 1u << 15,
    StopOnce = 1u << 18,   // Stopped for one update
    Heatmap = 1u << 20,   // the simulation's cIsEnableHeatmap
    Unk21 = 1u << 21,   // (meaning U: a last step of the simulation)
    SineTime = 1u << 22,
    LargeGrid = 1u << 23,
    Reset = 1u << 25,                                    // another area
    LayerChanged = 1u << 26,                             // another layer of the height map
    Rebased = 1u << 27,                                  // the grid moved
};
NN_UTIL_ENUM_FLAGS(EnvFluidFlag)

/// The fluid ([scene+0xb68], docs/graphics/fluid.md).
struct EnvFluid {
    static constexpr u32 AreaCount = 4;
    static constexpr u32 ForceCount = 5;
    static constexpr u32 DrawnTextureCount = 3;          // of an area

    u8 reserved00[8] = {};
    EnvFluidFlag flags = EnvFluidFlag::None;  // +0x8
    u8 reserved0c[0x24] = {};
    u8 enabled = 0;                  // +0x30
    u8 reserved31[7] = {};
    const agl::ShaderProgram* pSimulationProgram = nullptr;   // +0x38
    const agl::ShaderProgram* pVolumeProgram = nullptr;   // +0x40: what draws the volume
    u8 reserved48[4] = {};
    f32 vorticity = 0.0f;            // +0x4c: the simulation's cVorticity without wind
    f32 unk50 = 0.0f;                // +0x50
    f32 velocityDamping = 0.0f;      // +0x54: cRawVelocityDamping (cVelocityDamping: to the power of the step rate)
    f32 unk58 = 0.0f;                // +0x58
    f32 unk5c = 0.0f;                // +0x5c: of the wind's x and z
    f32 unk60 = 0.0f;                // +0x60: and its y
    f32 vorticityByWindSpeed = 0.0f; // +0x64: added to cVorticity for each unit of the wind's speed
    f32 unk68 = 0.0f;                // +0x68
    f32 unk6c = 0.0f;                // +0x6c
    f32 unk70 = 0.0f;                // +0x70
    f32 cameraRadius = 0.0f;         // +0x74: unless the area has its own
    u32 viewCount = 0;               // +0x78
    u8 pad7c[4] = {};
    FluidView* pViews = nullptr;     // +0x80
    u32 registeredAreaCount = 0;     // +0x88
    s32 activeArea = 0;              // +0x8c
    s32 topPriority = 0;             // +0x90: -1: no area
    f32 layerHeight = 0.0f;          // +0x94: where the height map's layer is used from, -1: none
    f32 layerDistance = 0.0f;        // +0x98: from the focus
    u8 reserved9c[4] = {};
    FluidArea areas[AreaCount];      // +0xa0
    u8 reserved920[0x220] = {};
    FluidAreaSampler areaTextures[AreaCount][FluidArea::TextureCount];   // +0xb40
    FluidPushQueue forceQueues[ForceCount];   // +0x2340: the forces' pushes (their blocks +0x2348 on)
    u8 reserved2840[0x20] = {};
    f32 gridWords[8] = {};           // +0x2860: written by Update
    const u8* pNoise = nullptr;      // +0x2880: its second texture sampler is the one read
    u32 resolution = 0;              // +0x2888: of the grid
    u32 projectionLoopCount = 0;     // +0x288c
    s32 layer = 0;                   // +0x2890: of the height map, -1: none
    u8 wasEventPlaying = 0;          // +0x2894: in the last update (VfxGsysState::Flag_EventPlays)
    u8 heightMapLayer[2] = {};       // +0x2895: an unaligned u16 (the height map's layer, and whether it is given)
    u8 reserved2897 = 0;
    s32 eventArea = 0;               // +0x2898: instead of the active one
    u8 usesEventArea = 0;            // +0x289c
    u8 reserved289d[3] = {};
    f32 eventTime = 0.0f;            // +0x28a0: how long the event has run
    f32 layerBottom = 0.0f;          // +0x28a4
    u8 reserved28a8[0x58] = {};

    FluidArea& GetActiveArea() {
        const u32 index = static_cast<u32>(usesEventArea != 0 ? eventArea : activeArea);
        return areas[index < AreaCount ? index : 0];
    }

    void Update(RmModelScene* pModelScene, EnvView* pView);   // fluid_update
};
static_assert(NN_OFFSETOF(EnvFluid, flags) == 0x8);
static_assert(NN_OFFSETOF(EnvFluid, areas) == 0xa0);
static_assert(NN_OFFSETOF(EnvFluid, pVolumeProgram) == 0x40);
static_assert(NN_OFFSETOF(EnvFluid, pSimulationProgram) == 0x38);
static_assert(NN_OFFSETOF(EnvFluid, areaTextures) == 0xb40);
static_assert(NN_OFFSETOF(EnvFluid, forceQueues) == 0x2340);
static_assert(NN_OFFSETOF(EnvFluid, pNoise) == 0x2880);
static_assert(NN_OFFSETOF(EnvFluid, gridWords) == 0x2860);
static_assert(NN_OFFSETOF(EnvFluid, layerBottom) == 0x28a4);
static_assert(NN_OFFSETOF(EnvFluid, heightMapLayer) == 0x2895);
static_assert(sizeof(EnvFluid) == 0x2900);

struct EnvB90 {
    u8 reserved00[0x18] = {};
    f32 unk18 = 0.0f;                // +0x18
    u8 reserved1c[0xc] = {};
    f32 unk28 = 0.0f;                // +0x28
    u8 reserved2c[4] = {};
};
static_assert(NN_OFFSETOF(EnvB90, unk28) == 0x28);

/// EnvC10::flags
enum class EnvC10Flag : u8 {
    None = 0,
    KeepOcarinaEvent = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(EnvC10Flag)

/// [scene+0xc10]: phase 4's tail call object; the stage section and phase 1 write it.
struct EnvC10 {
    u8 reserved00[0x20] = {};
    u8 modeNot1 = 0;                 // +0x20
    u8 reserved21[2] = {};
    u8 entryIndex = 0;               // +0x23
    EnvC10Flag flags = EnvC10Flag::None;  // +0x24
    u8 modeIs2 = 0;                  // +0x25
    u8 modeNot3 = 0;                 // +0x26
    u8 ocarinaEvent = 0;             // +0x27
    u8 reserved28[4] = {};
    u8 unk2c = 0;                    // +0x2c
    u8 reserved2d[3] = {};
    f32 ocarinaEventValue = 0.0f;    // +0x30
    f32 ocarinaEventRange = 0.0f;    // +0x34
    u32 entryCount = 0;              // +0x38
    u8 pad3c[4] = {};

    GUEST_REPLACE(env_c10_view_update) void Update(u32 viewIndex);   // (phase 4)
};
static_assert(NN_OFFSETOF(EnvC10, modeNot1) == 0x20);
static_assert(NN_OFFSETOF(EnvC10, flags) == 0x24);
static_assert(NN_OFFSETOF(EnvC10, ocarinaEvent) == 0x27);
static_assert(NN_OFFSETOF(EnvC10, unk2c) == 0x2c);
static_assert(NN_OFFSETOF(EnvC10, ocarinaEventRange) == 0x34);

struct EnvBe8;
struct LocalShadowLight;
struct LocalShadowManager;

/// EnvBa0::flags
enum class EnvBa0Flag : u32 {
    None = 0,
    NewActors = 1u << 0,                                     // the actors' attachments are looked after
    NewModels = 1u << 1,                                     // the models get their environment objects
    FreeAttachments = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(EnvBa0Flag)

/// [scene+0xba0]: phase 4's object (its blocks at +0x1c830 / +0x1c8c0 go to the view blocks' update)
struct EnvBa0 {
    /// A view's camera words
    struct View {
        const sead::Camera* pCamera = nullptr;               // +0x0
        sead::PerspectiveProjection* pProjection = nullptr;  // +0x8: null: the view's projection is of another class
        const ViewCamera* pFrustum = nullptr;                // +0x10
        const GridOccluder* pOccluder = nullptr;             // +0x18: the view's
        nn::util::Float3 position{};                         // +0x20
        nn::util::MatrixRowMajor4x4f viewProjection{};       // +0x2c
        f32 halfHeight = 0.0f;                               // +0x6c: at depth 1
        f32 halfWidth = 0.0f;                                // +0x70
        f32 deltaTime = 0.0f;                                // +0x74
        f32 offsetX = 0.0f;                                  // +0x78: the off-centre offset at depth 1
        f32 offsetY = 0.0f;                                  // +0x7c
        u32 index = 0;                                       // +0x80
        u8 pad84[4] = {};
    };

    static constexpr s32 MaxRules = 0x180;

    u8 reserved00[8] = {};
    nn::os::MutexType mutex;                     // +0x8
    const RmModelScene* pModelScene = nullptr;   // +0x28
    EnvBa0Flag flags = EnvBa0Flag::None;         // +0x30
    u8 reserved34[0x24] = {};
    void* pLightPools[5] = {};                   // +0x58: the pools the effects' lights come from (f_82bea580)
    u8 reserved80[0xa0] = {};
    nn::os::MutexType attachmentMutex;           // +0x120
    u8 reserved140[0x10] = {};
    sead::PtrArray<ActorAttachment> freeAttachments{};   // +0x150: the next one last
    sead::PtrArray<ActorAttachment> attachments{};       // +0x160: those in use
    u8 reserved170[0x270] = {};
    ActorAttachmentRule rules[MaxRules];         // +0x3e0
    s32 ruleCount = 0;                           // +0x93e0
    u8 reserved93e4[0xd050 - 0x93e4] = {};
    PointerRing<EnvLightFade> lightFades;        // +0xd050
    u8 reservedD078[0x18] = {};
    PointerRing<EnvSceneLightFade> sceneLightFades;   // +0xd090
    u8 reservedD0b8[0x18] = {};
    u32 viewCount = 0;                           // +0xd0d0
    u8 padD0d4[4] = {};
    View* pViews = nullptr;                      // +0xd0d8
    u8 reservedD0e0[0xf530 - 0xd0e0] = {};
    u32 actorPauseCount = 0;                     // +0xf530: not 0: the actors' attachments stay as they are
    u8 padF534[4] = {};
    const ParamResource<void>* pLightTimeResource = nullptr;   // +0xf538
    sead::PtrArray<LightTimeTable> lightTimeTables{};          // +0xf540
    u8 reservedF550[0x1c760 - 0xf550] = {};
    nn::os::MutexType lightTimeMutex;            // +0x1c760
    u8 reserved1c780[0x90] = {};
    agl::ViewFrustumCluster* pCluster = nullptr; // +0x1c810
    EnvObjectElementBlock* pElements = nullptr;  // +0x1c818
    EnvObjectBounds* pBounds = nullptr;          // +0x1c820
    s32 elementCount = 0;                        // +0x1c828
    u8 pad1c82c[4] = {};
    agl::ShaderStorageBlock elementBlock;   // +0x1c830
    agl::ShaderStorageBlock boundsBlock;    // +0x1c8c0

    /// Takes the attachment from its actor and frees it (f_807857f0)
    void FreeAttachment(ActorAttachment& attachment);
    /// The environment objects of a model's units (f_80836d80 and f_800370a0; not ported)
    void RemoveModelObjects(ModelUnitGroup& group);
    void AddModelObjects(ModelUnitGroup& group);
    ActorAttachment* TakeAttachment();
    /// The attachment of an actor that is seen in the frame (the part of f_8002b300 under the mutex)
    void UpdateActor(SceneActor& actor, const ModelUnit& model, u32 frame);

private:
    void FreeAllAttachments(const SceneModelManager& models);
    void UpdateAttachments(const EnvBe8& actors, f32 step);
    void ReturnAttachment(ActorAttachment& attachment);
    void AddModelUnits(ModelUnitRegistry& registry);
    void UpdateLightFades(f32 step);
    void UpdateSceneLightFades(f32 step);
    void UpdateLightTimeTables(s32 time);
    /// False: there is no list of actors
    bool UpdateActors(const EnvBe8& actors);
    /// A listener's objects are taken from the attachment (f_80785a30 of the scene's objects of one type; not ported)
    void RemoveAttachmentObjects(ActorAttachment& attachment);

public:
    /// The frame's step (f_80356530)
    void UpdateFrame(const EnvBe8& actors, s32 time);
    /// The local shadows' lights into the element block (f_803521d0)
    GUEST_REPLACE(blocks_local_shadow_lights) void WriteLights(u32 viewIndex, LocalShadowManager& localShadow);

private:
    void WriteLight(LocalShadowLight& light, const LocalShadowManager& manager);
};

static_assert(NN_OFFSETOF(EnvBa0, pLightPools) == 0x58);
static_assert(NN_OFFSETOF(EnvBa0, attachmentMutex) == 0x120);
static_assert(NN_OFFSETOF(EnvBa0::View, position) == 0x20);
static_assert(NN_OFFSETOF(EnvBa0::View, viewProjection) == 0x2c);
static_assert(NN_OFFSETOF(EnvBa0::View, halfHeight) == 0x6c);
static_assert(NN_OFFSETOF(EnvBa0::View, index) == 0x80);
static_assert(sizeof(EnvBa0::View) == 0x88);
static_assert(NN_OFFSETOF(EnvBa0, pModelScene) == 0x28);
static_assert(NN_OFFSETOF(EnvBa0, pViews) == 0xd0d8);
static_assert(NN_OFFSETOF(EnvBa0, attachmentMutex) == 0x120);
static_assert(NN_OFFSETOF(EnvBa0, freeAttachments) == 0x150);
static_assert(NN_OFFSETOF(EnvBa0, rules) == 0x3e0);
static_assert(NN_OFFSETOF(EnvBa0, ruleCount) == 0x93e0);
static_assert(NN_OFFSETOF(EnvBa0, lightFades) == 0xd050);
static_assert(NN_OFFSETOF(EnvBa0, sceneLightFades) == 0xd090);
static_assert(NN_OFFSETOF(EnvBa0, lightTimeTables) == 0xf540);
static_assert(NN_OFFSETOF(EnvBa0, lightTimeMutex) == 0x1c760);
static_assert(NN_OFFSETOF(EnvBa0, pCluster) == 0x1c810);
static_assert(NN_OFFSETOF(EnvBa0, elementBlock) == 0x1c830);

struct EnvSmallViewBlock;
struct RenderQueue;
struct RecordPool;   // gsys_LocalShadow.h
class RenderPipeline;

/// The small view blocks' owner ([scene+0xc18]).
struct EnvViewBlocks {
    u8 reserved00[0x18] = {};
    s32 blockCount = 0;              // +0x18
    u8 pad1c[4] = {};
    EnvSmallViewBlock* const* ppBlocks = nullptr;   // +0x20
    RmMutex mutex;                   // +0x28
    u8 refresh = 0;                  // +0x48: 1: the probe is captured again
    u8 pad49[3] = {};
    u32 recordsTaken = 0;            // +0x4c: the scene shape list's records (zeroed each frame)
    RecordPool* pRecordPool = nullptr;   // +0x50: the pool they come from
    RenderQueue* pQueue = nullptr;   // +0x58: the list the casters' lists append to (ShadowListPassFlag::kSceneShapeList)

    /// The frame's step (f_80353460)
    void BeginFrame(RenderPipeline& pipeline);
    void Update(EnvView* pView, agl::ShaderStorageBlock* pElementData, agl::ShaderStorageBlock* pBoundingData);   // f_80499c70
};
static_assert(NN_OFFSETOF(EnvViewBlocks, ppBlocks) == 0x20);
static_assert(NN_OFFSETOF(EnvViewBlocks, mutex) == 0x28);

/// The volume fog's scene context ([[scene+0xc50]+0x1250]).
struct EnvVolumeFogContext {
    nn::util::MatrixRowMajor4x4f view{};                // +0x000
    nn::util::MatrixRowMajor4x4f projection{};          // +0x040
    nn::util::MatrixRowMajor4x4f inverseView{};         // +0x080
    nn::util::MatrixRowMajor4x4f inverseProjection{};   // +0x0c0
    nn::util::MatrixRowMajor4x4f previousView{};        // +0x100
    nn::util::MatrixRowMajor4x4f previousProjection{};  // +0x140
    f32 startDistance = 0.0f;            // +0x180: at least 0.01
    f32 endDistance = 0.0f;              // +0x184
    f32 clock = 0.0f;                    // +0x188
    f32 zPower = 0.0f;                   // +0x18c
    nn::util::Float3 lightColor{};       // +0x190: times the main light's intensity
    f32 mainLightScale = 0.0f;           // +0x19c: EnvVolumeFog::mainLightScale
    nn::util::Float3 lightDirection{};   // +0x1a0
    f32 previousZPower = 0.0f;           // +0x1ac
    nn::util::Float4 probeLightScales{};  // +0x1b0: EnvVolumeFog's
    u32 areaCount = 0;                   // +0x1c0
    u32 frame = 0;                       // +0x1c4
    u32 usesHistory = 0;                 // +0x1c8
    u32 unk1cc = 0;                      // +0x1cc
    nn::util::Float4 heightMapParam0{};  // +0x1d0
    nn::util::Float4 heightMapParam1{};  // +0x1e0
    nn::util::Float3 wind{};             // +0x1f0
    f32 exposureRatio = 0.0f;            // +0x1fc
};
static_assert(NN_OFFSETOF(EnvVolumeFogContext, startDistance) == 0x180);
static_assert(NN_OFFSETOF(EnvVolumeFogContext, areaCount) == 0x1c0);
static_assert(NN_OFFSETOF(EnvVolumeFogContext, heightMapParam0) == 0x1d0);
static_assert(sizeof(EnvVolumeFogContext) == 0x200);

struct RmViewRecord;

/// What the volume fog's composite reads besides the volumes (its program's option 0)
enum class VolumeFogComposite : u32 {
    ColorAndDepth = 0,   // the view's colour and depth targets
    Color = 1,           // its colour target
    Quarter = 2,         // the main pipeline's quarter target (after a barrier)
};

/// EnvVolumeFog::flags
enum class EnvVolumeFogFlag : u32 {
    None = 0,
    Off = 1u << 0,
    History = 1u << 1,
    AreaStorages = 1u << 2,  // the view's two storage blocks are read, when the scene lets it
    OcclusionData = 1u << 3,  // the occlusion depth is read, when it was drawn
};
NN_UTIL_ENUM_FLAGS(EnvVolumeFogFlag)

/// The volume fog ([scene+0xc50], volume_fog_update).
struct EnvVolumeFog {
    static constexpr s32 AreaCountMax = 32;
    static constexpr s32 ImageCount = 2;                // of a volume: the frame's and the last one's

    u8 reserved0000[8] = {};
    const agl::ShaderProgram* pProgram = nullptr;   // +0x08
    const agl::ShaderProgram* pDrawProgram = nullptr;   // +0x10: the composite's; its variations hold the programs
    u8 enabled = 0;                            // +0x18
    u8 wasEnabled = 0;                         // +0x19: in the last frame
    u8 reserved001a[2] = {};
    s32 framesWithoutHistory = 0;              // +0x1c
    u8 needsSort = 0;                          // +0x20
    u8 drewVolumes = 0;                        // +0x21: 1: the volumes were drawn since the last update (it counts a
                                               // frame without history down)
    u8 reserved0022[2] = {};
    EnvVolumeFogFlag flags = EnvVolumeFogFlag::None;  // +0x24
    s32 imageIndex = 0;                        // +0x28: 0 and 1 in turn
    u8 reserved002c[4] = {};
    agl::TextureData volumesA[ImageCount];   // +0x30
    agl::TextureData volumesB[ImageCount];   // +0x1b0
    agl::TextureData volumesC[ImageCount];   // +0x330
    agl::TextureData mediumA;        // +0x4b0: of half the size
    agl::TextureData mediumB;        // +0x570
    agl::TextureData density;        // +0x630
    agl::TextureData filtered;       // +0x6f0
    agl::TextureSamplerData textureA;          // +0x7b0: the shown volumes
    agl::TextureSamplerData textureB;          // +0x8a8
    agl::TextureSamplerData textureC;          // +0x9a0
    agl::TextureSamplerData unkA98;            // +0xa98: the volumes are made with it
    agl::TextureSamplerData textureD;          // +0xb90: the views read it with the shown volumes
    f32 clock = 0.0f;                          // +0xc88
    u32 frame = 0;                             // +0xc8c
    VolumeFogRecord sceneRecord;               // +0xc90
    EnvFogRecord fogSets[5];                   // +0xe30
    u8 reserved1074[4] = {};
    PointerRing<VolumeFogRecord> addedAreas;     // +0x1078
    PointerRing<VolumeFogRecord> removedAreas;   // +0x10a0
    s32 areaCount = 0;                         // +0x10c8
    s32 areaCapacity = 0;                      // +0x10cc
    VolumeFogRecord** ppAreas = nullptr;       // +0x10d0
    VolumeFogRecord* pAreaPool = nullptr;      // +0x10d8
    u64 freeAreas = 0;                         // +0x10e0: the first free area's index, above it a change count
    nn::util::MatrixRowMajor4x4f previousView{};         // +0x10e8
    nn::util::MatrixRowMajor4x4f previousProjection{};   // +0x1128
    nn::util::Float3 resScale{};               // +0x1168: the volumes' resolution scale (their dispatches' sizes)
    nn::util::Float3 lastResScale{};           // +0x1174: the last frame's
    nn::util::Float3 resScaleMode1{};          // +0x1180: in mode 1 (volumeFogResScale1)
    nn::util::Float3 resScaleDefault{};        // +0x118c: in the other modes (volumeFogResScale)
    nn::util::Float3 wind{};                   // +0x1198: the way it went
    f32 zPowerSpeed = 0.0f;                    // +0x11a4
    f32 zPower = 0.0f;                        // +0x11a8
    f32 previousZPower = 0.0f;                 // +0x11ac
    f32 nearRatio = 0.0f;                      // +0x11b0: of the cascade words below nearDistance, -1: not counted
    f32 exposureRatio = 0.0f;                  // +0x11b4
    f32 ev = 0.0f;                             // +0x11b8
    f32 previousEv = 0.0f;                     // +0x11bc
    f32 lightScale = 0.0f;                     // +0x11c0: the main light's intensity times 2^ev
    f32 previousLightScale = 0.0f;             // +0x11c4
    agl::UniformBlock contextBlock;            // +0x11c8
    EnvVolumeFogContext* pContext = nullptr;   // +0x1250: a VolumeFogSceneContext
    f32 startDistance = 0.0f;                        // +0x1258
    f32 endDistance = 0.0f;                        // +0x125c
    f32 nearRatioThreshold = 0.0f;             // +0x1260: a larger nearRatio raises the z power
    f32 nearDistance = 0.0f;                   // +0x1264: the cascades' fog words below it are near
    u8 usesFixedZPower = 0;                    // +0x1268
    u8 reserved1269[3] = {};
    f32 fixedZPower = 0.0f;                    // +0x126c
    f32 modelVisibilityScale = 0.0f;           // +0x1270
    // +0x1274: 1: the item's adhocFogDensityCopy is 0 (the volume fog is on)
    u8 clearsAdhocFog = 0;
    u8 clearsScatterFog = 0;                   // +0x1275: 1: skyFogCopy's scatterFogDensity is 0
    u8 unk1276 = 0;                            // +0x1276
    u8 usesOwnLightColor = 0;                  // +0x1277
    nn::util::Float3 ownLightColor{};          // +0x1278
    f32 unk1284 = 0.0f;                        // +0x1284
    f32 mainLightScale = 0.0f;                 // +0x1288: the main light's scale in the fog (the world's)
    nn::util::Float4 probeLightScales{};       // +0x128c
    u8 reserved129c[0x64] = {};

    void Update(RmModelScene* pModelScene, EnvView* pView);   // volume_fog_update
    /// The fog laid over the view's colour with the shown volumes, its inputs by the composite (volume_fog_draw)
    GUEST_REPLACE(volume_fog_draw) void Draw(agl::DrawHolder& holder, RmViewRecord& view, VolumeFogComposite composite);
};
static_assert(NN_OFFSETOF(EnvVolumeFog, fogSets) == 0xe30);
static_assert(NN_OFFSETOF(EnvVolumeFog, enabled) == 0x18);
static_assert(NN_OFFSETOF(EnvVolumeFog, volumesA) == 0x30);
static_assert(NN_OFFSETOF(EnvVolumeFog, mediumA) == 0x4b0);
static_assert(NN_OFFSETOF(EnvVolumeFog, textureA) == 0x7b0);
static_assert(NN_OFFSETOF(EnvVolumeFog, unkA98) == 0xa98);
static_assert(NN_OFFSETOF(EnvVolumeFog, clock) == 0xc88);
static_assert(NN_OFFSETOF(EnvVolumeFog, addedAreas) == 0x1078);
static_assert(NN_OFFSETOF(EnvVolumeFog, freeAreas) == 0x10e0);
static_assert(NN_OFFSETOF(EnvVolumeFog, contextBlock) == 0x11c8);
static_assert(NN_OFFSETOF(EnvVolumeFog, ownLightColor) == 0x1278);
static_assert(NN_OFFSETOF(EnvVolumeFog, resScale) == 0x1168);
static_assert(NN_OFFSETOF(EnvVolumeFog, zPower) == 0x11a8);
static_assert(NN_OFFSETOF(EnvVolumeFog, pContext) == 0x1250);
static_assert(NN_OFFSETOF(EnvVolumeFog, clearsAdhocFog) == 0x1274);
static_assert(sizeof(EnvVolumeFog) == 0x1300);

struct WaterSurfaceRecord;       // gsys_Water.h
struct WaterSurfaceParamHolder;  // gsys_Water.h

/// The water surface simulation ([scene+0xc58], "water_surface_simulation"; gsys_Water.h).
struct EnvWaterSurface {
    static constexpr u32 Flag_Variation3 = 1u << 2;   // the substeps take variation 3 (else 2)
    static constexpr u32 Flag_Run = 1u << 3;          // the update ran (its gate clears it)
    static constexpr u32 Flag_Paused = 1u << 4;       // the last update had no time step
    static constexpr u32 Flag_Unk5 = 1u << 5;         // (set by the set-up)
    static constexpr u32 Flag_Unk6 = 1u << 6;

    u8 reserved000[8] = {};
    u32 flags = 0;                                           // +0x008: Flag_*
    u8 state = 0;                                            // +0x00c: 1: set up
    u8 reserved00d[0x13] = {};
    u32 viewCount = 0;                                       // +0x020
    u8 pad024[4] = {};
    WaterSurfaceRecord* pRecords = nullptr;                  // +0x028: a record per view
    u8 reserved030[0x190] = {};
    nn::util::Float4 words{};                                // +0x1c0: the grid's origin / 16 (x, z), 1/16, 1/16
    u8 reserved1d0[0x10] = {};
    f32 time = 0.0f;                                         // +0x1e0: the steps' sum
    f32 timer = 0.0f;                                        // +0x1e4: how long the simulation still runs
    const WaterSurfaceParamHolder* pParamHolder = nullptr;   // +0x1e8

    void Update(RmModelScene* pModelScene, EnvView* pView);   // water_surface_sim_update: UpdateWaterSurface is its port
};
static_assert(NN_OFFSETOF(EnvWaterSurface, pRecords) == 0x028);
static_assert(NN_OFFSETOF(EnvWaterSurface, words) == 0x1c0);
static_assert(NN_OFFSETOF(EnvWaterSurface, timer) == 0x1e4);
static_assert(NN_OFFSETOF(EnvWaterSurface, pParamHolder) == 0x1e8);

/// A texture's view (sampler)
struct SlotTextureView : agl::TextureSamplerData {};

/// [sky+0x528]: the sky's record of one view.
struct EnvSkyFogSettings {
    u8 enabledA = 0;                 // +0x0
    u8 isDrawn = 0;                  // +0x1: the sky is drawn
    u8 enabledB = 0;                 // +0x2
    u8 effectiveBelowHorizon = 0;    // +0x3: the atmosphere block's
    u8 reserved04[4] = {};
    union {
        SlotTextureView texture;     // +0x8: the views' slot kUser0
        agl::TextureSamplerData table;
    };
    agl::TextureSamplerData tableB;  // +0x100: two more (GetTableB, GetTableC)
    agl::TextureSamplerData tableC;  // +0x1f8
    u8 reserved2f0[0x468 - 0x2f0] = {};
    agl::TextureSamplerData* pTexture8 = nullptr;   // +0x468: the sky's, or none
    agl::TextureSamplerData* pTexture9 = nullptr;   // +0x470: the same
    f32 cloudParam = 0.0f;                          // +0x478: the sky program's
    u8 reserved47c[4] = {};
    agl::UniformBlock atmosphereBlock;  // +0x480: (GetAtmosphereBlock)
    u32 atmosphereBlockCopy = 0;     // +0x508: its current copy
    u8 reserved50c[4] = {};
    agl::RenderBuffer buffer;        // +0x510: (GetBuffer)
    agl::TargetData target;          // +0x578: (GetTarget); the tables are drawn with it
    agl::TargetData secondTarget;    // +0x680: the buffer's second colour target (the sky's bake)
    agl::TextureSamplerData samplers[3];   // +0x788: what the sky's bake samples
    u8 reservedA70[0xb68 - 0xa70] = {};
    u8 usedTargets = 0;              // +0xb68: a bit for each target of the buffer
    u8 reservedB69[7] = {};
    f32 cameraRadius = 0.0f;         // +0xb70: the camera's distance from the planet's centre, in km
    f32 horizonCosine = 0.0f;               // +0xb74: from the camera

    EnvSkyFogSettings() : table() {}
    agl::UniformBlock& GetAtmosphereBlock() { return atmosphereBlock; }
    agl::TextureSamplerData& GetTableB() { return tableB; }
    agl::TextureSamplerData& GetTableC() { return tableC; }
    agl::RenderBuffer& GetBuffer() { return buffer; }
    agl::TargetData& GetTarget() { return target; }
    agl::TargetData& GetTarget(u32 slot) { return slot == 0 ? target : secondTarget; }
};
static_assert(NN_OFFSETOF(EnvSkyFogSettings, tableC) == 0x1f8);
static_assert(NN_OFFSETOF(EnvSkyFogSettings, pTexture8) == 0x468);
static_assert(NN_OFFSETOF(EnvSkyFogSettings, cloudParam) == 0x478);
static_assert(NN_OFFSETOF(EnvSkyFogSettings, buffer) == 0x510);
static_assert(NN_OFFSETOF(EnvSkyFogSettings, target) == 0x578);
static_assert(NN_OFFSETOF(EnvSkyFogSettings, secondTarget) == 0x680);
static_assert(NN_OFFSETOF(EnvSkyFogSettings, samplers) == 0x788);
static_assert(NN_OFFSETOF(EnvSkyFogSettings, usedTargets) == 0xb68);
static_assert(NN_OFFSETOF(EnvSkyFogSettings, atmosphereBlock) == 0x480);
static_assert(NN_OFFSETOF(EnvSkyFogSettings, atmosphereBlockCopy) == 0x508);
static_assert(NN_OFFSETOF(EnvSkyFogSettings, cameraRadius) == 0xb70);
static_assert(sizeof(EnvSkyFogSettings) == 0xb78);
static_assert(NN_OFFSETOF(EnvSkyFogSettings, horizonCosine) == 0xb74);

/// A record of [scene+0xca8] (0x388 bytes): the first is the tone mapping's grading
struct EnvCa8Record {
    u8 reserved000[0x88] = {};
    agl::UniformBlock block;                 // +0x088: the grading's block
    u8 reserved110[8] = {};
    agl::TextureSamplerData sampler;         // +0x118: the grading's texture
    u8 reserved210[0x380 - 0x210] = {};
    f32 unk380 = 0.0f;               // +0x380
    u8 reserved384[4] = {};
};
static_assert(NN_OFFSETOF(EnvCa8Record, block) == 0x88);
static_assert(NN_OFFSETOF(EnvCa8Record, sampler) == 0x118);
static_assert(sizeof(EnvCa8Record) == 0x388);

/// The exposure of the views (the scene's +0xbb8; its first part)
struct EnvExposure {
    struct View {
        void* pTextureA = nullptr;
        void* pTextureB = nullptr;
    };

    s32 viewCount = 0;             // +0x00
    u8 reserved04[4] = {};
    const View* pViews = nullptr;  // +0x08: null: none
    f32 scale = 1.0f;              // +0x10
};
static_assert(NN_OFFSETOF(EnvExposure, pViews) == 0x08);
static_assert(NN_OFFSETOF(EnvExposure, scale) == 0x10);

struct EnvCa8 {
    u8 reserved00[0x1c0] = {};
    u32 recordCount = 0;             // +0x1c0
    u8 pad1c4[4] = {};
    EnvCa8Record* pRecords = nullptr;  // +0x1c8
    u8 reserved1d0[0x18] = {};
    u8 flags = 0;                    // +0x1e8: bit 0 to RmL1a70's flags bit 12

    void Update(u32 viewIndex);      // f_80493950
};
static_assert(NN_OFFSETOF(EnvCa8, pRecords) == 0x1c8);
static_assert(NN_OFFSETOF(EnvCa8, flags) == 0x1e8);

/// A shadow caster object (the cast's result): its two values (meaning unknown: they replace phase 1's split divisor
/// and its scale). The engine's virtual functions (vtable +0x30, +0x20).
struct EnvShadowCaster {
    f32 GetUnk30() const;
    f32 GetUnk20() const;
};

struct EnvCf8 {
    u8 reserved00[0x528] = {};
    f32 ssaoDistance = 0.0f;         // +0x528: where the ambient occlusion ends (25 in the captures)
};
static_assert(NN_OFFSETOF(EnvCf8, ssaoDistance) == 0x528);

/// [model scene+0x1a58] (game logic).
struct EnvA58 {
    u8 reserved00[0x148] = {};
    u8 unk148 = 0;                   // +0x148
    u8 reserved149[0x5f] = {};
    u8 isOn = 0;                     // +0x1a8: 1
    u8 reserved1a9[0x5f] = {};
    f32 ocarinaEventValue = 0.0f;    // +0x208
    u8 reserved20c[0x5c] = {};
    f32 unk268 = 0.0f;               // +0x268: >= 2: the event is on
    u8 reserved26c[0x3c] = {};
    f32 distance = 0.0f;             // +0x2a8: (the name is a guess)
    u8 reserved2ac[0x2c0] = {};
    f32 viewScaleX = 0.0f;           // +0x56c: of the view's target to 1920 x 1080
    f32 viewScaleY = 0.0f;           // +0x570: the same
    u8 reserved574[0xb6c] = {};
    u8 unk10e0 = 0;                  // +0x10e0: 1: the event is on
};
static_assert(NN_OFFSETOF(EnvA58, ocarinaEventValue) == 0x208);
static_assert(NN_OFFSETOF(EnvA58, isOn) == 0x1a8);
static_assert(NN_OFFSETOF(EnvA58, distance) == 0x2a8);
static_assert(NN_OFFSETOF(EnvA58, unk10e0) == 0x10e0);

/// A record of [[model scene+0x1a70]+0x1c8] (0x140 bytes).
struct EnvA70Record {
    u8 reserved00[0x128] = {};
    f32 unk128 = 0.0f;               // +0x128
    u8 reserved12c[0x14] = {};
};
static_assert(sizeof(EnvA70Record) == 0x140);

struct EnvB28 {
    u8 reserved00[0x2b0] = {};
    u8 unk2b0 = 0;                   // +0x2b0
};

/// EnvFrameViewRecord::flags
enum class EnvFrameViewRecordFlag : u32 {
    None = 0,
    SetByPhase2 = (1u << 1) | (1u << 2) | (1u << 4),
    ClearedByPhase2 = 1u << 9,
};
NN_UTIL_ENUM_FLAGS(EnvFrameViewRecordFlag)

/// A record of [model scene+0x1b70]'s list (0x53d8 bytes).
struct EnvFrameViewRecord {
    u8 reserved00[4] = {};
    EnvFrameViewRecordFlag flags = EnvFrameViewRecordFlag::None;  // +0x4
    u8 reserved08[0x53d0] = {};
};
static_assert(sizeof(EnvFrameViewRecord) == 0x53d8);

struct EnvFrameViewRecordList {
    u8 reserved00[8] = {};
    u32 recordCount = 0;                      // +0x8
    u8 pad0c[4] = {};
    EnvFrameViewRecord* pRecords = nullptr;   // +0x10
};
static_assert(NN_OFFSETOF(EnvFrameViewRecordList, pRecords) == 0x10);

/// A record of [model scene+0x3280] (0x830 bytes).
struct EnvRecord3280 {
    u8 reserved00[0x810] = {};
    u8 flags = 0;                    // +0x810: bit 0 cleared by phase 2
    u8 reserved811[0x1f] = {};
};
static_assert(sizeof(EnvRecord3280) == 0x830);

struct DofSettings;         // gsys_DofSettings.h
struct EnvPost1a48;         // gsys_WorldEnv.h
struct EnvStars;            // gsys_WorldEnv.h
struct EnvWhiteBalance;     // gsys_WhiteBalance.h
struct Ssao;                // gsys_Ssao.h
struct SunOcclusion;        // gsys_ViewSteps.h
struct EnvItemCamera;       // gsys_ViewSteps.h
struct EnvAf8;              // gsys_ViewSteps.h
struct GpuCullCamera;       // gsys_ViewSteps.h
struct SlotSource;          // gsys_Water.h
struct SlotObjectBd0;       // gsys_Water.h
struct SlotObjectBd8;       // gsys_Water.h
struct EnvC20;              // gsys_SceneJobs.h
struct EnvB08;              // gsys_SceneJobs.h
struct EnvB98;              // gsys_SceneJobs.h
struct EnvBe8;              // gsys_SceneJobs.h
struct EnvBf8;              // gsys_SceneJobs.h
struct EnvC40;              // gsys_SceneJobs.h
struct LocalShadowManager;  // gsys_LocalShadow.h
struct ScreenSpaceShadow;   // gsys_ScreenSpaceShadow.h
struct WaterVolumeObject;   // gsys_Water.h
struct SkyObjectRegistry;   // gsys_WorldEnv.h

enum class RenderingMode : u8;

/// The player / focus object *[g_84c9e740] (game logic): the scene, the player's place, the time of day and the
/// stage's rendering mode
struct EnvPlayer {
    u8 reserved00[0x1e8] = {};
    RmScene* pScene = nullptr;       // +0x1e8
    u8 reserved1f0[0xac] = {};
    nn::util::Float3 position{};     // +0x29c
    f32 height = 0.0f;               // +0x2a8: PlayerHeight
    f32 unk2ac = 0.0f;               // +0x2ac
    f32 unk2b0 = 0.0f;               // +0x2b0
    u8 reserved2b4[0x2c] = {};
    s32 time = 0;                    // +0x2e0: of the day, in seconds (any number of days)
    u8 reserved2e4 = 0;
    RenderingMode renderingMode{};   // +0x2e5
    u8 reserved2e6[3] = {};
    u8 takesOtherLodOffset = 0;      // +0x2e9: the base resolution's other LOD offset applies
};
static_assert(NN_OFFSETOF(EnvPlayer, position) == 0x29c);
static_assert(NN_OFFSETOF(EnvPlayer, renderingMode) == 0x2e5);
static_assert(NN_OFFSETOF(EnvPlayer, takesOtherLodOffset) == 0x2e9);

/// *[g_84c9e898] (game logic).
struct EnvE898 {
    static constexpr s32 StageMode3Bit = 3;

    u8 reserved00[0x4d2] = {};
    u8 flags = 0;                    // +0x4d2
};

/// A name string object: its buffer and the buffer's size (the name is cut at its end).
struct EnvNameString {
    u8 reserved00[8] = {};
    char* pBuffer = nullptr;         // +0x8
    s32 bufferSize = 0;              // +0x10
};
static_assert(NN_OFFSETOF(EnvNameString, bufferSize) == 0x10);

struct DemoSequence;

/// A demo of an event: its name, its sequence
struct EventDemo : EnvNameString {
    u8 reserved14[0x220 - 0x14] = {};
    DemoSequence* pSequence = nullptr;   // +0x220
    u8 reserved228[0x254 - 0x228] = {};
    s32 kind = 0;                        // +0x254
};
static_assert(NN_OFFSETOF(EventDemo, pSequence) == 0x220);
static_assert(NN_OFFSETOF(EventDemo, kind) == 0x254);

/// The event that plays (a cutscene): its name, its demos and the one that plays
struct PlayingEvent : EnvNameString {
    u8 reserved14[0xeb0 - 0x14] = {};
    s32 demoCount = 0;                           // +0xeb0
    u8 reservedEB4[4] = {};
    const EventDemo* const* ppDemos = nullptr;   // +0xeb8
    u8 reservedEC0[0xf18 - 0xec0] = {};
    u32 current = 0;                             // +0xf18
};
static_assert(NN_OFFSETOF(PlayingEvent, demoCount) == 0xeb0);
static_assert(NN_OFFSETOF(PlayingEvent, ppDemos) == 0xeb8);
static_assert(NN_OFFSETOF(PlayingEvent, current) == 0xf18);

/// The event manager *[g_84c9e090]
struct EventManager {
    u8 reserved00[0x68] = {};
    const PlayingEvent* pPlaying = nullptr;   // +0x68: null: none
};
static_assert(NN_OFFSETOF(EventManager, pPlaying) == 0x68);

/// A value of the named-flag table's first table (0x18 bytes).
struct NamedFlagValue {
    u8 reserved00[0x16] = {};
    u8 value = 0;                    // +0x16
    u8 reserved17 = 0;
};
static_assert(sizeof(NamedFlagValue) == 0x18);

/// An object of the second table (0x40 bytes): its value word once ready. GetReadyCount is the engine's virtual
/// (vtable +0x20).
/// An object of the named-flag table's (its class is not known, no vtable of the image is named, so nothing checks
/// the slot)
struct GUEST_CLASS() NamedFlagObject {
    const void* pVtable = nullptr;   // +0x0
    u8 reserved08[0x20] = {};
    const u32* pValue = nullptr;     // +0x28
    u8 reserved30[0x10] = {};

    /// How far its value is ready (below 1: not yet) (+0x20)
    GUEST_VIRTUAL(0x20) s32 GetReadyCount() const;
};
static_assert(NN_OFFSETOF(NamedFlagObject, pValue) == 0x28);
static_assert(sizeof(NamedFlagObject) == 0x40);

/// A slot of the tables: the key (a 32-bit name hash) and the value's index.
struct NamedFlagSlot {
    u32 key = 0;
    u32 index = 0;
};

/// The named-flag table *[g_84c9e180] (game logic): two open-addressing tables keyed by 32-bit hash.
struct NamedFlagTable {
    u8 reserved00[0x10] = {};
    u32 valueCount = 0;                         // +0x10
    u8 pad14[4] = {};
    const NamedFlagValue* pValues = nullptr;    // +0x18
    const NamedFlagSlot* pSlots = nullptr;      // +0x20
    u8 reserved28[4] = {};
    u32 slotCount = 0;                          // +0x2c
    u8 reserved30[0x40] = {};
    u32 objectCount = 0;                        // +0x70
    u8 pad74[4] = {};
    const NamedFlagObject* pObjects = nullptr;  // +0x78
    const NamedFlagSlot* pObjectSlots = nullptr;  // +0x80
    u8 reserved88[4] = {};
    u32 objectSlotCount = 0;                    // +0x8c
};
static_assert(NN_OFFSETOF(NamedFlagTable, pValues) == 0x18);
static_assert(NN_OFFSETOF(NamedFlagTable, slotCount) == 0x2c);
static_assert(NN_OFFSETOF(NamedFlagTable, objectCount) == 0x70);
static_assert(NN_OFFSETOF(NamedFlagTable, objectSlotCount) == 0x8c);

/// The release queue's filter, an object of the game's (its class is not known, no vtable of the image is named, so
/// nothing checks the slot)
struct GUEST_CLASS() ResourceReleaseFilter {
    /// Whether the resource's release is queued (+0x20)
    GUEST_VIRTUAL(0x20) bool Accepts(const GameBancParamResource* pResource) const;
};

/// The resource release queue *[g_84ca0448]: a ring of 64-bit name hashes.
struct ResourceReleaseQueue {
    u8 reserved00[0x18] = {};
    const ResourceReleaseFilter* pFilter = nullptr;   // +0x18
    u8 reserved20[0x40] = {};
    s32 capacity = 0;                                 // +0x60: a power of two
    u8 pad64[4] = {};
    u64* pRing = nullptr;                             // +0x68
    s32 head = 0;                                     // +0x70
    s32 tail = 0;                                     // +0x74
};
static_assert(NN_OFFSETOF(ResourceReleaseQueue, pFilter) == 0x18);
static_assert(NN_OFFSETOF(ResourceReleaseQueue, capacity) == 0x60);
static_assert(NN_OFFSETOF(ResourceReleaseQueue, head) == 0x70);

/// A view record of the sun shadow ([[scene+0xb30]+0x18], 0x10 bytes).
struct EnvSunViewRecord {
    static constexpr u8 Flag_Unk1 = 1u << 1;   // EnvA58::unk148 is 1

    f32 focus = 0.0f;                                 // +0x0: the focus set's
    u8 reserved04[4] = {};
    f32 shadowRatio = 0.0f;                    // +0x8: set to 1
    u8 reserved0c[2] = {};
    u8 flags = 0;                    // +0xe
    u8 reserved0f = 0;
};
static_assert(NN_OFFSETOF(EnvSunViewRecord, flags) == 0xe);
static_assert(sizeof(EnvSunViewRecord) == 0x10);

// ---- Rendering mode & banc shadow settings -----------
//
// ApplySceneRenderingMode runs when bit 1 of the scene's render flags is set (libs/docs/gsys-shadows.md "Rendering
// mode"): from the rendering mode it resets the sun shadow quality, gates the cascades, sets the skies' ground colour,
// the cube cull far distance, the exposure and the depth shadow parameters, then copies the stage's GameBancParam
// SceneShadowSetting into the scene (ApplySceneBancShadowSetting).

/// The rendering mode b[graphics+0x2e5]: the stage's GameBancParam RenderingMode, stored as the index of its name's
/// murmur3 hash among seven (gamebancparam_rendering_mode_parse). Names found for 0..2 only; the game uses MainField
/// (Hyrule Field, Kokiri Forest, Kakariko, the Sage Room) and Dungeon (the Deku Tree, Dodongo's Cavern).
enum class RenderingMode : u8 {
    MainField = 0,
    Dungeon = 1,
    Viewer = 2,
    Unnamed3 = 3,
    Unnamed4 = 4,
    Unnamed5 = 5,
    Unnamed6 = 6,
};

/// The sun shadow quality class ResetSunShadowQuality stores: 1 in the modes Dungeon and 6, 2 in the modes 4 and 5, 0
/// otherwise. What the classes select is not known.
enum class ShadowQualityClass : u8 {
    Class0 = 0,
    Class1 = 1,
    Class2 = 2,
};

struct RmGate968 {
    u8 reserved00[8] = {};
    u32 value = 0;  // +0x08
};
static_assert(NN_OFFSETOF(RmGate968, value) == 0x08);

// A shader parameter object ([scene+0x978]); its virtual functions are the engine's.
struct RmParamSet {
    const void* pVtable = nullptr;

    s32 FindParam(s32 context, const char* pName) const;  // vtable +0xe0: the parameter's index, -1: none
    void SetParam(s32 context, s32 index, f32 value);     // vtable +0x128
};

// The model scene's shadow parameters ([model scene+0x168]); the update reads the cascades' split values.
struct RmShadowParams {
    u8 reserved00[0x4e0] = {};
    u8 cascadesOn = 0;           // +0x4e0
    u8 reserved4e1[0xb27] = {};
    struct Split {
        f32 distance = 0.0f;
        u8 reserved04[0x1c] = {};
    };
    static_assert(sizeof(Split) == 0x20);
    Split splits[6];             // +0x1008: the cascades' split distances
    u8 reserved10c8[0x38] = {};
};
static_assert(NN_OFFSETOF(RmShadowParams, cascadesOn) == 0x4e0);
static_assert(NN_OFFSETOF(RmShadowParams, splits) == 0x1008);
static_assert(sizeof(RmShadowParams) == 0x1100);

struct RmL19c0 {
    u8 reserved00[0x5c4] = {};
    f32 densityScale = 0.0f;     // +0x5c4
    f32 unk5c8 = 0.0f;  // +0x5c8
};
static_assert(NN_OFFSETOF(RmL19c0, densityScale) == 0x5c4);

struct RmL1a70 {
    static constexpr s32 Flag_Ca8Bit = 12;   // EnvCa8's flags bit 0

    u8 reserved00[0x1c0] = {};
    u32 recordCount = 0;                 // +0x1c0
    u8 pad1c4[4] = {};
    EnvA70Record* pRecords = nullptr;    // +0x1c8
    u32 unk1d0 = 0;                      // +0x1d0
    u8 reserved1d4[0xa4] = {};
    u32 flags = 0;                       // +0x278
    u8 reserved27c[0x44] = {};
};
static_assert(NN_OFFSETOF(RmL1a70, pRecords) == 0x1c8);
static_assert(NN_OFFSETOF(RmL1a70, unk1d0) == 0x1d0);
static_assert(NN_OFFSETOF(RmL1a70, flags) == 0x278);

struct RmL2ed8 {
    u8 reserved00[8] = {};
    u8 flags = 0;  // +0x08
};
static_assert(NN_OFFSETOF(RmL2ed8, flags) == 0x08);

struct RmCubeCull {
    u8 reserved00[0x14] = {};
    f32 farDistance = 0.0f;          // +0x14
    u8 reserved18[0xb18] = {};
    u32 count = 0;                   // +0xb30: EnvProcedural... (the item's lastCubeIndex)
    u8 reservedB34[0xc] = {};
};
static_assert(NN_OFFSETOF(RmCubeCull, farDistance) == 0x14);
static_assert(NN_OFFSETOF(RmCubeCull, count) == 0xb30);

/// A view record's light set ([[view record+0x5f8]+0x100], 0x50 bytes).
struct RmViewShadowWords {
    nn::util::Float3 direction{};    // +0x0: the light state's direction (0, 0, 1 without one)
    f32 unk0c = 0.0f;                // +0xc
    nn::util::Float3 unk10{};        // +0x10
    f32 unk1c = 0.0f;                // +0x1c
    nn::util::Float3 color{};        // +0x20: the light state's colour x intensity (1 without one)
    f32 unk2c = 0.0f;                // +0x2c
    nn::util::Float2 unk30{};        // +0x30
    u8 reserved38[8] = {};
    f32 scale = 0.0f;                // +0x40
    f32 offset = 0.0f;               // +0x44
    f32 unk48 = 0.0f;                // +0x48: the sky source's viewDirYOffset
    f32 unk4c = 0.0f;                // +0x4c: zenithAngleScale
};
static_assert(NN_OFFSETOF(RmViewShadowWords, color) == 0x20);
static_assert(NN_OFFSETOF(RmViewShadowWords, scale) == 0x40);
static_assert(NN_OFFSETOF(RmViewShadowWords, offset) == 0x44);
static_assert(sizeof(RmViewShadowWords) == 0x50);

struct RmViewRecord;

struct RmViewShadowHolder {
    const void* pCullScene = nullptr;                 // +0x000
    const RmViewRecord* pCullView = nullptr;          // +0x008
    u8 reserved010[0x78 - 0x10] = {};
    static constexpr s32 MaxVfxGroups = 32;

    s32 vfxGroups[MaxVfxGroups];                      // +0x078: VfxGroupSet's groups, -1: none
    s32 vfxGroupCount = 0;                            // +0x0f8
    u8 reserved0fc[4];
    union {
        RmViewShadowWords* pWords = nullptr;          // +0x100
        const u32* pViewNumber;                       // +0x100
    };
};
static_assert(NN_OFFSETOF(RmViewShadowHolder, pCullView) == 0x08);
static_assert(NN_OFFSETOF(RmViewShadowHolder, vfxGroups) == 0x78);
static_assert(NN_OFFSETOF(RmViewShadowHolder, vfxGroupCount) == 0xf8);
static_assert(NN_OFFSETOF(RmViewShadowHolder, pWords) == 0x100);

struct EnvUniformBlock;   // gsys_EnvUniformBlock.h
struct RenderQueue;

/// An event of a view's pass draw (its observer's begin and end of an inline pass draw)
/// What a view's observer is told of a pass (PassDrawEvent::kind)
enum class PassDrawEventKind : s32 {
    Begin = 0,
    End = 4,
};

struct PassDrawEvent {
    agl::JobHolder* pHolder = nullptr;
    PassDrawEventKind kind = PassDrawEventKind::Begin;
    s32 passKind = 0;
    u64 reserved10 = 0;
    u64 reserved18 = 0;
    const void* pOwner = nullptr;
    const void* pOwner2 = nullptr;
};
static_assert(sizeof(PassDrawEvent) == 0x30);

/// A view's pass draw observer (an engine object; its methods are the engine's, not ported)
struct PassDrawObserver {
    bool IsEnabled();
    void Notify(const PassDrawEvent& event);
};

/// RmViewTextureState::flags
enum class RmViewTextureStateFlag : u8 {
    None = 0,
    Stale = 1u << 0,                // cleared when the slot is written (meaning U)
};
NN_UTIL_ENUM_FLAGS(RmViewTextureStateFlag)

/// A view's texture table slot's state (0x10 bytes)
struct RmViewTextureState {
    static constexpr u8 NotInTable = 0xff;

    const void* pSaved = nullptr;   // +0x00: the texture the slot had before a pass set its own (null: none)
    RmViewTextureStateFlag flags = RmViewTextureStateFlag::None;  // +0x08
    u8 tableIndex = NotInTable;       // +0x09: the texture's place in the texture tables, 0xff: none
    u8 reserved0a[6] = {};
};
static_assert(NN_OFFSETOF(RmViewTextureState, tableIndex) == 0x09);
static_assert(sizeof(RmViewTextureState) == 0x10);

/// The view's viewport object ([V+0x520])
using RmViewViewport = agl::RenderBuffer;

using RenderViewCamera = agl::ViewCamera;

/// A view's light clusters, as the view phases name them
using SmallViewBlock = agl::ViewFrustumCluster;

/// ViewDrawEntry::kind: what the cull put in the list
namespace ViewDrawKind {
constexpr u8 Model = 0;      // a model unit (the model views' loop)
constexpr u8 Instance = 1;   // a model instance (the instances' cull)
}  // namespace ViewDrawKind

/// An entry of a view's draw lists: a model or an instance the cull found visible in the view, by no occluder cell
struct ViewDrawEntry {
    u8 kind = ViewDrawKind::Model;
    u8 reserved01[7];
    u64 sortKey = 0;                     // +0x08: the subject's address; the list is sorted by it, ascending
};
static_assert(sizeof(ViewDrawEntry) == 0x10);

struct ViewDrawList {
    u32 capacity = 0;
    u8 reserved04[4] = {};
    ViewDrawEntry* pEntries = nullptr;   // +0x08
    s32 count = 0;                       // +0x10
    u8 reserved14[4] = {};
};
static_assert(sizeof(ViewDrawList) == 0x18);

/// A table of texture handles with its copies
struct ViewTextureTable {
    sead::Buffer<u64*> copies{};         // +0x00: the words of each copy
    u8 copy;                             // +0x10: the copy of the frame, which the passes write and read
    u8 written = 0;                      // +0x11: 1 once a pass wrote the frame's copy (not an index)
};
static_assert(sizeof(ViewTextureTable) == 0x18);

/// What the inline pass draw is given (zeroed at each frame's start; contents U)
struct PassInlineArg {
    u8 unk00[0xa8];
};
static_assert(sizeof(PassInlineArg) == 0xa8);

/// What a view is made with
struct ViewSetup {
    u32 envBlockCount = 0;               // +0x00
    u8 reserved04[4] = {};
    u64 envUserDataSize = 0;             // +0x08
    s32 occluderWidth = 0;               // +0x10
    s32 occluderHeight = 0;              // +0x14
    agl::ViewFrustumClusterSetup cluster;   // +0x18
    s32 drawListCapacity = 0;            // +0x34: 0: no draw lists
};
static_assert(NN_OFFSETOF(ViewSetup, occluderWidth) == 0x10);
static_assert(NN_OFFSETOF(ViewSetup, drawListCapacity) == 0x34);

struct ViewHeaps {
    u8 reserved00[8] = {};
    sead::Heap* pHeap = nullptr;         // +0x08
    u8 reserved10[8] = {};
    sead::Heap* pDebugHeap = nullptr;    // +0x18: null: none
};

struct DrawBlockSet {
    static constexpr u16 Uniforms = 0x00f;   // mask: one bit per block
    static constexpr u16 Storages = 0xff0;

    u64 unk00 = 0;                                     // +0x00
    const agl::UniformBlock* pUniforms[4] = {};        // +0x08
    const agl::UniformBlock* pStorages[8] = {};        // +0x28
    u16 mask = 0;                                      // +0x68
    u8 reserved6a[6] = {};
};
static_assert(NN_OFFSETOF(DrawBlockSet, mask) == 0x68);
static_assert(sizeof(DrawBlockSet) == 0x70);

struct ModelUnit;

/// The view element (one per view, 0x5548 bytes; the record the rendering mode, the sun and local shadows, the pass
/// setup and the pass calls read)
struct RmViewRecord {
    static constexpr u8 ViewFlag_Unk2 = 1u << 2;
    static constexpr u8 ViewFlag_KeepTextures = 1u << 1;           // no shadow texture is bound into the table
    static constexpr u16 Flag_NoJobs = 1u << 0;                    // the pass calls call nothing
    static constexpr u16 Flag_Unk2 = 1u << 2;                      // the debug readback's Flag_Unk11
    static constexpr u16 Flag_Unk3 = 1u << 3;                      // the holder's Flag8e9_Unk4
    static constexpr u16 Flag_Unk4 = 1u << 4;
    static constexpr u16 Flag_NoViewTests = 1u << 5;
    static constexpr u16 Flag_ZPrePassOcclusionQuery = 1u << 6;
    static constexpr u16 Flag_SamplesPassedQuery = 1u << 7;
    static constexpr u16 Flag_ForwardSoftEdgeForceBlend = 1u << 8;
    static constexpr u32 Flag54d8_Reflection = 1u << 14;        // the reflection passes
    static constexpr u16 Flag54dc_FrameMask = 7u;              // cleared at the frame's start
    static constexpr u16 Flag54dc_Started = 1u << 1;           // set there
    static constexpr u16 Flag54dc_Unk3 = 1u << 3;              // set when the view draws
    static constexpr u16 Flag54dc_Unk7 = 1u << 7;              // the same, by the caster record's state
    static constexpr u16 Flag_Started = 1u << 1;
    static constexpr u16 Flag54dc_Phases = 1u << 0;            // the view phases run for the view
    static constexpr u16 Flag54dc_StaticDepthShadow = 1u << 2;  // the primary view: the static depth shadow pass, the probe jobs
    static constexpr u16 Flag54dc_ZPrePass = 1u << 4;           // the z pre-pass passes
    static constexpr u16 Flag54dc_Highlight = 1u << 6;          // the z pre-pass and G-buffer keys' pass flag bit 30
    static constexpr u16 Flag54dc_Unk8 = 1u << 8;              // cleared once the occluder is built
    static constexpr u16 Flag54dc_DrawLists = 3u << 9;          // the view has draw lists
    static constexpr u16 Flag54dc_Queue5 = 1u << 11;            // passes 5, 6 on queue 5 (its registered mask to queue 0)
    static constexpr u8 Flag_VfxEnabledA = 1u << 0;
    static constexpr u8 Flag_VfxEnabledB = 1u << 1;
    static constexpr u8 Flag_VfxEnabledMask = Flag_VfxEnabledA | Flag_VfxEnabledB;
    static constexpr u8 Flag_IncludeLastGroup = 1u << 2;
    static constexpr u8 Flag_AltTarget = 1u << 3;
    static constexpr s32 TextureCount = 0x2c;
    static constexpr u16 NoEvent = 0xffff;

    u8 reserved00[8] = {};
    u8 viewSlot = 0;                                    // +0x8
    union {
        u8 debugMode = 0;                               // +0x9: 0, 1, 2 (the debug readback's)
        u8 modeSelect;                                  // +0x9
    };
    union {
        u8 viewFlags = 0;                               // +0xa: ViewFlag_*
        u8 queueFlags;                                  // +0xa
    };
    union {
        u8 unk0b = 0;
        s8 mainViewIndex;                               // +0xb: a draw of this view takes the items' view lists
    };
    u16 flags = 0;                                      // +0xc: Flag_*
    union {
        u8 unk0e = 0;
        s8 firstView;                                   // +0xe: the view the first gated key drew (-1: none yet)
    };
    u8 reserved0f = 0;
    u32 cameraCount = 0;                                // +0x10: a camera at or past it is the first
    u8 reserved14[4] = {};
    RenderViewCamera* pCameras = nullptr;               // +0x18: the view's cameras (cameraIndex the current)
    const void* pTextures[TextureCount] = {};           // +0x20: the system texture table
    RmViewTextureState textureStates[TextureCount] = {};   // +0x180
    u64* pTextureTableWords = nullptr;                  // +0x440: the texture tables' memory: the words used, then they
    sead::Buffer<ViewTextureTable> textureTables{};     // +0x448
    DrawBlockSet blocks;                                // +0x458
    union {
        u64 unk4c8 = 0;
        f32 unk4c8Pair[2];
    };
    union {
        f32 splitDistances[6] = {};                     // +0x4d0: the shadow params' split values minus the margins
        f32 depthBias[2];                               // +0x4d0: a local shadow casters' view: the casters' bias pair,
                                                        // reversed ([0] its second word)
    };
    f32 unk4e8[8] = {};                                 // four more pairs, all the same
    f32 unk508[4] = {};                                 // +0x508
    const void* pObject518 = nullptr;                   // +0x518: an object of the pipeline (its +0x38e0)
    RmViewViewport* pViewport = nullptr;                // +0x520
    agl::Viewport* pViewport528 = nullptr;              // +0x528
    u8 reserved530[8] = {};
    const agl::UniformBlock* pBlocks538[3] = {};        // +0x538: the environment objects' data block, two more; the
                                                        // default block at first
    nn::util::Float4 debugColor{};                      // +0x550
    f32 lineWidth = 0.0f;                               // +0x560
    f32 pointSize = 0.0f;                               // +0x564
    PassDrawObserver observer;                          // +0x568
    u8 reserved569[0x588 - 0x569] = {};
    const ModelUnit* pSceneMaterialUnit = nullptr;      // +0x588: its first material's block is every draw's
    sead::Buffer<EnvUniformBlock> envBlocks{};          // +0x590: Env
    u8 reserved5a0[0x5c8 - 0x5a0] = {};
    union {
        u64 channelMask = 0;                            // +0x5c8
        u32 unk5c8[2];                                  // +0x5c8: the pass config entry's unk0c
    };
    u32 setupFlags = 0;                                 // +0x5d0: EnvView's; a word of the cameras' blocks
    u32 envUserDataSize = 0;                            // +0x5d4: the user data the env blocks have room for
    u8 reserved5d8[0x5e0 - 0x5d8] = {};
    u32 viewMask = 0;                                   // +0x5e0: the plane flags its cameras may have
    u8 reserved5e4[4] = {};
    PassInlineArg* pInlineArg = nullptr;                // +0x5e8: passed on to the inline pass draw
    const agl::lyr::Layer* pCameraHolder = nullptr;    // +0x5f0
    const RmViewShadowHolder* pShadowHolder = nullptr;  // +0x5f8
    RenderQueue* pQueues = nullptr;                    // +0x600: the pass queues (0x100 each)
    GridOccluder occluder;                              // +0x608: the shadow updates are given it
    DepthGridStaging depthGrid;                         // +0xd40: the occluder's depth grid, for the view's blocks
    SmallViewBlock smallBlock;                          // +0x3160: written by the view phase 0
    u8 reserved3760[8] = {};
    u32 frame = 0;                                      // +0x3768: the frame it was started in
    u32 eventValue = 0;                                 // +0x376c: what the view's lists wait for
    u16 eventIndex = 0;                                 // +0x3770: the event they wait on (NoEvent: none taken yet)
    u8 reserved3772[6] = {};
    nn::os::MutexType eventMutex;                       // +0x3778
    u8 reserved3798[0x3828 - 0x3798] = {};
    RenderPassEntry passes[RenderPassCount];            // +0x3828: by pass index
    agl::Viewport viewport;                             // +0x5498: the caster record's
    f32 unk54c0[2] = {};                                // +0x54c0: the shadow pre-pass is given them
    u8 reserved54c8[8] = {};
    f32 nearFlagDepth = 0.0f;                                 // +0x54d0: the model view's (with object +0x3b70)
    f32 viewDepthLimit = 0.0f;                                 // +0x54d4: the model view's
    u32 flags54d8 = 0;                                  // +0x54d8: Flag54d8_*
    u16 flags54dc = 0;                                  // +0x54dc: Flag54dc_*
    u8 vfxFlags = 0;                                    // +0x54de: VfxDrawView's flags
    s8 queueSet = 0;                                    // +0x54df: the pipeline's queue set (clamped by its count)
    u8 cameraIndex = 0;                                 // +0x54e0
    u8 drawListIndex = 0;                               // +0x54e1: the draw list being filled
    u8 reserved54e2[6] = {};
    ViewDrawList drawLists[2];                          // +0x54e8
    s32 sortedCount = 0;                                // +0x5518: the other list's entries, sorted
    s32 sortedCapacity = 0;                             // +0x551c
    ViewDrawEntry** ppSorted = nullptr;                 // +0x5520
    nn::os::MutexType sortedMutex;                      // +0x5528

    RenderViewCamera& GetCamera(u32 index) { return pCameras[index < cameraCount ? index : 0]; }
    bool IsVfxEnabled() const { return (vfxFlags & Flag_VfxEnabledMask) == Flag_VfxEnabledMask; }

    void GetPolygonOffset(u32 mode, f32& units, f32& factor) const {
        if (mode == 0) {
            units = unk4c8Pair[0];
            factor = unk4c8Pair[1];
        } else if (mode <= 3) {
            units = splitDistances[(mode - 1) * 2];
            factor = splitDistances[(mode - 1) * 2 + 1];
        } else if (mode <= 7) {
            units = unk4e8[(mode - 4) * 2];
            factor = unk4e8[(mode - 4) * 2 + 1];
        } else if (mode <= 9) {
            units = unk508[(mode - 8) * 2];
            factor = unk508[(mode - 8) * 2 + 1];
        } else {
            units = 0.0f;
            factor = 0.0f;
        }
    }

    /// Makes the view of the slot (gsys_ViewCreate.cpp)
    GUEST_REPLACE(view_record_create) void Create(u32 slot, const ViewSetup& setup, const ViewHeaps& heaps);
    /// The view's frame start (gsys_ViewFrame.cpp; nothing but its flags without a caster record)
    void BeginFrame(bool draw, s32 copy);
    /// The game's (view_frame_blocks_write), which Create calls while BeginFrame is not connected (x2 not read)
    GUEST_CALL(view_frame_blocks_write) void BeginFrameOfGame(bool draw, u32 unused, s32 copy);

    /// The view's textures, environment blocks, cameras and texture tables reset for the frame; the cameras' and
    /// environment blocks move to the copy, with default values in the cameras' (NoCopy: no block is touched)
    /// (gsys_ViewBlocksWrite.cpp, with the next two)
    static constexpr s32 NoCopy = -1;
    GUEST_REPLACE(ubo_model_scene_view_write) void WriteSceneView(s32 copy);
    /// Writes environment block `index` (gsys_EnvBlockWrite.cpp; ubo_env_block_write)
    GUEST_REPLACE(ubo_env_block_write) void WriteEnvBlock(s32 index);
    /// The started cameras' view blocks. cameraCut: no motion, the previous matrices are this frame's.
    /// rangeFlagSet: the graphics system's depth mode is not 0
    void WriteCameras(bool cameraCut, bool rangeFlagSet);
    /// One camera's, with the matrices and depth range given (ubo_view_pool_write; hr's agl::env::CubeViewArray is a view
    /// of this). always: though the camera is not started.
    GUEST_REPLACE(ubo_view_pool_write) void WriteViewPool(u32 index, const nn::util::MatrixRowMajor4x3f& view,
                       const nn::util::MatrixRowMajor4x4f& projection, const sead::Frustum& depthFrustum, bool always,
                       bool cameraCut);
    /// The first camera's setup member
    void WriteSetup(s32 value0, s32 value1, s32 value2, s32 value3, const nn::util::MatrixRowMajor4x3f& matrix,
                    const nn::util::Float2& point);
    /// Last frame's draw entries listed and sorted
    void SortDrawEntries();
    /// The cull's entry of a visible subject in the draw list being filled, when the view has draw lists: the list's
    /// count taken atomically (it counts on past the capacity), the entry written while it is under it
    void AddDrawEntry(u8 kind, const void* pSubject) {
        if ((Flag54dc_DrawLists & ~static_cast<u32>(flags54dc)) != 0) return;
        ViewDrawList& list = drawLists[drawListIndex];
        const s32 slot = nn::os::AtomicRef<s32>(list.count).fetch_add(1, nn::os::MemoryOrder_Relaxed);
        if (static_cast<u32>(slot) >= list.capacity) return;
        ViewDrawEntry& entry = list.pEntries[slot];
        entry.kind = kind;
        entry.sortKey = reinterpret_cast<u64>(pSubject);
    }

    /// Texture table slot `slot` set to the texture (its state's stale bit cleared), unless the view keeps its textures
    void SetTexture(s32 slot, const void* pTexture) {
        if ((viewFlags & ViewFlag_KeepTextures) != 0) return;
        pTextures[slot] = pTexture;
        textureStates[slot].flags = textureStates[slot].flags & ~RmViewTextureStateFlag::Stale;
    }
    /// Table slot `slot` given back the texture it had before a pass set its own
    void RestoreTexture(s32 slot) {
        if (textureStates[slot].pSaved == nullptr) return;
        SetTexture(slot, textureStates[slot].pSaved);
        textureStates[slot].pSaved = nullptr;
    }
    /// Writes the system texture table `table` for the current frame's copy
    void WriteTextureTable(u32 table) {
        constexpr s32 kSystemTextureCount = 30;
        constexpr usize kHandleCount = 128;
        bool isWritten[kHandleCount] = {};
        ViewTextureTable& target = textureTables[table < static_cast<u32>(textureTables.size()) ? static_cast<s32>(table) : 0];
        u64* pHandles = target.copies[target.copy < static_cast<u32>(target.copies.size()) ? static_cast<s32>(target.copy) : 0];
        for (s32 i = 0; i < kSystemTextureCount; i++) {
            const RmViewTextureState& slot = textureStates[i];
            if (static_cast<s8>(slot.tableIndex) < 0) continue;
            if (isWritten[static_cast<s8>(slot.tableIndex)] &&
                NN_UTIL_HAS_ANY(slot.flags, RmViewTextureStateFlag::Stale)) continue;
            auto& sampler = *static_cast<agl::TextureSamplerData*>(const_cast<void*>(pTextures[i]));
            sampler.Refresh();
            if (sampler.HasIds()) pHandles[static_cast<s8>(slot.tableIndex)] = sampler.GetHandle();
            isWritten[static_cast<s8>(slot.tableIndex)] = true;
        }
        target.written |= 1;
    }
};
static_assert(NN_OFFSETOF(RmViewRecord, viewSlot) == 0x8);
static_assert(NN_OFFSETOF(RmViewRecord, viewFlags) == 0xa);
static_assert(NN_OFFSETOF(RmViewRecord, flags) == 0xc);
static_assert(NN_OFFSETOF(RmViewRecord, cameraCount) == 0x10);
static_assert(NN_OFFSETOF(RmViewRecord, frame) == 0x3768);
static_assert(NN_OFFSETOF(RmViewRecord, unk5c8) == 0x5c8);
static_assert(NN_OFFSETOF(RmViewRecord, eventValue) == 0x376c);
static_assert(NN_OFFSETOF(RmViewRecord, eventIndex) == 0x3770);
static_assert(NN_OFFSETOF(RmViewRecord, eventMutex) == 0x3778);
static_assert(NN_OFFSETOF(RmViewRecord, viewport) == 0x5498);
static_assert(NN_OFFSETOF(RmViewRecord, drawLists) == 0x54e8);
static_assert(NN_OFFSETOF(RmViewRecord, sortedCount) == 0x5518);
static_assert(NN_OFFSETOF(RmViewRecord, sortedMutex) == 0x5528);
static_assert(NN_OFFSETOF(RmViewRecord, pCameras) == 0x18);
static_assert(NN_OFFSETOF(RmViewRecord, pTextures) == 0x20);
static_assert(NN_OFFSETOF(RmViewRecord, smallBlock) == 0x3160);
static_assert(NN_OFFSETOF(RmViewRecord, cameraIndex) == 0x54e0);
static_assert(NN_OFFSETOF(RmViewRecord, textureStates) == 0x180);
static_assert(NN_OFFSETOF(RmViewRecord, textureTables) == 0x448);
static_assert(NN_OFFSETOF(RmViewRecord, pBlocks538) == 0x538);
static_assert(NN_OFFSETOF(RmViewRecord, envBlocks) == 0x590);
static_assert(NN_OFFSETOF(RmViewRecord, envUserDataSize) == 0x5d4);
static_assert(NN_OFFSETOF(RmViewRecord, splitDistances) == 0x4d0);
static_assert(NN_OFFSETOF(RmViewRecord, depthBias) == 0x4d0);
static_assert(NN_OFFSETOF(RmViewRecord, pViewport) == 0x520);
static_assert(NN_OFFSETOF(RmViewRecord, observer) == 0x568);
static_assert(NN_OFFSETOF(RmViewRecord, setupFlags) == 0x5d0);
static_assert(NN_OFFSETOF(RmViewRecord, viewMask) == 0x5e0);
static_assert(NN_OFFSETOF(RmViewRecord, pInlineArg) == 0x5e8);
static_assert(NN_OFFSETOF(RmViewRecord, pCameraHolder) == 0x5f0);
static_assert(NN_OFFSETOF(RmViewRecord, pShadowHolder) == 0x5f8);
static_assert(NN_OFFSETOF(RmViewRecord, pQueues) == 0x600);
static_assert(NN_OFFSETOF(RmViewRecord, occluder) == 0x608);
static_assert(NN_OFFSETOF(RmViewRecord, passes) == 0x3828);
static_assert(NN_OFFSETOF(RmViewRecord, flags54d8) == 0x54d8);
static_assert(NN_OFFSETOF(RmViewRecord, flags54dc) == 0x54dc);
static_assert(NN_OFFSETOF(RmViewRecord, queueSet) == 0x54df);
static_assert(sizeof(RmViewRecord) == 0x5548);

/// Writes the view's system texture table (the engine's; not ported)
void WritePassSystemTextureTable(RmViewRecord* pView, u32 mode);

// The main ModelScene (the update's frame, a1[0]). GetViewCount is the engine's virtual function (vtable +0x228).
struct RmModelScene {
    const void* pVtable = nullptr;
    u8 reserved08[0x128] = {};
    u32 viewRecordCount = 0;                  // +0x130
    u8 pad134[4] = {};
    RmViewRecord* pViewRecords = nullptr;     // +0x138
    u8 reserved140[0x28] = {};
    RmShadowParams* pShadowParams = nullptr;  // +0x168
    u8 reserved170[0xb88] = {};
    const EnvCf8* pCf8 = nullptr;             // +0xcf8
    u8 reservedD00[0x58] = {};
    u32 d60RecordCount = 0;                   // +0xd58
    u8 padD5c[4] = {};
    SunShadow* pD60Records = nullptr;         // +0xd60
    u8 reservedD68[0xba4] = {};
    u8 viewSetupFlags = 0;                    // +0x190c: bits 0 | 1: phase 1 refreshes the view's setup
    u8 reserved190d[0xb3] = {};
    RmL19c0* pObj19c0 = nullptr;              // +0x19c0
    u8 reserved19c8[0x80] = {};
    EnvPost1a48* pPost1a48 = nullptr;         // +0x1a48
    u8 reserved1a50[8] = {};
    const EnvA58* pA58 = nullptr;             // +0x1a58
    u8 reserved1a60[0x10] = {};
    RmL1a70* pObj1a70 = nullptr;              // +0x1a70
    u8 reserved1a78[0x78] = {};
    const SkyObjectRegistry* pSkyObjects = nullptr;   // +0x1af0
    u8 reserved1af8[0x30] = {};
    EnvB28* pB28 = nullptr;                   // +0x1b28
    f32 waterTimeStep = 0.0f;                 // +0x1b30: the step the water surface tests
    u8 reserved1b34[0xc] = {};
    void* pEffectModels = nullptr;            // +0x1b40: the effect models' pool (gsys' model renderer)
    u8 reserved1b48[0x28] = {};
    EnvFrameViewRecordList* pFrameViewRecords = nullptr;  // +0x1b70
    u8 reserved1b78[0x1360] = {};
    RmL2ed8* pObj2ed8 = nullptr;              // +0x2ed8
    u8 reserved2ee0[2] = {};
    EnvFrameFlag flags2ee2 = EnvFrameFlag::None;  // +0x2ee2 (EnvFrameFlag)
    u8 reserved2ee3[0x20d] = {};
    RmCubeCull* pCubeCull = nullptr;          // +0x30f0
    u8 reserved30f8[0x180] = {};
    u32 record3280Count = 0;                  // +0x3278
    u8 pad327c[4] = {};
    EnvRecord3280* pRecords3280 = nullptr;    // +0x3280
    u8 reserved3288[0x88] = {};
    EnvObjectSet objects;                     // +0x3310
    u8 reserved35f8[0x548] = {};
    f32 deltaTime = 0.0f;                     // +0x3b40: the frame's step

    s32 GetViewCount() const;
};
static_assert(NN_OFFSETOF(RmModelScene, viewRecordCount) == 0x130);
static_assert(NN_OFFSETOF(RmModelScene, pViewRecords) == 0x138);
static_assert(NN_OFFSETOF(RmModelScene, pShadowParams) == 0x168);
static_assert(NN_OFFSETOF(RmModelScene, pCf8) == 0xcf8);
static_assert(NN_OFFSETOF(RmModelScene, d60RecordCount) == 0xd58);
static_assert(NN_OFFSETOF(RmModelScene, viewSetupFlags) == 0x190c);
static_assert(NN_OFFSETOF(RmModelScene, pObj19c0) == 0x19c0);
static_assert(NN_OFFSETOF(RmModelScene, pA58) == 0x1a58);
static_assert(NN_OFFSETOF(RmModelScene, pObj1a70) == 0x1a70);
static_assert(NN_OFFSETOF(RmModelScene, pB28) == 0x1b28);
static_assert(NN_OFFSETOF(RmModelScene, pEffectModels) == 0x1b40);
static_assert(NN_OFFSETOF(RmModelScene, pFrameViewRecords) == 0x1b70);
static_assert(NN_OFFSETOF(RmModelScene, pObj2ed8) == 0x2ed8);
static_assert(NN_OFFSETOF(RmModelScene, flags2ee2) == 0x2ee2);
static_assert(NN_OFFSETOF(RmModelScene, pCubeCull) == 0x30f0);
static_assert(NN_OFFSETOF(RmModelScene, record3280Count) == 0x3278);
static_assert(NN_OFFSETOF(RmModelScene, pRecords3280) == 0x3280);
static_assert(NN_OFFSETOF(RmModelScene, objects) == 0x3310);
static_assert(NN_OFFSETOF(RmModelScene, deltaTime) == 0x3b40);

struct RmRoot {
    u8 reserved00[0x50] = {};
    s32 pipelineCount = 0;                       // +0x50: the records at ppMainScene (0x60 bytes each)
    u8 reserved54[4] = {};
    RmModelScene* const* ppMainScene = nullptr;  // +0x58
};
static_assert(NN_OFFSETOF(RmRoot, ppMainScene) == 0x58);

struct RmGsys {
    u8 reserved00[0x30c] = {};
    u32 frameIndex = 0;   // +0x30c
    u8 reserved310[0xeb90] = {};
    u32 isDungeonMode = 0;  // +0xeea0: 1: the rendering mode is Dungeon or 6
};
static_assert(NN_OFFSETOF(RmGsys, isDungeonMode) == 0xeea0);

// The sun shadow quality object [scene+0xb30]. The words +0x28..+0x60 fall into three groups of five (+0x28, +0x3c,
// +0x50), one per cascade; the third word of each is the cascade's margin (env 0x410..0x418).
struct RmShadowQuality {
    u8 reserved00[0x10] = {};
    u32 viewCount = 0;            // +0x10
    u8 pad14[4] = {};
    EnvSunViewRecord* pViews = nullptr;  // +0x18
    ShadowQualityClass qualityClass = ShadowQualityClass::Class0;  // +0x20
    u8 reserved21[7] = {};
    f32 unk28 = 0.0f;             // +0x28
    f32 unk2c = 0.0f;             // +0x2c
    f32 cascadeMargin0 = 0.0f;    // +0x30
    f32 unk34 = 0.0f;             // +0x34
    f32 unk38 = 0.0f;             // +0x38
    f32 unk3c = 0.0f;             // +0x3c
    f32 unk40 = 0.0f;             // +0x40
    f32 cascadeMargin1 = 0.0f;    // +0x44
    f32 unk48 = 0.0f;             // +0x48
    f32 unk4c = 0.0f;             // +0x4c
    f32 unk50 = 0.0f;             // +0x50
    f32 unk54 = 0.0f;             // +0x54
    f32 cascadeMargin2 = 0.0f;    // +0x58
    f32 unk5c = 0.0f;             // +0x5c
    u32 unk60 = 0;                // +0x60
    f32 unk64 = 0.0f;             // +0x64
    f32 unk68 = 0.0f;             // +0x68
    f32 unk6c = 0.0f;             // +0x6c
    f32 unk70 = 0.0f;             // +0x70
    f32 unk74 = 0.0f;             // +0x74
    u8 reserved78[0x12] = {};
    u8 isIncludeFarActorToShadow = 0;  // +0x8a
    u8 reserved8b = 0;
    nn::util::Float3 lightDirection{};   // +0x8c: the light state's direction
    u8 reserved98[0x18] = {};
    f32 depthShadowFadeOutEnd = 0.0f;    // +0xb0 (env 0x420 / 0x424)
    f32 depthShadowFadeOutStart = 0.0f;  // +0xb4 (env 0x420)
    f32 farStartHalf = 0.0f;      // +0xb8
    u8 reservedBc[4] = {};
    f32 farMargin = 0.0f;                // +0xc0
    u8 reservedC4[0x18] = {};
    f32 midSplit = 0.0f;                 // +0xdc
    u8 reservedE0[0x20] = {};

    /// sun_shadow_split_update (the engine's here)
    void UpdateSplit(u32 viewIndex, const ViewCamera* pCamera, const GridOccluder* pOccluder,
                     RmCascadeRecord* pCascade, EnvB28* pB28);
};
static_assert(NN_OFFSETOF(RmShadowQuality, viewCount) == 0x10);
static_assert(NN_OFFSETOF(RmShadowQuality, pViews) == 0x18);
static_assert(NN_OFFSETOF(RmShadowQuality, qualityClass) == 0x20);
static_assert(NN_OFFSETOF(RmShadowQuality, unk28) == 0x28);
static_assert(NN_OFFSETOF(RmShadowQuality, cascadeMargin1) == 0x44);
static_assert(NN_OFFSETOF(RmShadowQuality, cascadeMargin2) == 0x58);
static_assert(NN_OFFSETOF(RmShadowQuality, unk60) == 0x60);
static_assert(NN_OFFSETOF(RmShadowQuality, unk6c) == 0x6c);
static_assert(NN_OFFSETOF(RmShadowQuality, unk74) == 0x74);
static_assert(NN_OFFSETOF(RmShadowQuality, isIncludeFarActorToShadow) == 0x8a);
static_assert(NN_OFFSETOF(RmShadowQuality, lightDirection) == 0x8c);
static_assert(NN_OFFSETOF(RmShadowQuality, depthShadowFadeOutEnd) == 0xb0);
static_assert(NN_OFFSETOF(RmShadowQuality, farMargin) == 0xc0);
static_assert(NN_OFFSETOF(RmShadowQuality, midSplit) == 0xdc);
static_assert(sizeof(RmShadowQuality) == 0x100);

/// RmCascadeRecord::flags7338
enum class RmCascadeRecordFlag7338 : u16 {
    None = 0,
    Unk3 = 1u << 3,
};
NN_UTIL_ENUM_FLAGS(RmCascadeRecordFlag7338)

struct RmCascadeRecord {
    static constexpr s32 FogWordCount = 27;

    struct FogWord {
        f32 value = 0.0f;
        u8 reserved04[0xc] = {};
    };

    u8 reserved00[0x6f54] = {};
    FogWord fogWords[FogWordCount];   // +0x6f54: the volume fog compares them
    u8 reserved7104[0x728c - 0x7104] = {};
    f32 focus = 0.0f;       // +0x728c: the shadows' focus distance
    u8 reserved7290[0x7338 - 0x7290] = {};
    RmCascadeRecordFlag7338 flags7338 = RmCascadeRecordFlag7338::None;  // +0x7338
    u8 reserved733a[0x1e] = {};
    f32 unk7358 = 0.0f;     // +0x7358: phase 1's split numerator
    u8 reserved735c[8] = {};
    f32 splitRatio = 0.0f;  // +0x7364
    u8 reserved7368[0x7378 - 0x7368] = {};
    u32 unk7378 = 0;        // +0x7378
    u32 unk737c = 0;        // +0x737c
    u8 recordIndex = 0;     // +0x7380: the record that is written
    u8 pad7381[3] = {};
    struct Record {
        u32 mode = 0;       // unk737c's two lowest bits
        u32 value = 0;      // unk7378
    } records[2];           // +0x7384
    u8 reserved7394[0x7408 - 0x7394] = {};
};
static_assert(NN_OFFSETOF(RmCascadeRecord, fogWords) == 0x6f54);
static_assert(NN_OFFSETOF(RmCascadeRecord, focus) == 0x728c);
static_assert(NN_OFFSETOF(RmCascadeRecord, unk7358) == 0x7358);
static_assert(NN_OFFSETOF(RmCascadeRecord, splitRatio) == 0x7364);
static_assert(sizeof(RmCascadeRecord) == 0x7408);

struct RmCascadeOwner {
    u8 reserved00[0x10] = {};
    u32 count = 0;                        // +0x10
    u8 pad14[4] = {};
    RmCascadeRecord* pRecords = nullptr;  // +0x18
};
static_assert(NN_OFFSETOF(RmCascadeOwner, pRecords) == 0x18);

// The cube far parameter owner ([cube far+0x28]); the fade range is a parameter of its node +0x150.
struct RmCubeFarParamOwner {
    u8 reserved00[0x150] = {};
    const void* pNode = nullptr;  // +0x150
};
static_assert(NN_OFFSETOF(RmCubeFarParamOwner, pNode) == 0x150);

// The engine's parameter getter: the fade range of the cube far parameter node.
const f32& GetCubeFarFadeRange(const void* pNode);

struct RmCubeFar {
    u8 reserved00[0x1c] = {};
    f32 nearFade = 0.0f;                             // +0x1c
    f32 farFade = 0.0f;                              // +0x20
    u8 pad24[4] = {};
    const RmCubeFarParamOwner* pParamOwner = nullptr;  // +0x28
};
static_assert(NN_OFFSETOF(RmCubeFar, nearFade) == 0x1c);
static_assert(NN_OFFSETOF(RmCubeFar, pParamOwner) == 0x28);

struct RmUint3 {
    u32 x = 0;
    u32 y = 0;
    u32 z = 0;
};
static_assert(sizeof(RmUint3) == 0xc);

// A shadow box record of [scene+0xb60]'s list. The list's records are copied into by assignment, which keeps their
// own vtable.
struct RmShadowBox {
    static constexpr u32 State_Once = 1;       // for one frame
    static constexpr u32 State_FadesOut = 2;

    s32 unk08 = -1;                        // +0x08
    u32 unk0c = 0;                         // +0x0c
    u32 state = 0;                         // +0x10: State_*
    RmUint3 value14;                       // +0x14
    f32 value20 = 0.0f;                    // +0x20
    nn::util::MatrixRowMajor4x3f matrix{}; // +0x24
    nn::util::Float3 extent{};             // +0x54
    f32 unk60 = 0.0f;                      // +0x60: State_FadesOut: the time it has; State_Once: > 0: was shown
    f32 unk64 = 1.0f;                      // +0x64
    f32 height = 0.0f;                     // +0x68: a water volume's surface
    f32 unk6c = -1.0f;                     // +0x6c

    virtual ~RmShadowBox() = default;
    virtual void OnTaken(s32 unk) {}
    virtual void OnFreed() {}
};
static_assert(sizeof(RmShadowBox) == 0x70);

struct RmShadowBoxList {
    static constexpr s32 KeyCount = 4;

    struct View {
        u8 reserved000[0x308] = {};
        s32 boxCount = 0;             // +0x308
        s32 boxCapacity = 0;          // +0x30c
        RmShadowBox** ppBoxes = nullptr;   // +0x310
    };
    static_assert(sizeof(View) == 0x318);

    u8 reserved00[8] = {};
    u32 viewCount = 0;                // +0x08
    u8 pad0c[4] = {};
    View* pViews = nullptr;           // +0x10
    u8 reserved18[0x50] = {};
    u32 width = 0;                    // +0x68: the reduced target's size
    u32 height = 0;                   // +0x6c
    u8 reserved70[8] = {};
    u32 keyCount = 0;                 // +0x78: a key index at or past it uses key 0
    u8 pad7c[4] = {};
    RenderPassKey* pKeys = nullptr;   // +0x80
    nn::os::MutexType mutex;          // +0x88: the pool's
    u8 reservedA8[0x10] = {};
    sead::PtrArray<RmShadowBox> free{};   // +0xb8
    s32 usedCount = 0;                // +0xc8: the pool's boxes in use
    s32 usedCapacity = 0;             // +0xcc
    RmShadowBox** ppUsed = nullptr;   // +0xd0
    s32 boxCount = 0;                 // +0xd8: the frame's boxes
    s32 boxCapacity = 0;              // +0xdc
    RmShadowBox** ppBoxes = nullptr;  // +0xe0
    f32 fadeTime = 0.0f;              // +0xe8

    void Reset();              // the engine's: empties the list
    void Update(f32 frameStep);   // f_80353670: the frame's boxes
    void FreeBox(RmShadowBox& box);   // f_831e4400: gives it back to the pool
    void AddBox(const RmShadowBox& box);   // shadow_box_list_add
    RmShadowBox* AllocBox();   // the engine's: a record from the list's pool (+0x88), null: none
};
static_assert(NN_OFFSETOF(RmShadowBoxList, width) == 0x68);
static_assert(NN_OFFSETOF(RmShadowBoxList, pKeys) == 0x80);
static_assert(NN_OFFSETOF(RmShadowBoxList, fadeTime) == 0xe8);

/// RmSkyGround::flags
enum class RmSkyGroundFlag : u32 {
    None = 0,
    Copy = 1u << 2,                        // the source is copied into the per-frame sky
    WriteDims = 1u << 17,      // the dimensions block is to be written (cleared once it is)
    Unk5 = 1u << 5,   // with Copy (as Fog): the fog settings' texture is the views' slot kUser0
    TablesKept = 1u << 16,   // the views' tables are not drawn
    MoreTables = 1u << 19,   // a view has three tables
    TableOption1 = 1u << 20,   // the first table's program: its options (meaning U)
    TableOption2 = 1u << 24,
    FillTables = 1u << 25,                                // the tables are one colour
    SkyOption4 = 1u << 4,                                 // the sky's program: its options (meaning U)
    SkyOption7 = 1u << 7,
    Fog = 1u << 6,                                        // with Copy and the fog settings on: the item's sky fog words
};
NN_UTIL_ENUM_FLAGS(RmSkyGroundFlag)

// A sky (env::Sky; [scene+0xc98] the source, [scene+0xca0] the per-frame copy the update makes). Most of its words are
// unknown; they come in 0x20-byte strides.
struct RmSkyGround {
    static constexpr s32 Program_BakeTransmittance = 0;   // the bake's (BakeSky; Bruneton's precomputed scattering, the
    static constexpr s32 Program_BakeIrradiance = 1;      // names from its textures' and guesses)
    static constexpr s32 Program_BakeScattering = 2;
    static constexpr s32 Program_BakeScatteringDensity = 3;
    static constexpr s32 Program_BakeAddIrradiance = 4;
    static constexpr s32 Program_BakeAddScattering = 5;
    static constexpr s32 Program_Table = 6;     // draw a view's tables
    static constexpr s32 Program_TableB = 7;
    static constexpr s32 Program_TableC = 8;
    static constexpr s32 Program_Sky = 9;       // draws the sky

    struct ColorKey {                           // (0x28 bytes)
        nn::util::Float4 color{};               // +0x0
        f32 sunMoonSwitch = 0.0f;               // +0x10
        u8 reserved14[0x14] = {};
    };

    u8 reserved00[0x1c0] = {};
    s32 programCount = 0;                // +0x1c0
    u8 reserved1c4[4] = {};
    const agl::ShaderProgram* const* ppPrograms = nullptr;   // +0x1c8
    const agl::ShaderProgram* pOwnProgram = nullptr;   // +0x1d0: the sky's, null: the programs' own
    u32 transmittanceWidth = 0;          // +0x1d8: the sizes and sample counts of the sky's tables (the SizeInfo block)
    u32 transmittanceHeight = 0;         // +0x1dc
    u32 irradianceWidth = 0;             // +0x1e0
    u32 irradianceHeight = 0;            // +0x1e4
    u32 altitudeSamples = 0;             // +0x1e8
    u32 sunZenithAngleSamples = 0;       // +0x1ec
    u32 viewZenithAngleSamples = 0;      // +0x1f0
    u32 sunViewAngleSamples = 0;         // +0x1f4
    u32 bakedInscatterHeight = 0;        // +0x1f8
    u32 bakedInscatterWidth = 0;         // +0x1fc
    u32 bakedRangeTransmittanceWidth = 0; // +0x200
    u32 bakedRangeTransmittanceHeight = 0; // +0x204
    u8 reserved208[0x30] = {};
    agl::TextureSamplerData texture238;   // +0x238: texture samplers (GetTexture238..): what the views' tables are made of
    agl::TextureSamplerData texture330;   // +0x330
    agl::TextureSamplerData texture428;   // +0x428
    u32 viewCount = 0;                   // +0x520
    u8 pad524[4] = {};
    EnvSkyFogSettings* pFogSettings = nullptr;  // +0x528: a record per view
    u8 reserved530[0xc] = {};
    u32 scatteringOrders = 0;            // +0x53c: the bake's orders of scattering after the first
    u8 reserved540[0x90] = {};
    f32 heightRayleigh = 0.0f;           // +0x5d0: cHeightRayleigh of the bake's constants
    u8 reserved5d4[0x1c] = {};
    nn::util::Float3 rayleigh{};         // +0x5f0
    u8 reserved5fc[0x1c] = {};
    f32 heightMie = 0.0f;                // +0x618: cHeightMie of the bake's constants
    u8 reserved61c[0x1c] = {};
    f32 mie = 0.0f;                      // +0x638
    u8 reserved63c[0x1c] = {};
    f32 bakeSymmetricalPropertyMie = 0.0f; // +0x658: the bake's cSymmetricalPropertyMie (the drawing's: +0x698)
    u8 reserved65c[0x1c] = {};
    f32 amplifierRayleigh = 0.0f;        // +0x678: clamped to >= 0 in the copy
    u8 reserved67c[0x1c] = {};
    f32 symmetricalPropertyMie = 0.0f;   // +0x698: clamped to [0, 1]
    u8 reserved69c[0x1c] = {};
    f32 amplifierMie = 0.0f;             // +0x6b8: clamped to >= 0
    u8 reserved6bc[4] = {};
    nn::util::Float3 sunDirection{};     // +0x6c0: normalised in the copy
    u8 reserved6cc[0x24] = {};
    nn::util::Float3 sunColor{};         // +0x6f0: times sunColorScale in the copy
    f32 sunColorW = 0.0f;                // +0x6fc: the copy's is 1 (the source's moves to sunColorScale)
    u8 reserved700[0x18] = {};
    f32 sunColorScale = 0.0f;            // +0x718
    u8 reserved71c[0x24] = {};
    u8 modifySunColor = 0;               // +0x740
    u8 reserved741[0x1f] = {};
    ColorKey colorKeys[7] = {};          // +0x760
    u8 reserved878[8] = {};
    f32 scatterFogNear = 0.0f;           // +0x880
    u8 reserved884[0x1c] = {};
    f32 scatterFogFar = 0.0f;            // +0x8a0
    u8 reserved8a4[0x1c] = {};
    f32 scatterFogDensity = 0.0f;        // +0x8c0
    u8 reserved8c4[0x1c] = {};
    f32 scatterFogAttenuation = 0.0f;    // +0x8e0
    u8 reserved8e4[0x1c] = {};
    f32 scatterFogHorizontal = 0.0f;     // +0x900
    u8 reserved904[0x1c] = {};
    f32 adhocFogNear = 0.0f;   // +0x920
    u8 reserved924[0x1c] = {};
    f32 adhocFogFar = 0.0f;              // +0x940
    u8 reserved944[0x1c] = {};
    f32 adhocFogAttenuationGround = 0.0f;  // +0x960
    u8 reserved964[0x1c] = {};
    f32 adhocFogAttenuationSky = 0.0f;   // +0x980
    u8 reserved984[0x1c] = {};
    f32 adhocFogAttenuationSkyMinScale = 0.0f;  // +0x9a0
    u8 reserved9a4[0x1c] = {};
    nn::util::Float4 adhocFogColor{};    // +0x9c0
    u8 reserved9d0[0x18] = {};
    f32 sunIntensity = 0.0f;             // +0x9e8
    u8 reserved9ec[0x1c] = {};
    f32 sunSize = 0.0f;                  // +0xa08
    u8 reservedA0c[0x1c] = {};
    f32 sunLerp = 0.0f;                  // +0xa28
    u8 reservedA2c[0x1c] = {};
    nn::util::Float4 groundColor{};      // +0xa48
    u8 reservedA58[0x18] = {};
    f32 planetRadius = 0.0f;             // +0xa70: in km
    u8 reservedA74[0x1c] = {};
    f32 atmosphereRadius = 0.0f;         // +0xa90: in km
    u8 reservedA94[0x1c] = {};
    f32 worldAltitude = 0.0f;                   // +0xab0
    u8 reservedAb4[0x1c] = {};
    f32 viewDirYOffset = 0.0f;           // +0xad0: the sky program's
    u8 reservedAd4[0x1c] = {};
    f32 zenithAngleScale = 0.0f;         // +0xaf0: the sky program's
    u8 reservedAf4[0x24] = {};
    agl::UniformBlock dimsBlock;         // +0xb18: (GetDimsBlock)
    u8 reservedBa0[0x20] = {};
    RmSkyGroundFlag flags = RmSkyGroundFlag::None;  // +0xbc0
    u8 reservedBc4[0x3c] = {};

    agl::TextureSamplerData& GetTexture238() { return texture238; }
    agl::TextureSamplerData& GetTexture330() { return texture330; }
    agl::TextureSamplerData& GetTexture428() { return texture428; }
    const agl::ShaderProgram& GetProgram(s32 index) const { return *ppPrograms[index < programCount ? index : 0]; }
    agl::UniformBlock& GetDimsBlock() { return dimsBlock; }

    /// sky_atmosphere_update (gsys::UpdateSkyAtmosphere)
    void UpdateAtmosphere(u32 viewIndex, const EnvCameraRecord* pCamera, f32 nearDistance, f32 farDistance);
};
static_assert(NN_OFFSETOF(RmSkyGround, programCount) == 0x1c0);
static_assert(NN_OFFSETOF(RmSkyGround, texture238) == 0x238);
static_assert(NN_OFFSETOF(RmSkyGround, viewCount) == 0x520);
static_assert(NN_OFFSETOF(RmSkyGround, pFogSettings) == 0x528);
static_assert(NN_OFFSETOF(RmSkyGround, rayleigh) == 0x5f0);
static_assert(NN_OFFSETOF(RmSkyGround, mie) == 0x638);
static_assert(NN_OFFSETOF(RmSkyGround, scatteringOrders) == 0x53c);
static_assert(NN_OFFSETOF(RmSkyGround, heightRayleigh) == 0x5d0);
static_assert(NN_OFFSETOF(RmSkyGround, heightMie) == 0x618);
static_assert(NN_OFFSETOF(RmSkyGround, bakeSymmetricalPropertyMie) == 0x658);
static_assert(NN_OFFSETOF(RmSkyGround, modifySunColor) == 0x740);
static_assert(NN_OFFSETOF(RmSkyGround, planetRadius) == 0xa70);
static_assert(NN_OFFSETOF(RmSkyGround, atmosphereRadius) == 0xa90);
static_assert(NN_OFFSETOF(RmSkyGround, dimsBlock) == 0xb18);
static_assert(NN_OFFSETOF(RmSkyGround, amplifierRayleigh) == 0x678);
static_assert(NN_OFFSETOF(RmSkyGround, sunDirection) == 0x6c0);
static_assert(NN_OFFSETOF(RmSkyGround, sunColor) == 0x6f0);
static_assert(NN_OFFSETOF(RmSkyGround, sunColorScale) == 0x718);
static_assert(NN_OFFSETOF(RmSkyGround, colorKeys) == 0x760);
static_assert(NN_OFFSETOF(RmSkyGround, scatterFogNear) == 0x880);
static_assert(NN_OFFSETOF(RmSkyGround, adhocFogAttenuationSkyMinScale) == 0x9a0);
static_assert(NN_OFFSETOF(RmSkyGround, adhocFogColor) == 0x9c0);
static_assert(NN_OFFSETOF(RmSkyGround, pOwnProgram) == 0x1d0);
static_assert(NN_OFFSETOF(RmSkyGround, sunIntensity) == 0x9e8);
static_assert(NN_OFFSETOF(RmSkyGround, sunSize) == 0xa08);
static_assert(NN_OFFSETOF(RmSkyGround, sunLerp) == 0xa28);
static_assert(NN_OFFSETOF(RmSkyGround, groundColor) == 0xa48);
static_assert(NN_OFFSETOF(RmSkyGround, worldAltitude) == 0xab0);
static_assert(NN_OFFSETOF(RmSkyGround, flags) == 0xbc0);
static_assert(sizeof(RmSkyGround) == 0xc00);

struct RmB00 {
    u8 reserved00[8] = {};
    u8 value = 0;  // +0x08
};

struct RmB88 {
    u8 reserved00[0x11] = {};
    u8 flags = 0;  // +0x11
};

// A view's environment item ([scene+0x990] + view * 0x8d0): its procedural part (+0x20..+0x650) is copied into c6
// gsys_environment's tail (item +X is env +X + 0x1f0; docs/graphics/blocks-environment.md).
/// A light in the item: its colour times its intensity (0 when off) and its direction (up when off)
struct EnvItemLight {
    nn::util::Float4 color{};
    nn::util::Float4 direction{};
};

/// The values of the scene's +0xc20 object in a view's item (EnvC20::WriteValues)
struct RmItemC20Values {
    f32 unk00 = 0.0f;
    f32 unk04 = 0.0f;
    f32 unk08 = 0.0f;
    f32 unk0c = 0.0f;
    f32 unk10 = 1.0f;
    f32 unk14 = 1.0f;
    f32 unk18 = 1.0f;
    f32 unk1c = 1.0f;
    f32 unk20 = 1.0f;
    f32 invUnk20 = 1.0f;
    f32 unk28 = 0.0f;
    f32 unk2c = 0.0f;
    f32 unk30 = 1.0f;
    f32 unk34 = 1.0f;
    f32 unk38 = 1.0f;
    f32 unk3c = 1.0f;
};
static_assert(sizeof(RmItemC20Values) == 0x40);

struct RmItem {
    const agl::lyr::Layer* pCameraHolder = nullptr;   // +0x0
    const sead::LookAtCamera* pLightAnchor = nullptr;  // +0x8: phase 4's third argument
    const void* pUnk10 = nullptr;                // +0x10: phase 4's fourth argument
    EnvItemCamera* pCamera = nullptr;            // +0x18
    nn::util::Float4 cameraPosition{};       // +0x20: the procedural part's start; w = 1 (env 0x210)
    f32 directionalLightBounceScale = 0.0f;  // +0x30
    f32 skyLightBounceScale = 0.0f;          // +0x34
    f32 noseShadowDeformRatio = 0.0f;        // +0x38
    f32 waterFogOffsetOn = 0.0f;             // +0x3c: the stage's EnableWaterFogOffset
    nn::util::Float3 playerPosition{};       // +0x40 (env 0x230)
    f32 playerHeight = 0.0f;                 // +0x4c
    f32 fluidGrid[8] = {};                   // +0x50: the fluid's grid words (env 0x240)
    f32 windSpeed = 0.0f;                    // +0x70 (env 0x260)
    nn::util::Float3 windDirection{};        // +0x74
    nn::util::Float4 unk80{};                // +0x80
    f32 unk90 = 0.0f;                        // +0x90: env 0x280: EnvB90's product (0 in the captures)
    f32 unk94 = 0.0f;                        // +0x94: 1 / unk90, or 1e6
    u8 reserved98[8] = {};
    nn::util::Float4 waterSurface{};         // +0xa0
    f32 timeHours = 0.0f;                    // +0xb0 (env 0x2a0)
    f32 timeDays = 0.0f;                     // +0xb4
    f32 windClock = 0.0f;                    // +0xb8
    f32 unkBc = 0.0f;                        // +0xbc: EnvPlayer's unk2ac
    EnvItemLight cloudProjectorLight;        // +0xc0
    nn::util::Float4 lightSlots[8] = {};     // +0xe0: two per water type (env 0x2d0)
    nn::util::Float4 waterFogColor{};        // +0x160 (env 0x350)
    f32 waterFogMainLightAttenuation = 0.0f; // +0x170: the water fog's MainLightAttenuationStrength
    f32 waterFogAmbientLightAttenuation = 0.0f;   // +0x174: its AmbientLightAttenuationStrength
    f32 unk178 = 0.0f;                       // +0x178
    f32 unk17c = 0.0f;                       // +0x17c
    f32 rainExposureRate = 0.0f;             // +0x180 (env 0x370)
    f32 humidityWetRatio = 0.0f;             // +0x184
    f32 rainFallIntensity = 0.0f;            // +0x188
    f32 wetOffset = 0.0f;                    // +0x18c: added to the wet ratio by the shaders; 0
    f32 exposure[4] = {};                    // +0x190: env 0x380..0x38c, the scene's +0xdb0, +0xdac, their ratio, the EV
    nn::util::Float4 heightMapParam0{};      // +0x1a0 (env 0x390)
    nn::util::Float4 heightMapParam1{};      // +0x1b0
    f32 isDungeon = 0.0f;                    // +0x1c0: 1 in rendering mode Dungeon
    u8 reserved1c4[0xc] = {};
    f32 staticDepthShadowClampMin = 0.0f;    // +0x1d0 (env 0x3c0)
    f32 staticDepthShadowClampMax = 0.0f;    // +0x1d4
    f32 ssaoFadeStart = 0.0f;                // +0x1d8: env 0x3c8: SsaoDistDampWidth before the end
    f32 ssaoFadeEnd = 0.0f;                  // +0x1dc: env 0x3cc
    f32 cloudShadowFadeInStart = 0.0f;       // +0x1e0 (env 0x3d0)
    f32 cloudShadowFadeInRangeInverse = 0.0f;  // +0x1e4
    u8 reserved1e8[8] = {};
    nn::util::Float4 staticShadow{};         // +0x1f0: max(start, 0), end, start, end (env 0x3e0)
    f32 localShadow[6] = {};                 // +0x200: the local depth shadow's words (env 0x3f0..0x404)
    f32 unk218 = 0.0f;                       // +0x218
    f32 unk21c = 0.0f;                       // +0x21c
    nn::util::Float3 cascadeMargins{};       // +0x220: env 0x410: cDynamicDepthShadowMarginParam
    u8 reserved22c[4] = {};
    f32 depthShadowFadeScale = 0.0f;         // +0x230: 1 / the fade's range
    f32 depthShadowFadeOffset = 0.0f;        // +0x234: where it ends over its range, less 1
    f32 shadowOffsetViewz = 0.0f;            // +0x238
    f32 shadowOffsetSkinScale = 0.0f;        // +0x23c: the env parameter's
    nn::util::Float4 localShadowOffset{};    // +0x240: LocalShadowOffsetLightV, Light, PowNL, DepthNrmWeight
    // +0x250: env 0x440: x: RmScene::shAmbient; y: 1 in Volume0 but not in Volume2; z: unk14f8; w: 0
    nn::util::Float4 ambientSwitches{};
    f32 unk260 = 0.0f;                       // +0x260
    f32 unk264 = 0.0f;                       // +0x264: 0.2 in rendering mode MainField, else 0.5
    u8 reserved268[8] = {};
    nn::util::Float4 lightColor{};           // +0x270: the scene's
    EnvItemLight blendedLight;               // +0x280
    nn::util::Float4 hemisphereColors[2] = {};  // +0x2a0 (env 0x490)
    nn::util::Float4 causticsDir{};          // +0x2c0: dir x t / cycle, the UV scale (env 0x4b0)
    nn::util::Float4 causticsColor{};        // +0x2d0
    nn::util::Float4 causticsReflectionDir{};    // +0x2e0
    nn::util::Float4 causticsReflectionColor{};  // +0x2f0
    f32 unk300 = 0.0f;                       // +0x300 (env 0x4f0)
    f32 ssrIntensityScale = 0.0f;            // +0x304
    u8 reserved308[8] = {};
    RmItemC20Values c20Values;               // +0x310
    EnvItemLight lights[4];                  // +0x350
    f32 unk3d0 = 0.0f;                       // +0x3d0: env 0x5c0: RmScene::unkD94
    f32 mainCharaLightDampWidth = 0.0f;      // +0x3d4
    f32 mainCharaLightDampInverse4 = 0.0f;   // +0x3d8: 1 / mainCharaLightDampWidth^4
    f32 localShadowAoRatioToSubChara = 0.0f;  // +0x3dc
    f32 enableCharaLightSpecular = 0.0f;     // +0x3e0
    f32 enableCharaLightSubSpecular = 0.0f;  // +0x3e4
    u8 reserved3e8[8] = {};
    nn::util::Float4 skySunDirection{};      // +0x3f0 (env 0x5e0)
    f32 volumeFogWords[8] = {};              // +0x400
    f32 lastCubeIndex = 0.0f;                // +0x420: the cube cull's count less 1
    u8 reserved424[0xc] = {};
    f32 unk430[8] = {};                      // +0x430
    f32 skyFogCopy[18] = {};                 // +0x450: the sky fog words' pairs, copied
    f32 adhocFogColorBCopy = 0.0f;           // +0x498
    f32 adhocFogDensityCopy = 0.0f;          // +0x49c
    u8 reserved4a0[0x70] = {};
    nn::util::Float4 shadowOffset{};         // +0x510: ShadowOffsetLightV, Light, PowNL, DepthNrmWeight
    u8 reserved520[0x10] = {};
    f32 unk530[20] = {};                     // +0x530
    f32 dayFraction = 0.0f;                  // +0x580: the time of day, 0 to 1
    u8 reserved584[0xc] = {};
    nn::util::Float3 dayParts{};             // +0x590
    u8 reserved59c[4] = {};
    nn::util::Float4 unk5a0[2] = {};         // +0x5a0
    u8 reserved5c0[0x30] = {};
    nn::util::Float4 unk5f0{};               // +0x5f0: the sky fog words (env 0x7e0..) from here on
    f32 scatterFogScale = 0.0f;              // +0x600: 1 / (fog end - fog start)
    f32 scatterFogOffset = 0.0f;             // +0x604: fog start x the scale
    f32 sunMoonSwitch = 0.0f;                // +0x608
    f32 scatterFogOppositionScale = 0.0f;    // +0x60c
    f32 scatterFogAttenuation = 0.0f;        // +0x610
    f32 scatterFogHorizontal = 0.0f;         // +0x614
    f32 scatterFogDensity = 0.0f;            // +0x618
    f32 horizonCosine = 0.0f;                // +0x61c
    f32 adhocFogScale = 0.0f;                // +0x620
    f32 adhocFogOffset = 0.0f;               // +0x624
    f32 skyFogOn = 0.0f;                     // +0x628: 0 with EnvFlag::SkyFogOff
    f32 unk62c = 0.0f;                       // +0x62c: 1 with the sky fog, else 0
    f32 adhocFogAttenuationGround = 0.0f;    // +0x630
    f32 unk634 = 0.0f;                       // +0x634: 0 without the sky fog, else not written
    f32 adhocFogAttenuationSky = 0.0f;       // +0x638
    f32 adhocFogSkyFade = 0.0f;              // +0x63c: 1 - adhocFogAttenuationSkyMinScale
    nn::util::Float4 adhocFogColor{};        // +0x640
    u8 reserved650[0x8c8 - 0x650] = {};
    s32 count8c8 = 0;                        // +0x8c8: both are costs of the choice of the 3D's scale
    s32 count8cc = 0;                        // +0x8cc
};
static_assert(NN_OFFSETOF(RmItem, pLightAnchor) == 0x8);
static_assert(NN_OFFSETOF(RmItem, cameraPosition) == 0x20);
static_assert(NN_OFFSETOF(RmItem, fluidGrid) == 0x50);
static_assert(NN_OFFSETOF(RmItem, waterSurface) == 0xa0);
static_assert(NN_OFFSETOF(RmItem, lightSlots) == 0xe0);
static_assert(NN_OFFSETOF(RmItem, waterFogColor) == 0x160);
static_assert(NN_OFFSETOF(RmItem, exposure) == 0x190);
static_assert(NN_OFFSETOF(RmItem, staticShadow) == 0x1f0);
static_assert(NN_OFFSETOF(RmItem, localShadow) == 0x200);
static_assert(NN_OFFSETOF(RmItem, localShadowOffset) == 0x240);
static_assert(NN_OFFSETOF(RmItem, cloudProjectorLight) == 0xc0);
static_assert(NN_OFFSETOF(RmItem, blendedLight) == 0x280);
static_assert(NN_OFFSETOF(RmItem, lights) == 0x350);
static_assert(NN_OFFSETOF(RmItem, hemisphereColors) == 0x2a0);
static_assert(NN_OFFSETOF(RmItem, ssrIntensityScale) == 0x304);
static_assert(NN_OFFSETOF(RmItem, unk3d0) == 0x3d0);
static_assert(NN_OFFSETOF(RmItem, skySunDirection) == 0x3f0);
static_assert(NN_OFFSETOF(RmItem, skyFogCopy) == 0x450);
static_assert(NN_OFFSETOF(RmItem, shadowOffset) == 0x510);
static_assert(NN_OFFSETOF(RmItem, scatterFogScale) == 0x600);
static_assert(NN_OFFSETOF(RmItem, adhocFogColor) == 0x640);
static_assert(NN_OFFSETOF(RmItem, count8c8) == 0x8c8);
static_assert(sizeof(RmItem) == 0x8d0);

/// A view of the second scene
struct RmSecondItem {
    const agl::lyr::Layer* pCameraHolder = nullptr;   // +0x00
    sead::LookAtCamera* pLightAnchor = nullptr;        // +0x08: its look-at camera
    const void* pUnk10 = nullptr;                      // +0x10: its projection
    u8 reserved18[0x648 - 0x18] = {};
};
static_assert(sizeof(RmSecondItem) == 0x648);

/// RmScene::flags1178
enum class RmSceneFlag1178 : u8 {
    None = 0,
    OwnDepthShadow = 3u << 2,                          // the world leaves the depth shadow words
    ShAmbient = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(RmSceneFlag1178)

/// The model scene's environment (the update's a0; game logic: scene_env_wm_apply and wm_mgr_update
/// write most of its words). The camera words at +0xf08.. are copies of the view camera's (ViewCamera +0x8..
/// +0x26a), made by the update.
struct RmScene {

    u8 reserved00[0x968] = {};
    RmGate968* pGate968 = nullptr;           // +0x968
    u8 reserved970[8] = {};
    RmParamSet* pParams978 = nullptr;        // +0x978
    RmParamSet* pParams980 = nullptr;        // +0x980
    u32 itemCount = 0;                       // +0x988
    u8 pad98c[4] = {};
    RmItem* pItems = nullptr;                // +0x990
    u32 secondItemCount = 0;                 // +0x998
    u8 pad99c[4] = {};
    RmSecondItem* pSecondItems = nullptr;    // +0x9a0
    EnvLights lights;                        // +0x9a8
    EnvSkyFog* pSkyFog = nullptr;            // +0x9f0
    u8 reserved9f8[0x20] = {};
    EnvProjector* pLeavesProjector = nullptr;  // +0xa18
    const EnvLightState* pProbeLight = nullptr;  // +0xa20: a light whose changes the probes are told
    nn::util::Float4 knownColor{};           // +0xa28: what they were told last
    nn::util::Float4 knownSecondColor{};     // +0xa38
    f32 knownIntensity = 0.0f;               // +0xa48
    u8 reservedA4c[4] = {};
    const EnvLightState* pSecondLight = nullptr;   // +0xa50: the second scene's
    u8 reservedA58[0xa0] = {};
    EnvAf8* pAf8 = nullptr;                  // +0xaf8
    RmB00* pB00 = nullptr;                   // +0xb00
    EnvB08* pB08 = nullptr;                  // +0xb08
    RmCubeFar* pCubeFar = nullptr;           // +0xb10
    u8 reservedB18[0x10] = {};
    RmCascadeOwner* pCascades = nullptr;     // +0xb28
    RmShadowQuality* pQuality = nullptr;     // +0xb30: the sun shadow
    DofSettings* pDofSettings = nullptr; // +0xb38
    u8 reservedB40[8] = {};
    ResolutionControl* pResolution = nullptr;   // +0xb48
    SunOcclusion* pSunOcclusion = nullptr;   // +0xb50
    u8 reservedB58[8] = {};
    RmShadowBoxList* pShadowBoxes = nullptr; // +0xb60
    EnvFluid* pFluid = nullptr;              // +0xb68
    u8 reservedB70[8] = {};
    FocusSet* pB78 = nullptr;                // +0xb78: the shadow focus set
    u8 reservedB80[8] = {};
    RmB88* pB88 = nullptr;                   // +0xb88
    const EnvB90* pB90 = nullptr;            // +0xb90
    EnvB98* pB98 = nullptr;                  // +0xb98
    EnvBa0* pBa0 = nullptr;                  // +0xba0: phase 4's object
    LocalShadowManager* pLocalShadow = nullptr;   // +0xba8
    u8 reservedBb0[8] = {};
    const EnvExposure* pExposure = nullptr;   // +0xbb8: the tone mapping's
    u8 reservedBc0[0x10] = {};
    const SlotObjectBd0* pBd0 = nullptr;      // +0xbd0
    const SlotObjectBd8* pBd8 = nullptr;      // +0xbd8
    const SlotSource* pSlotSource = nullptr;  // +0xbe0
    EnvBe8* pBe8 = nullptr;                  // +0xbe8
    agl::env::CubeProbeCopy* pCubeProbe = nullptr;   // +0xbf0
    EnvBf8* pBf8 = nullptr;                  // +0xbf8
    SceneShadingAnalyzer* pShadingAnalyzer = nullptr;   // +0xc00
    ScreenSpaceShadow* pScreenSpaceShadow = nullptr;   // +0xc08
    EnvC10* pC10 = nullptr;                  // +0xc10
    EnvViewBlocks* pViewBlocks = nullptr;    // +0xc18
    const EnvC20* pC20 = nullptr;            // +0xc20
    Ssao* pSsao = nullptr;                   // +0xc28
    u8 reservedC30[8] = {};
    EnvStars* pStars = nullptr;              // +0xc38
    EnvC40* pC40 = nullptr;                  // +0xc40
    u8 reservedC48[8] = {};
    EnvVolumeFog* pVolumeFog = nullptr;      // +0xc50
    EnvWaterSurface* pWaterSurface = nullptr;  // +0xc58
    WaterVolumeObject* pWaterVolumes = nullptr;   // +0xc60
    EnvWhiteBalance* pWhiteBalance = nullptr;   // +0xc68
    BakeLightResourceManager* pBakeLights = nullptr;   // +0xc70
    u8 reservedC78[8] = {};
    GpuCullCamera* pGpuCullCamera = nullptr;  // +0xc80
    u8 reservedC88[0x10] = {};
    RmSkyGround* pSkySource = nullptr;       // +0xc98
    RmSkyGround* pSky = nullptr;             // +0xca0: the per-frame copy
    EnvCa8* pCa8 = nullptr;                  // +0xca8
    u8 reservedCb0[0x10] = {};
    LocalShadowManager* pSecondLocalShadow = nullptr;   // +0xcc0: the second scene's
    EnvBa0* pSecondBa0 = nullptr;            // +0xcc8
    u8 reservedCd0[0x28] = {};
    RmMutex paramMutex;                      // +0xcf8
    const ParamResource<RenderSizeParam>* pSizeParamResource = nullptr;   // +0xd18
    u8 reservedD20[8] = {};
    const ParamResource<ModelSceneEnvParam>* pEnvParamResource = nullptr;        // +0xd28
    u8 reservedD30[0x20] = {};
    const ParamResource<LodParam>* pLodParamResource = nullptr;                  // +0xd50: the ModelLodParam's
    nn::util::Float4 hemisphereColors[2] = {};   // +0xd58 (env 0x490)
    f32 enableCharaLightSpecular = 0.0f;     // +0xd78
    f32 enableCharaLightSubSpecular = 0.0f;  // +0xd7c
    f32 causticsClock = 0.0f;                // +0xd80
    f32 lodDistanceOffset = 0.0f;            // +0xd84
    f32 lodFovy = 0.0f;                      // +0xd88
    f32 lodDistanceLimit = 0.0f;             // +0xd8c: phase 1 writes it
    f32 unkD90 = 0.0f;                       // +0xd90
    // +0xd94: 0: the override settings mask the character light, or there are none and the mode is off
    f32 unkD94 = 0.0f;
    // +0xd98: by how much the view's size moves the LOD split distances 0 and 2
    f32 lodSplitOffsetScale = 0.0f;
    f32 lodSplitMarginScale = 0.0f;          // +0xd9c: the same for 1 and 3
    u8 reservedDa0[4] = {};
    // +0xda4: the lightning's shadow fade and the main light's darkness, at most 1
    f32 lightDarkness = 0.0f;
    f32 ev = 0.0f;                           // +0xda8
    f32 exposureScale = 0.0f;                // +0xdac: 2^-EV'
    f32 baseExposureScale = 0.0f;            // +0xdb0: 2^-EV, or 2^-EV' with EnvRenderFlag::UseExposureScale
    // +0xdb4: 1 in rendering mode MainField, or the world's override (its reader is not known)
    f32 unkDb4 = 0.0f;
    u8 reservedDb8[4] = {};
    f32 cubeMapFogDensityScale = 0.0f;       // +0xdbc
    u8 reservedDc0[4] = {};
    f32 causticsShadowAffectedRatio = 0.0f;  // +0xdc4
    f32 causticsShadowAffectedRatioMax = 0.0f; // +0xdc8: 0 in rendering mode Dungeon, else 1
    f32 rainExposureRate = 0.0f;             // +0xdcc
    f32 humidityWetRatio = 0.0f;             // +0xdd0
    f32 blendWeight = 0.0f;                  // +0xdd4: the fog blend weight
    s32 occluderThreshold = 0;               // +0xdd8: a third of the cameras' occluderIndexThreshold
    f32 directionalLightBounceScale = 0.0f;  // +0xddc
    f32 skyLightBounceScale = 0.0f;          // +0xde0
    f32 skyLightAdhocScale = 0.0f;           // +0xde4
    f32 scatterFogOppositionScale = 0.0f;    // +0xde8
    nn::util::Float3 windDirection{};        // +0xdec
    f32 windSpeed = 0.0f;                    // +0xdf8
    u8 reservedDfc[0x24] = {};
    EnvRenderFlag renderFlags = EnvRenderFlag::None;  // +0xe20 (EnvRenderFlag)
    u8 reservedE28[4] = {};
    u32 flagsE2c = 0;                        // +0xe2c
    EnvLodFlag lodFlags = EnvLodFlag::None;  // +0xe30 (EnvLodFlag)
    EnvFlag envFlags = EnvFlag::None;        // +0xe34 (EnvFlag)
    u8 reservedE38[8] = {};
    u8 restartsView = 0;                     // +0xe40: 1: the probe and the light actors start over
    u8 restartsViewAlways = 0;               // +0xe41: bit 0: though the view is the same
    u8 restartsExposure = 0;                 // +0xe42: 1: the exposure and the fog start over
    u8 reservedE43[0xd] = {};
    f32 outputSize = 0.0f;                   // +0xe50: the height the 3D's scale is taken against
    f32 baseFrameWidth = 0.0f;               // +0xe54
    f32 baseFrameSize = 0.0f;                // +0xe58: the BaseResolution-clamped frame size (the height)
    f32 resolutionScale = 0.0f;              // +0xe5c
    s32 baseMode = 0;                        // +0xe60: of the base sizes
    s8 paramContext = 0;                     // +0xe64
    u8 reservedE65[1] = {};
    s8 resolutionHoldFrames = 0;             // +0xe66
    u8 reservedE67[1] = {};
    f32 shadowOffsetViewzFactor = 0.0f;      // +0xe68: times the parameter's ShadowOffsetViewZScale
    u8 reservedE6c[8] = {};
    // +0xe74: the sky's in the environment cube: SkyCubeMapCoef times 2^-EV / 2^-EV'
    f32 cubeSkyScale = 0.0f;
    f32 causticsIntensity = 0.0f;            // +0xe78
    f32 causticsReflectionIntensity = 0.0f;  // +0xe7c
    u8 causticsOverride = 0;                 // +0xe80: 1: the next two replace the parameters
    u8 padE81[3] = {};
    u32 causticsFrameCycleOverride = 0;      // +0xe84
    nn::util::Float3 causticsDirOverride{};  // +0xe88
    u8 reservedE94[0x1c] = {};
    f32 ssrIntensityScale = 0.0f;            // +0xeb0
    f32 timeHours = 0.0f;                    // +0xeb4: the world clock in hours
    f32 windClock = 0.0f;                    // +0xeb8: advanced by the update
    // +0xebc: env 0x270, 0 with EnvFlag::ClearUnk80; its writer and use are not known
    nn::util::Float4 unkEbc{};
    f32 depthFloorOffset = 0.0f;             // +0xecc: added to the views' depth floors
    f32 noseShadowDeformRatio = 0.0f;        // +0xed0
    nn::util::Float4 lightColor{};           // +0xed4: the light temperature's colour times its scale
    f32 lightKelvin = 0.0f;                  // +0xee4
    f32 lightTint = 0.0f;                    // +0xee8
    f32 lightScale = 0.0f;                   // +0xeec
    f32 localShadowAoRatioToSubChara = 0.0f;  // +0xef0
    f32 unkEf4 = 0.0f;                       // +0xef4
    EnvEf8* pEf8 = nullptr;                  // +0xef8
    u8 reservedF00[8] = {};
    f32 cameraSidePlanes[4][4] = {};         // +0xf08: ViewCamera::sidePlanes
    u8 cameraReserved48[0x60] = {};          // +0xf48: ViewCamera::reserved48
    f32 cameraViewRows[3][4] = {};           // +0xfa8
    u8 cameraReservedD8[0x30] = {};          // +0xfd8
    f32 cameraViewColumns[4][4] = {};        // +0x1008
    f32 cameraProjection[4][4] = {};         // +0x1048
    f32 cameraInverseProjection[4][4] = {};  // +0x1088
    f32 cameraNearDistance = 0.0f;           // +0x10c8
    f32 cameraFarDistance = 0.0f;            // +0x10cc
    u8 cameraReserved1d0[0x10] = {};         // +0x10d0
    f32 cameraInvTanHalfFovy = 0.0f;         // +0x10e0
    f32 cameraFadeScale = 0.0f;              // +0x10e4
    u8 cameraReserved1e8[8] = {};            // +0x10e8
    sead::CameraWorldBounds cameraWorldBounds{};   // +0x10f0
    u8 cameraReserved268[2] = {};            // +0x1168: the copy's last two bytes
    u8 reserved116a[0xe] = {};
    RmSceneFlag1178 flags1178 = RmSceneFlag1178::None;  // +0x1178
    u8 reserved1179[7] = {};
    u32 lightActorCount = 0;                 // +0x1180
    u8 reserved1184[4] = {};
    void* const* ppLightActors = nullptr;    // +0x1188
    u8 reserved1190[0x10] = {};
    u8 inVolume0 = 0;                        // +0x11a0: the flags Volume0 to 3 of the graphics volume the camera is in
    u8 inVolume1 = 0;                        // +0x11a1
    u8 inVolume2 = 0;                        // +0x11a2
    u8 inVolume3 = 0;                        // +0x11a3
    u8 reserved11a4[1] = {};
    u8 volumeFogAreaStorages = 0;            // +0x11a5: 1: the volume fog reads the views' storage blocks
    u8 holdsResolution = 0;                  // +0x11a6: bit 0: the 3D's scale stays
    u8 defaultDofFovy = 0;                   // +0x11a7: bit 0: the depth of field keeps the default angle
    u8 blendsDofFovy = 0;                    // +0x11a8: 1: back to the camera's angle
    u8 upscales = 0;                         // +0x11a9: bit 0: the network enlarges the 3D
    u8 followsDisplaySize = 0;               // +0x11aa: bit 0: the base size is at most the display's, too
    u8 usesAnySize = 0;                      // +0x11ab: 1: the 3D's height needs no step
    u8 reserved11ac[0x10] = {};
    RmUint3 manualStaticDepthShadowAabbMin;  // +0x11bc: the shadow setting's
    RmUint3 manualStaticDepthShadowAabbMax;  // +0x11c8
    u8 isEnableAutoCalcSdShadowAabb = 0;     // +0x11d4
    u8 staticDepthShadowOn = 0;              // +0x11d5
    u8 reserved11d6[0x14e8 - 0x11d6] = {};
    s32 antiAliasing = 0;                    // +0x14e8 (the name is a guess)
    f32 dofFovyBlend = 0.0f;                 // +0x14ec: 1: the camera's angle
    // +0x14f0: 1: the ambient comes from the spherical harmonics, not the cube (Volume3: 0, Volume1 or the flag: 1)
    f32 shAmbient = 0.0f;
    u8 reserved14f4[4] = {};
    f32 unk14f8 = 0.0f;                      // +0x14f8: env 0x448: 0 in every capture
    u8 reserved14fc[8] = {};
    f32 staticDepthShadowGaussianNum = 0.0f; // +0x1504: the world's
    f32 staticDepthShadowClampMin = 0.0f;    // +0x1508
    f32 staticDepthShadowClampMax = 0.0f;    // +0x150c
    f32 lodReferenceHeight = 0.0f;           // +0x1510
    u8 reserved1514[0x14] = {};
    f32 cloudShadowFadeInStart = 0.0f;       // +0x1528
    f32 cloudShadowFadeInRange = 0.0f;       // +0x152c
    f32 lightDirectionBlend = 0.0f;          // +0x1530: the main light's direction to EnvLights::pAddSpec's
    f32 unk1534 = 0.0f;                      // +0x1534: env 0x450: 1 in every capture; its writer is not known
    u8 reserved1538[4] = {};
    StageMode stageMode = StageMode::Mode1;  // +0x153c
    f32 charaLightDampWidth = 0.0f;          // +0x1540: the override settings'
    u8 overridesCharaLightDampWidth = 0;     // +0x1544
    u8 reserved1545[3] = {};
    nn::util::Float3 lightDirectionOverride{};   // +0x1548
    u8 overrideLightDirection = 0;           // +0x1554: 1: in place of the blended direction
    u8 isDungeon = 0;                        // +0x1555: 1 in rendering mode Dungeon
    u8 reserved1556[0x12] = {};
    nn::util::Float4 paraFilterColor{};      // +0x1568: the world's override settings' values
    nn::util::Float2 paraFilterFadeStartPos{};  // +0x1578
    nn::util::Float2 paraFilterFadeEndPos{};  // +0x1580
    u8 enableParaFilter = 0;                 // +0x1588
    u8 reserved1589[0x14] = {};
    u8 enableSsaoMacroMode = 0;              // +0x159d
    u8 reserved159e[0x53] = {};
    u8 unk15f1 = 0;                          // +0x15f1
    u8 unk15f2 = 0;                          // +0x15f2
    u8 reserved15f3[0xd] = {};
};
static_assert(NN_OFFSETOF(RmScene, pGate968) == 0x968);
static_assert(NN_OFFSETOF(RmScene, itemCount) == 0x988);
static_assert(NN_OFFSETOF(RmScene, pItems) == 0x990);
static_assert(NN_OFFSETOF(RmScene, lights) == 0x9a8);
static_assert(NN_OFFSETOF(RmScene, pB00) == 0xb00);
static_assert(NN_OFFSETOF(RmScene, pCubeFar) == 0xb10);
static_assert(NN_OFFSETOF(RmScene, pCascades) == 0xb28);
static_assert(NN_OFFSETOF(RmScene, pQuality) == 0xb30);
static_assert(NN_OFFSETOF(RmScene, pShadowBoxes) == 0xb60);
static_assert(NN_OFFSETOF(RmScene, pFluid) == 0xb68);
static_assert(NN_OFFSETOF(RmScene, pB78) == 0xb78);
static_assert(NN_OFFSETOF(RmScene, pB88) == 0xb88);
static_assert(NN_OFFSETOF(RmScene, pB90) == 0xb90);
static_assert(NN_OFFSETOF(RmScene, pBa0) == 0xba0);
static_assert(NN_OFFSETOF(RmScene, pLocalShadow) == 0xba8);
static_assert(NN_OFFSETOF(RmScene, pExposure) == 0xbb8);
static_assert(NN_OFFSETOF(RmScene, pCubeProbe) == 0xbf0);
static_assert(NN_OFFSETOF(RmScene, pShadingAnalyzer) == 0xc00);
static_assert(NN_OFFSETOF(RmScene, pScreenSpaceShadow) == 0xc08);
static_assert(NN_OFFSETOF(RmScene, pC10) == 0xc10);
static_assert(NN_OFFSETOF(RmScene, pViewBlocks) == 0xc18);
static_assert(NN_OFFSETOF(RmScene, pSsao) == 0xc28);
static_assert(NN_OFFSETOF(RmScene, pVolumeFog) == 0xc50);
static_assert(NN_OFFSETOF(RmScene, pWaterSurface) == 0xc58);
static_assert(NN_OFFSETOF(RmScene, pWaterVolumes) == 0xc60);
static_assert(NN_OFFSETOF(RmScene, pSkySource) == 0xc98);
static_assert(NN_OFFSETOF(RmScene, pSky) == 0xca0);
static_assert(NN_OFFSETOF(RmScene, pCa8) == 0xca8);
static_assert(NN_OFFSETOF(RmScene, paramMutex) == 0xcf8);
static_assert(NN_OFFSETOF(RmScene, pEnvParamResource) == 0xd28);
static_assert(NN_OFFSETOF(RmScene, pLodParamResource) == 0xd50);
static_assert(NN_OFFSETOF(RmScene, hemisphereColors) == 0xd58);
static_assert(NN_OFFSETOF(RmScene, lodDistanceLimit) == 0xd8c);
static_assert(NN_OFFSETOF(RmScene, ev) == 0xda8);
static_assert(NN_OFFSETOF(RmScene, unkDb4) == 0xdb4);
static_assert(NN_OFFSETOF(RmScene, causticsShadowAffectedRatioMax) == 0xdc8);
static_assert(NN_OFFSETOF(RmScene, blendWeight) == 0xdd4);
static_assert(NN_OFFSETOF(RmScene, windSpeed) == 0xdf8);
static_assert(NN_OFFSETOF(RmScene, renderFlags) == 0xe20);
static_assert(NN_OFFSETOF(RmScene, flagsE2c) == 0xe2c);
static_assert(NN_OFFSETOF(RmScene, lodFlags) == 0xe30);
static_assert(NN_OFFSETOF(RmScene, envFlags) == 0xe34);
static_assert(NN_OFFSETOF(RmScene, baseFrameSize) == 0xe58);
static_assert(NN_OFFSETOF(RmScene, pResolution) == 0xb48);
static_assert(NN_OFFSETOF(RmScene, secondItemCount) == 0x998);
static_assert(NN_OFFSETOF(RmScene, unkD90) == 0xd90);
static_assert(NN_OFFSETOF(RmScene, restartsView) == 0xe40);
static_assert(NN_OFFSETOF(RmScene, resolutionHoldFrames) == 0xe66);
static_assert(NN_OFFSETOF(RmScene, lightActorCount) == 0x1180);
static_assert(NN_OFFSETOF(RmScene, holdsResolution) == 0x11a6);
static_assert(NN_OFFSETOF(RmScene, usesAnySize) == 0x11ab);
static_assert(NN_OFFSETOF(RmScene, antiAliasing) == 0x14e8);
static_assert(NN_OFFSETOF(RmScene, lodReferenceHeight) == 0x1510);
static_assert(NN_OFFSETOF(RmScene, pSizeParamResource) == 0xd18);
static_assert(NN_OFFSETOF(RmScene, outputSize) == 0xe50);
static_assert(NN_OFFSETOF(RmScene, upscales) == 0x11a9);
static_assert(NN_OFFSETOF(RmScene, paramContext) == 0xe64);
static_assert(NN_OFFSETOF(RmScene, shadowOffsetViewzFactor) == 0xe68);
static_assert(NN_OFFSETOF(RmScene, causticsOverride) == 0xe80);
static_assert(NN_OFFSETOF(RmScene, causticsDirOverride) == 0xe88);
static_assert(NN_OFFSETOF(RmScene, ssrIntensityScale) == 0xeb0);
static_assert(NN_OFFSETOF(RmScene, lightColor) == 0xed4);
static_assert(NN_OFFSETOF(RmScene, pEf8) == 0xef8);
static_assert(NN_OFFSETOF(RmScene, cameraSidePlanes) == 0xf08);
static_assert(NN_OFFSETOF(RmScene, cameraViewRows) == 0xfa8);
static_assert(NN_OFFSETOF(RmScene, cameraNearDistance) == 0x10c8);
static_assert(NN_OFFSETOF(RmScene, cameraWorldBounds) == 0x10f0);
static_assert(NN_OFFSETOF(RmScene, flags1178) == 0x1178);
static_assert(NN_OFFSETOF(RmScene, inVolume0) == 0x11a0);
static_assert(NN_OFFSETOF(RmScene, volumeFogAreaStorages) == 0x11a5);
static_assert(NN_OFFSETOF(RmScene, manualStaticDepthShadowAabbMin) == 0x11bc);
static_assert(NN_OFFSETOF(RmScene, staticDepthShadowOn) == 0x11d5);
static_assert(NN_OFFSETOF(RmScene, shAmbient) == 0x14f0);
static_assert(NN_OFFSETOF(RmScene, staticDepthShadowClampMin) == 0x1508);
static_assert(NN_OFFSETOF(RmScene, cloudShadowFadeInStart) == 0x1528);
static_assert(NN_OFFSETOF(RmScene, stageMode) == 0x153c);
static_assert(NN_OFFSETOF(RmScene, overridesCharaLightDampWidth) == 0x1544);
static_assert(NN_OFFSETOF(RmScene, isDungeon) == 0x1555);
static_assert(NN_OFFSETOF(RmScene, unk15f1) == 0x15f1);
static_assert(sizeof(RmScene) == 0x1600);

// ---- The stage's GameBancParam (the SceneShadowSetting copy) ----------------
//
// The parameter getters are the engine's: each returns the field of the first object of the $parent chain that sets
// it, else the object's default.

// A shadow box item of the stage's list (its $parent cast takes SceneShadowParamTypeId).
struct ShadowBoxParam : agl::utl::InheritedParameterObj<ShadowBoxParam> {
    u8 reserved28[0x10] = {};
    RmUint3 value14{};                   // +0x38: the box's value14
    nn::util::Float3 translation{};      // +0x44
    nn::util::Float3 rotation{};         // +0x50: Euler angles
    nn::util::Float3 halfExtent{};       // +0x5c
    f32 value20 = 0.0f;                  // +0x68
    u8 ownTranslation = 0;               // +0x6c
    u8 ownRotation = 0;                  // +0x6d
    u8 ownHalfExtent = 0;                // +0x6e
    u8 ownValue14 = 0;                   // +0x6f
    u8 ownValue20 = 0;                   // +0x70
};
static_assert(NN_OFFSETOF(ShadowBoxParam, value14) == 0x38);
static_assert(NN_OFFSETOF(ShadowBoxParam, translation) == 0x44);
static_assert(NN_OFFSETOF(ShadowBoxParam, rotation) == 0x50);
static_assert(NN_OFFSETOF(ShadowBoxParam, halfExtent) == 0x5c);
static_assert(NN_OFFSETOF(ShadowBoxParam, value20) == 0x68);
static_assert(NN_OFFSETOF(ShadowBoxParam, ownTranslation) == 0x6c);
static_assert(NN_OFFSETOF(ShadowBoxParam, ownValue20) == 0x70);
/// ShadowBoxParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&SceneShadowParamTypeId,
                                 agl::utl::Inherit<&ShadowBoxParam::translation, &ShadowBoxParam::ownTranslation>,
                                 agl::utl::Inherit<&ShadowBoxParam::rotation, &ShadowBoxParam::ownRotation>,
                                 agl::utl::Inherit<&ShadowBoxParam::halfExtent, &ShadowBoxParam::ownHalfExtent>,
                                 agl::utl::Inherit<&ShadowBoxParam::value14, &ShadowBoxParam::ownValue14>,
                                 agl::utl::Inherit<&ShadowBoxParam::value20, &ShadowBoxParam::ownValue20>>
InheritedValues(const ShadowBoxParam*) { return {}; }

struct ShadowBoxParamGroup {
    u8 reserved00[8] = {};
    s32 count = 0;                                   // +0x08
    u8 pad0c[4] = {};
    const ShadowBoxParam* const* ppItems = nullptr;  // +0x10
    const ShadowBoxParamGroup* pNext = nullptr;      // +0x18
};
static_assert(NN_OFFSETOF(ShadowBoxParamGroup, count) == 0x08);
static_assert(NN_OFFSETOF(ShadowBoxParamGroup, ppItems) == 0x10);
static_assert(NN_OFFSETOF(ShadowBoxParamGroup, pNext) == 0x18);
static_assert(sizeof(ShadowBoxParamGroup) == 0x20);

// The stage's SceneShadowSetting ([GameBancParam+0x240]; its $parent cast takes SceneShadowParamTypeId). The names are
// its field visitor's (scene_shadow_setting_parse). The scene's staticDepthShadowOn takes IsEnableFadeStaticDepthShadow
// (+0x6e), IsEnableStaticDepthShadow (+0x70) the scene's lodFlags bit 0.
struct SceneShadowSetting : agl::utl::InheritedParameterObj<SceneShadowSetting> {
    u8 reserved28[0x10] = {};
    f32 cloudShadowFadeInRange = 0.0f;             // +0x38
    f32 cloudShadowFadeInStart = 0.0f;             // +0x3c
    RmUint3 manualStaticDepthShadowAabbMax{};      // +0x40
    RmUint3 manualStaticDepthShadowAabbMin{};      // +0x4c
    f32 polygonOffsetOffset = 0.0f;                // +0x58
    f32 polygonOffsetScale = 0.0f;                 // +0x5c
    u32 shadowSoftnessRatio = 0;                   // +0x60
    f32 terrainPolygonOffsetOffset = 0.0f;         // +0x64
    f32 terrainPolygonOffsetScale = 0.0f;          // +0x68
    u8 isDgnLocalDepthAoWithIntensity = 0;         // +0x6c
    u8 isEnableAutoCalcSdShadowAabb = 0;           // +0x6d
    u8 isEnableFadeStaticDepthShadow = 0;          // +0x6e
    u8 isEnableScreenSpaceShadow = 0;              // +0x6f
    u8 isEnableStaticDepthShadow = 0;              // +0x70
    u8 isEnableStaticLocalDepthShadow = 0;         // +0x71
    u8 isIncludeFarActorToShadow = 0;              // +0x72
    u8 isOverwritePolygonOffset = 0;               // +0x73
    u8 isOverwriteTerrainPolygonOffset = 0;        // +0x74
    u8 useJitteringAndBlurAtLds = 0;               // +0x75
    u8 ownShadowSoftnessRatio = 0;                 // +0x76
    u8 ownIsEnableScreenSpaceShadow = 0;           // +0x77
    u8 ownIsIncludeFarActorToShadow = 0;           // +0x78
    u8 ownIsEnableStaticDepthShadow = 0;           // +0x79
    u8 ownIsEnableFadeStaticDepthShadow = 0;       // +0x7a
    u8 ownIsEnableAutoCalcSdShadowAabb = 0;        // +0x7b
    u8 ownManualStaticDepthShadowAabbMin = 0;      // +0x7c
    u8 ownManualStaticDepthShadowAabbMax = 0;      // +0x7d
    u8 ownIsEnableStaticLocalDepthShadow = 0;      // +0x7e
    u8 ownIsDgnLocalDepthAoWithIntensity = 0;      // +0x7f
    u8 ownUseJitteringAndBlurAtLds = 0;            // +0x80
    u8 ownCloudShadowFadeInStart = 0;              // +0x81
    u8 ownCloudShadowFadeInRange = 0;              // +0x82
    u8 ownIsOverwriteTerrainPolygonOffset = 0;     // +0x83
    u8 ownTerrainPolygonOffsetScale = 0;           // +0x84
    u8 ownTerrainPolygonOffsetOffset = 0;          // +0x85
    u8 ownIsOverwritePolygonOffset = 0;            // +0x86
    u8 ownPolygonOffsetScale = 0;                  // +0x87
    u8 ownPolygonOffsetOffset = 0;                 // +0x88
};
static_assert(NN_OFFSETOF(SceneShadowSetting, cloudShadowFadeInRange) == 0x38);
static_assert(NN_OFFSETOF(SceneShadowSetting, manualStaticDepthShadowAabbMax) == 0x40);
static_assert(NN_OFFSETOF(SceneShadowSetting, manualStaticDepthShadowAabbMin) == 0x4c);
static_assert(NN_OFFSETOF(SceneShadowSetting, shadowSoftnessRatio) == 0x60);
static_assert(NN_OFFSETOF(SceneShadowSetting, isDgnLocalDepthAoWithIntensity) == 0x6c);
static_assert(NN_OFFSETOF(SceneShadowSetting, useJitteringAndBlurAtLds) == 0x75);
static_assert(NN_OFFSETOF(SceneShadowSetting, ownShadowSoftnessRatio) == 0x76);
static_assert(NN_OFFSETOF(SceneShadowSetting, ownPolygonOffsetOffset) == 0x88);
/// SceneShadowSetting's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&SceneShadowParamTypeId,
                                 agl::utl::Inherit<&SceneShadowSetting::shadowSoftnessRatio,
                                                   &SceneShadowSetting::ownShadowSoftnessRatio>,
                                 // scene_shadow_setting_ss_enable:
                                 agl::utl::Inherit<&SceneShadowSetting::isEnableScreenSpaceShadow,
                                                   &SceneShadowSetting::ownIsEnableScreenSpaceShadow>,
                                 agl::utl::Inherit<&SceneShadowSetting::isIncludeFarActorToShadow,
                                                   &SceneShadowSetting::ownIsIncludeFarActorToShadow>,
                                 agl::utl::Inherit<&SceneShadowSetting::isEnableStaticDepthShadow,
                                                   &SceneShadowSetting::ownIsEnableStaticDepthShadow>,
                                 agl::utl::Inherit<&SceneShadowSetting::isEnableFadeStaticDepthShadow,
                                                   &SceneShadowSetting::ownIsEnableFadeStaticDepthShadow>,
                                 agl::utl::Inherit<&SceneShadowSetting::isEnableAutoCalcSdShadowAabb,
                                                   &SceneShadowSetting::ownIsEnableAutoCalcSdShadowAabb>,
                                 agl::utl::Inherit<&SceneShadowSetting::manualStaticDepthShadowAabbMin,
                                                   &SceneShadowSetting::ownManualStaticDepthShadowAabbMin>,
                                 agl::utl::Inherit<&SceneShadowSetting::manualStaticDepthShadowAabbMax,
                                                   &SceneShadowSetting::ownManualStaticDepthShadowAabbMax>,
                                 agl::utl::Inherit<&SceneShadowSetting::isEnableStaticLocalDepthShadow,
                                                   &SceneShadowSetting::ownIsEnableStaticLocalDepthShadow>,
                                 agl::utl::Inherit<&SceneShadowSetting::isDgnLocalDepthAoWithIntensity,
                                                   &SceneShadowSetting::ownIsDgnLocalDepthAoWithIntensity>,
                                 agl::utl::Inherit<&SceneShadowSetting::useJitteringAndBlurAtLds,
                                                   &SceneShadowSetting::ownUseJitteringAndBlurAtLds>,
                                 agl::utl::Inherit<&SceneShadowSetting::cloudShadowFadeInStart,
                                                   &SceneShadowSetting::ownCloudShadowFadeInStart>,
                                 agl::utl::Inherit<&SceneShadowSetting::cloudShadowFadeInRange,
                                                   &SceneShadowSetting::ownCloudShadowFadeInRange>,
                                 agl::utl::Inherit<&SceneShadowSetting::isOverwriteTerrainPolygonOffset,
                                                   &SceneShadowSetting::ownIsOverwriteTerrainPolygonOffset>,
                                 agl::utl::Inherit<&SceneShadowSetting::terrainPolygonOffsetScale,
                                                   &SceneShadowSetting::ownTerrainPolygonOffsetScale>,
                                 agl::utl::Inherit<&SceneShadowSetting::terrainPolygonOffsetOffset,
                                                   &SceneShadowSetting::ownTerrainPolygonOffsetOffset>,
                                 agl::utl::Inherit<&SceneShadowSetting::isOverwritePolygonOffset,
                                                   &SceneShadowSetting::ownIsOverwritePolygonOffset>,
                                 agl::utl::Inherit<&SceneShadowSetting::polygonOffsetScale,
                                                   &SceneShadowSetting::ownPolygonOffsetScale>,
                                 agl::utl::Inherit<&SceneShadowSetting::polygonOffsetOffset,
                                                   &SceneShadowSetting::ownPolygonOffsetOffset>>
InheritedValues(const SceneShadowSetting*) { return {}; }

/// The stage's GameBancParam (the stage parameter object; its $parent cast takes GameBancParamTypeId).
struct GUEST_CLASS(vt_game_banc_param) GameBancParam : agl::utl::InheritedParameterObj<GameBancParam> {
    u8 reserved28[0x48] = {};
    s32 worldAabbMax[3] = {};                                 // +0x070
    s32 worldAabbMin[3] = {};                                 // +0x07c
    u8 ownWorldAabbMin = 0;                                   // +0x088
    u8 ownWorldAabbMax = 0;                                   // +0x089
    u8 reserved08a[6] = {};
    const char* pBakeName = nullptr;                          // +0x090
    u8 reserved098[0x68] = {};
    const char* pStageName = nullptr;                         // +0x100
    u8 reserved108[0x60] = {};
    const void* pHeightMapParam = nullptr;                    // +0x168: the HeightMapParam
    u8 reserved170[0x90] = {};
    ParamObjGroup<WaterFogParam> waterFogs;                   // +0x200
    u8 reserved220[0x20] = {};
    const SceneShadowSetting* pSceneShadowSetting = nullptr;  // +0x240
    u8 reserved248[0x20] = {};
    ShadowBoxParamGroup shadowBoxGroups;                      // +0x268
    u8 reserved288[8] = {};
    const char* pWorldMgrName = nullptr;                      // +0x290: empty: the default world
    u8 reserved298[4] = {};
    s32 bakeModeOverride = 0;                                 // +0x29c: 1 or 2: the mode, with pBakeName
    u8 reserved2a0[0x10] = {};
    nn::util::Float3 causticsDir{};                           // +0x2b0
    u32 causticsFrameCycle = 0;                               // +0x2bc
    u8 reserved2c0[4] = {};
    u32 envEffectType = 0;                                           // +0x2c4: 15: the water surface takes variation 3
    u8 reserved2c8[0x20] = {};
    s32 bakeMode = 0;                                         // +0x2e8: BakeStream::mode
    u8 reserved2ec[0x14] = {};
    u32 bakeVariant = 0;                                      // +0x300: which textures of baked light the terrain has
    u32 colourVariant = 0;                                    // +0x304: which colour textures
    u8 reserved308[0x2c] = {};
    StageMode mode = StageMode::Mode1;                        // +0x334: the mode StageMode::FromParam takes
    f32 wetAreaFadeTime = 0.0f;                                            // +0x338
    u8 reserved33c[0xa] = {};
    // +0x346: non-zero: the item's waterFogOffsetOn is 1
    u8 enableWaterFogOffset = 0;
    u8 indirectResolutionFull = 0;                                           // +0x347: the scene's unk15f1
    u8 reserved348[5] = {};
    u8 isEnableBakeAO = 0;                                            // +0x34d
    u8 isEnableBakeLight = 0;                                            // +0x34e
    u8 hasBakeLight = 0;                                      // +0x34f
    u8 isEnableBakeTextureLOD = 0;                            // +0x350
    u8 reserved351[7] = {};
    u8 b00 = 0;                                               // +0x358: the b00 object's byte
    u8 reserved359[4] = {};
    u8 causticsOverride = 0;                                  // +0x35d
    u8 reserved35e[0x13] = {};
    u8 ownStageName = 0;                                      // +0x371
    u8 ownWorldMgrName = 0;                                   // +0x372
    u8 reserved373[0x10] = {};
    u8 ownColourVariant = 0;                                  // +0x383
    u8 ownBakeVariant = 0;                                    // +0x384
    u8 reserved385[9] = {};
    u8 ownBakeMode = 0;                                       // +0x38e
    u8 ownBakeModeOverride = 0;                               // +0x38f
    u8 ownBakeName = 0;                                       // +0x390
    u8 reserved391 = 0;
    u8 ownIsEnableBakeAO = 0;                                         // +0x392
    u8 ownIsEnableBakeLight = 0;                                         // +0x393
    u8 ownHasBakeLight = 0;                                   // +0x394
    u8 ownIsEnableBakeTextureLOD = 0;                         // +0x395
    u8 reserved396[0x14] = {};
    u8 ownWaterFogs = 0;                                      // +0x3aa
    u8 ownEnableWaterFogOffset = 0;                                         // +0x3ab
    u8 ownShadowBoxGroups = 0;                                // +0x3ac
    u8 ownWetAreaFadeTime = 0;                                          // +0x3ad
    u8 reserved3ae[0xb] = {};
    u8 ownEnvEffectType = 0;                                         // +0x3b9
    u8 reserved3ba[6] = {};
    u8 ownSceneShadowSetting = 0;                             // +0x3c0
    u8 reserved3c1[4] = {};
    u8 ownHeightMapParam = 0;                                 // +0x3c5
    u8 reserved3c6[6] = {};
    u8 ownMode = 0;                                           // +0x3cc
    u8 ownIndirectResolutionFull = 0;                                        // +0x3cd
    u8 reserved3ce[4] = {};
    u8 ownB00 = 0;                                            // +0x3d2
    u8 ownCausticsOverride = 0;                               // +0x3d3
    u8 ownCausticsFrameCycle = 0;                             // +0x3d4
    u8 ownCausticsDir = 0;                                    // +0x3d5

    /// The seed of the resource name's hash (the name of its type, a string's address)
    GUEST_VIRTUAL(0x60) u64 GetNameHashSeed() const;
};
static_assert(NN_OFFSETOF(GameBancParam, pStageName) == 0x100);
static_assert(NN_OFFSETOF(GameBancParam, pHeightMapParam) == 0x168);
static_assert(NN_OFFSETOF(GameBancParam, pWorldMgrName) == 0x290);
static_assert(NN_OFFSETOF(GameBancParam, ownWorldMgrName) == 0x372);
static_assert(NN_OFFSETOF(GameBancParam, envEffectType) == 0x2c4);
static_assert(NN_OFFSETOF(GameBancParam, ownStageName) == 0x371);
static_assert(NN_OFFSETOF(GameBancParam, ownEnvEffectType) == 0x3b9);
static_assert(NN_OFFSETOF(GameBancParam, waterFogs) == 0x200);
static_assert(NN_OFFSETOF(GameBancParam, pSceneShadowSetting) == 0x240);
static_assert(NN_OFFSETOF(GameBancParam, shadowBoxGroups) == 0x268);
static_assert(NN_OFFSETOF(GameBancParam, causticsDir) == 0x2b0);
static_assert(NN_OFFSETOF(GameBancParam, causticsFrameCycle) == 0x2bc);
static_assert(NN_OFFSETOF(GameBancParam, bakeVariant) == 0x300);
static_assert(NN_OFFSETOF(GameBancParam, colourVariant) == 0x304);
static_assert(NN_OFFSETOF(GameBancParam, isEnableBakeAO) == 0x34d);
static_assert(NN_OFFSETOF(GameBancParam, ownColourVariant) == 0x383);
static_assert(NN_OFFSETOF(GameBancParam, ownIsEnableBakeAO) == 0x392);
static_assert(NN_OFFSETOF(GameBancParam, mode) == 0x334);
static_assert(NN_OFFSETOF(GameBancParam, wetAreaFadeTime) == 0x338);
static_assert(NN_OFFSETOF(GameBancParam, enableWaterFogOffset) == 0x346);
static_assert(NN_OFFSETOF(GameBancParam, bakeModeOverride) == 0x29c);
static_assert(NN_OFFSETOF(GameBancParam, bakeMode) == 0x2e8);
static_assert(NN_OFFSETOF(GameBancParam, hasBakeLight) == 0x34f);
static_assert(NN_OFFSETOF(GameBancParam, ownBakeMode) == 0x38e);
static_assert(NN_OFFSETOF(GameBancParam, ownHasBakeLight) == 0x394);
static_assert(NN_OFFSETOF(GameBancParam, indirectResolutionFull) == 0x347);
static_assert(NN_OFFSETOF(GameBancParam, b00) == 0x358);
static_assert(NN_OFFSETOF(GameBancParam, causticsOverride) == 0x35d);
static_assert(NN_OFFSETOF(GameBancParam, ownWaterFogs) == 0x3aa);
static_assert(NN_OFFSETOF(GameBancParam, ownWetAreaFadeTime) == 0x3ad);
static_assert(NN_OFFSETOF(GameBancParam, ownSceneShadowSetting) == 0x3c0);
static_assert(NN_OFFSETOF(GameBancParam, ownHeightMapParam) == 0x3c5);
static_assert(NN_OFFSETOF(GameBancParam, ownMode) == 0x3cc);
static_assert(NN_OFFSETOF(GameBancParam, ownIndirectResolutionFull) == 0x3cd);
static_assert(NN_OFFSETOF(GameBancParam, ownB00) == 0x3d2);
static_assert(NN_OFFSETOF(GameBancParam, ownCausticsDir) == 0x3d5);
/// GameBancParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&GameBancParamTypeId,
                                 agl::utl::Inherit<&GameBancParam::worldAabbMin, &GameBancParam::ownWorldAabbMin>,
                                 agl::utl::Inherit<&GameBancParam::worldAabbMax, &GameBancParam::ownWorldAabbMax>,
                                 agl::utl::Inherit<&GameBancParam::pStageName, &GameBancParam::ownStageName>,
                                 agl::utl::Inherit<&GameBancParam::pWorldMgrName, &GameBancParam::ownWorldMgrName>,
                                 agl::utl::Inherit<&GameBancParam::colourVariant, &GameBancParam::ownColourVariant>,
                                 agl::utl::Inherit<&GameBancParam::bakeVariant, &GameBancParam::ownBakeVariant>,
                                 agl::utl::Inherit<&GameBancParam::bakeMode, &GameBancParam::ownBakeMode>,
                                 agl::utl::Inherit<&GameBancParam::bakeModeOverride,
                                                   &GameBancParam::ownBakeModeOverride>,
                                 agl::utl::Inherit<&GameBancParam::pBakeName, &GameBancParam::ownBakeName>,
                                 agl::utl::Inherit<&GameBancParam::isEnableBakeAO, &GameBancParam::ownIsEnableBakeAO>,
                                 agl::utl::Inherit<&GameBancParam::isEnableBakeLight, &GameBancParam::ownIsEnableBakeLight>,
                                 agl::utl::Inherit<&GameBancParam::hasBakeLight, &GameBancParam::ownHasBakeLight>,
                                 agl::utl::Inherit<&GameBancParam::isEnableBakeTextureLOD,
                                                   &GameBancParam::ownIsEnableBakeTextureLOD>,
                                 // scene_env_param_handle_list:
                                 agl::utl::Inherit<&GameBancParam::waterFogs, &GameBancParam::ownWaterFogs>,
                                 agl::utl::Inherit<&GameBancParam::enableWaterFogOffset, &GameBancParam::ownEnableWaterFogOffset>,
                                 agl::utl::Inherit<&GameBancParam::shadowBoxGroups, &GameBancParam::ownShadowBoxGroups>,
                                 agl::utl::Inherit<&GameBancParam::wetAreaFadeTime, &GameBancParam::ownWetAreaFadeTime>,
                                 agl::utl::Inherit<&GameBancParam::envEffectType, &GameBancParam::ownEnvEffectType>,
                                 agl::utl::Inherit<&GameBancParam::pSceneShadowSetting,
                                                   &GameBancParam::ownSceneShadowSetting>,
                                 agl::utl::Inherit<&GameBancParam::pHeightMapParam, &GameBancParam::ownHeightMapParam>,
                                 agl::utl::Inherit<&GameBancParam::mode, &GameBancParam::ownMode>,
                                 agl::utl::Inherit<&GameBancParam::indirectResolutionFull, &GameBancParam::ownIndirectResolutionFull>,
                                 agl::utl::Inherit<&GameBancParam::b00, &GameBancParam::ownB00>,
                                 agl::utl::Inherit<&GameBancParam::causticsOverride,
                                                   &GameBancParam::ownCausticsOverride>,
                                 agl::utl::Inherit<&GameBancParam::causticsFrameCycle,
                                                   &GameBancParam::ownCausticsFrameCycle>,
                                 agl::utl::Inherit<&GameBancParam::causticsDir, &GameBancParam::ownCausticsDir>>
InheritedValues(const GameBancParam*) { return {}; }

// The stage parameter resource: a referenced resource holding the stage's GameBancParam, released into the release
// queue by its name's hash when the last reference goes.
struct GameBancParamResource {
    u8 reserved00[0x38] = {};
    char* pName = nullptr;                   // +0x38: the name buffer
    s32 nameBufferSize = 0;                  // +0x40 (the name is cut at its end)
    u8 reserved44[0x10c] = {};
    const GameBancParam* pParam = nullptr;   // +0x150
    void* pLoad = nullptr;                   // +0x158: bit 0 set: none
    u8 reserved160[4] = {};
    u32 refCount = 0;                        // +0x164
};
static_assert(NN_OFFSETOF(GameBancParamResource, pName) == 0x38);
static_assert(NN_OFFSETOF(GameBancParamResource, nameBufferSize) == 0x40);
static_assert(NN_OFFSETOF(GameBancParamResource, pParam) == 0x150);
static_assert(NN_OFFSETOF(GameBancParamResource, refCount) == 0x164);

// The stage parameter owner: +0x38 the resource it hands out.
struct StageParamOwner {
    u8 reserved00[0x38] = {};
    GameBancParamResource* pResource = nullptr;  // +0x38
};
static_assert(NN_OFFSETOF(StageParamOwner, pResource) == 0x38);

/// Takes the stage's parameter resource when it exists and its object is a GameBancParam (its reference count goes up)
GameBancParamResource* AcquireStageResource(const StageParamOwner& owner);
/// Releases a reference; the last one first queues the resource name's hash for release when the filter accepts it
void ReleaseStageResource(GameBancParamResource* pResource, ResourceReleaseQueue* pQueue);

// The engine's handle functions: a referenced resource (null: none) and its release.
const GameBancParamResource* AcquireGameBancParam(const void* pSlot);
void ReleaseGameBancParam(const GameBancParamResource* pResource);

/// Sets a shader parameter by name, when the set has it
inline void SetParamLocked(RmScene* pScene, RmParamSet* pSet, const char* pName, f32 value) {
    pScene->paramMutex.Lock();
    const s32 index = pSet->FindParam(pScene->paramContext, pName);
    if (index != -1) pSet->SetParam(pScene->paramContext, index, value);
    pScene->paramMutex.Unlock();
}

__attribute__((weak)) extern const RmRoot* const s_pRmRoot;
__attribute__((weak)) extern RmGsys* const s_pRmGsys;
__attribute__((weak)) extern const StageParamOwner* const s_pStageOwner;

// ---- The environment update ------------------------------------------------------------------------------------------

/// The key of the named flag of the stage mode (its name unknown)
constexpr u32 StageModeFlagKey = 0xaae0bd8bu;
/// A named flag's value (0: none of that key, or its object not ready)
u32 LookUpNamedFlag(const NamedFlagTable& table, u32 flagKey);

__attribute__((weak)) extern const NamedFlagTable* const s_pNamedFlags;
__attribute__((weak)) extern EnvPlayer* const s_pEnvPlayer;
__attribute__((weak)) extern const EnvE898* const s_pEnvE898;
__attribute__((weak)) extern const EventManager* const s_pEventManager;
__attribute__((weak)) extern VfxGsysState* const s_pVfxGsys;
__attribute__((weak)) extern ResourceReleaseQueue* const s_pReleaseQueue;
__attribute__((weak)) extern const void* const s_pCasterFallback;
__attribute__((weak)) extern const void* const s_pViewSetupA;
__attribute__((weak)) extern const void* const s_pViewSetupB;
__attribute__((weak)) extern const sead::Camera* const s_pDefaultCamera;
__attribute__((weak)) extern const CameraManager* const s_pCameraManager;
__attribute__((weak)) extern const u64* const s_pCameraUserData;
__attribute__((weak)) extern const char* const s_pOcarinaEventName;

/// The update's a1
struct EnvUpdateArg {
    RmModelScene* pModelScene = nullptr;   // +0x0
    EnvView* pView = nullptr;              // +0x8
    s32 phase = 0;                         // +0x10
};

/// scene_env_procedural_update
void UpdateSceneEnv(RmScene* pScene, const EnvUpdateArg& arg);

// The engine functions the update calls (not ported; the defaults in gsys_Env.cpp do nothing)

/// scene_env_procedural_lights: the item's lights from the scene's light slots
void UpdateProceduralLights(const RmScene* pScene, const EnvLights& lights, RmItem& item, u32 viewIndex,
                            const EnvPlayer* pGraphics);
/// f_831b0320 ([scene+0xef8], 0, the model scene, the view)
void UpdateSceneEf8(EnvEf8* pEf8, RmModelScene* pModelScene, EnvView* pView);
/// f_80492e10 ([scene+0xb60], the model scene, the view): phase 3
void UpdateShadowBoxes(RmShadowBoxList* pShadowBoxes, RmModelScene* pModelScene, EnvView* pView);
/// f_80493d90 ([scene+0xba0], the view, the item's +0x8, +0x10): phase 4
void UpdateBa0(EnvBa0* pBa0, EnvView* pView, const sead::LookAtCamera* pLightAnchor, const void* pUnk10);
/// env_light_gather ([scene+0xba0], 0), view 0 only
void GatherEnvLights(EnvBa0* pBa0);   // EnvLightScene::Gather is its port
/// scene_env_height_map_params: the item's height map words at height y
void CalcHeightMapParams(f32 y, nn::util::Float4* pParam0, nn::util::Float4* pParam1, const void* pHeightMapParam,
                         u32 layer);
/// scene_env_height_map_params_b: the same words without the layer
void CalcHeightMapParamsB(f32 y, nn::util::Float4* pParam0, nn::util::Float4* pParam1, const void* pHeightMapParam);
/// util_hash_murmur64a_cstr
u64 CalcMurmurHash64A(const char* pString, u64 seed);

void ResetSunShadowQuality(RmShadowQuality* pQuality, ShadowQualityClass qualityClass);
void CalcEulerRotation(nn::util::MatrixRowMajor4x3f& out, const nn::util::Float3& angles);
void SetExposureEnv(RmScene* pScene, f32 ev, f32 exposureScale, f32 baseExposureScale);
void ApplySceneBancShadowSetting(RmScene* pScene);
void ApplySceneRenderingMode(RmScene* pScene);

// ---- Shadow cascade light basis --------------

struct CascadeFitState {
    f32 view[12] = {};  // +0x00
    f32 proj[16] = {};  // +0x30
    u8 fitType = 0;     // +0x70
    u8 pad71[3] = {};
};
static_assert(NN_OFFSETOF(CascadeFitState, proj) == 0x30);
static_assert(NN_OFFSETOF(CascadeFitState, fitType) == 0x70);

struct LookAtInput {
    f32 up[3] = {};
    f64 eye[3] = {};
    f64 at[3] = {};
};

void UpdateLookAtCamera(const LookAtInput& cam, f32 outView[12]);
void BuildLightViewLookAt(f32 out[12], const f32 eye[3], const f32 dir[3], const f32 up[3]);
void CalcCascadeLightBasis(const CascadeFitState& state, f32 lightView[12], f32 lightProj[16],
                           const f32 cameraView[12]);
void CalcCascadeLightBasisType2(const CascadeFitState& state, f32 lightView[12], f32 lightProj[16],
                                const f32 upVec[3]);

}  // namespace gsys
