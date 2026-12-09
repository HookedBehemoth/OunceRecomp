// gsys' light renderer: a light of the scene for each particle (Navi's glow, the effects' point lights)
#include "gsys/gsys_VfxLightRenderer.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <memory>

#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Trigonometric.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {
namespace {

using nn::vfx::FindResult;

enum class ValueKind : u8 { Int, Bool, Float, Float3 };

// The groups a missing value turns off in the renderer (f_80836fd0)
enum ValueGroup : u8 { Group_None, Group_NearAlpha, Group_FarAlpha, Group_AlphaFluctuation };

// The light's values, in the order the renderer takes them (f_80836fd0; the resource keeps them by kind, f_8087fb10)
enum LightValue : s32 {
    LightValue_LightType,
    LightValue_IsBindingLightToAxisYEnabled,
    LightValue_IsPointLightOcclusionEnabled,
    LightValue_IsOffsetForOcclusionCheckRayCastDisabled,
    LightValue_IsDisableExposure,
    LightValue_IsValidVolumeFog,
    LightValue_LightSourceRadius,
    LightValue_SpotlightInnerAngleDegree,
    LightValue_SpotlightOuterAngleDegree,
    LightValue_RinglightRadius,
    LightValue_RinglightThickness,
    LightValue_NaviIntensityLow,
    LightValue_NaviIntensityHigh,
    LightValue_NaviEVLow,
    LightValue_NaviEVHigh,
    LightValue_CameraOffset,
    LightValue_InfluenceAreaOfLightForMirror,
    LightValue_AttenuationStartDistance,
    LightValue_ForSnapshot,
    LightValue_AmplifierStartChangeDist,
    LightValue_AmplifierEndChangeDist,
    LightValue_AmplifierInitAmplifyCoef,
    LightValue_ColorScaleValue,
    LightValue_NearAlpha0Distance,
    LightValue_NearAlpha1Distance,
    LightValue_FarAlpha1Distance,
    LightValue_FarAlpha0Distance,
    LightValue_AlphaFluctuationWaveType,
    LightValue_AlphaFluctuationAmplitude,
    LightValue_AlphaFluctuationFrequency,
    LightValue_AlphaFluctuationInitPhase,
    LightValue_AlphaFluctuationIsPhaseRandomEnabled,
    LightValue_IsRotateAxisXEnabled,
    LightValue_IsRotateAxisYEnabled,
    LightValue_IsRotateAxisZEnabled,
    LightValue_RotationType,
    LightValue_RotationAttenuation,
    LightValue_InitialRotationX,
    LightValue_RandomInitialRotationX,
    LightValue_RotationSpeedX,
    LightValue_RandomRotationSpeedX,
    LightValue_IsRotationRandomXEnabled,
    LightValue_IsFluctuationXEnabled,
    LightValue_FluctuationWaveTypeX,
    LightValue_FluctuationAmplitudeX,
    LightValue_FluctuationFrequencyX,
    LightValue_FluctuationInitPhaseX,
    LightValue_IsFluctuationPhaseRandomXEnabled,
    LightValue_InitialRotationY,
    LightValue_RandomInitialRotationY,
    LightValue_RotationSpeedY,
    LightValue_RandomRotationSpeedY,
    LightValue_IsRotationRandomYEnabled,
    LightValue_IsFluctuationYEnabled,
    LightValue_FluctuationWaveTypeY,
    LightValue_FluctuationAmplitudeY,
    LightValue_FluctuationFrequencyY,
    LightValue_FluctuationInitPhaseY,
    LightValue_IsFluctuationPhaseRandomYEnabled,
    LightValue_InitialRotationZ,
    LightValue_RandomInitialRotationZ,
    LightValue_RotationSpeedZ,
    LightValue_RandomRotationSpeedZ,
    LightValue_IsRotationRandomZEnabled,
    LightValue_IsFluctuationZEnabled,
    LightValue_FluctuationWaveTypeZ,
    LightValue_FluctuationAmplitudeZ,
    LightValue_FluctuationFrequencyZ,
    LightValue_FluctuationInitPhaseZ,
    LightValue_IsFluctuationPhaseRandomZEnabled,
    LightValue_ParticleScaleBaseValue,
    LightValue_ParticleScaleRandomness,
    LightValue_Count,
};

struct LightValueDesc {
    ValueKind kind;
    const char* pName;
    const void* pDefault;   // when the renderer does not find it (the engine's constants); null: it stays null
    ValueGroup group;
};

constexpr u8 kFalse = 0;
constexpr u8 kTrue = 1;
constexpr s32 kIntZero = 0;
constexpr f32 kFloat0 = 0.0f;
constexpr f32 kFloat1 = 1.0f;
constexpr f32 kFloat10 = 10.0f;
constexpr f32 kFloat30 = 30.0f;
constexpr f32 kFloat60 = 60.0f;
constexpr f32 kFloat80 = 80.0f;
constexpr f32 kFloat100 = 100.0f;
constexpr nn::util::Float3 kOnes{1.0f, 1.0f, 1.0f};
constexpr nn::util::Float3 kZeros{};

constexpr LightValueDesc kLightValues[LightValue_Count] = {
    {ValueKind::Int, "LightType", nullptr, Group_None},
    {ValueKind::Bool, "IsBindingLightToAxisYEnabled", nullptr, Group_None},
    {ValueKind::Bool, "IsPointLightOcclusionEnabled", nullptr, Group_None},
    {ValueKind::Bool, "IsOffsetForOcclusionCheckRayCastDisabled", nullptr, Group_None},
    {ValueKind::Bool, "IsDisableExposure", nullptr, Group_None},
    {ValueKind::Bool, "IsValidVolumeFog", nullptr, Group_None},
    {ValueKind::Float, "LightSourceRadius", nullptr, Group_None},
    {ValueKind::Float, "SpotlightInnerAngleDegree", nullptr, Group_None},
    {ValueKind::Float, "SpotlightOuterAngleDegree", nullptr, Group_None},
    {ValueKind::Float, "RinglightRadius", nullptr, Group_None},
    {ValueKind::Float, "RinglightThickness", nullptr, Group_None},
    {ValueKind::Float, "NaviIntensityLow", nullptr, Group_None},
    {ValueKind::Float, "NaviIntensityHigh", nullptr, Group_None},
    {ValueKind::Float, "NaviEVLow", nullptr, Group_None},
    {ValueKind::Float, "NaviEVHigh", nullptr, Group_None},
    {ValueKind::Float, "CameraOffset", nullptr, Group_None},
    {ValueKind::Float, "InfluenceAreaOfLightForMirror", nullptr, Group_None},
    {ValueKind::Float, "AttenuationStartDistance", nullptr, Group_None},
    {ValueKind::Bool, "ForSnapshot", nullptr, Group_None},
    {ValueKind::Float3, "AmplifierStartChangeDist", nullptr, Group_None},
    {ValueKind::Float3, "AmplifierEndChangeDist", nullptr, Group_None},
    {ValueKind::Float, "AmplifierInitAmplifyCoef", nullptr, Group_None},
    {ValueKind::Float, "ColorScale/ColorScaleValue", &kFloat1, Group_None},
    {ValueKind::Float, "NearAlpha/NearAlpha0Distance", &kFloat10, Group_NearAlpha},
    {ValueKind::Float, "NearAlpha/NearAlpha1Distance", &kFloat30, Group_NearAlpha},
    {ValueKind::Float, "FarAlpha/FarAlpha1Distance", &kFloat80, Group_FarAlpha},
    {ValueKind::Float, "FarAlpha/FarAlpha0Distance", &kFloat100, Group_FarAlpha},
    {ValueKind::Int, "AlphaFluctuation/WaveType", &kIntZero, Group_AlphaFluctuation},
    {ValueKind::Float, "AlphaFluctuation/Amplitude", &kFloat0, Group_AlphaFluctuation},
    {ValueKind::Float, "AlphaFluctuation/Frequency", &kFloat0, Group_AlphaFluctuation},
    {ValueKind::Float, "AlphaFluctuation/InitPhase", &kFloat0, Group_AlphaFluctuation},
    {ValueKind::Bool, "AlphaFluctuation/IsPhaseRandomEnabled", &kFalse, Group_AlphaFluctuation},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsRotateAxisXEnabled", &kFalse, Group_None},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsRotateAxisYEnabled", &kFalse, Group_None},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsRotateAxisZEnabled", &kFalse, Group_None},
    {ValueKind::Int, "ParticleRotationEulerAngles/RotationType", &kIntZero, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/RotationAttenuation", &kFloat1, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/InitialRotationX", &kFloat0, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/RandomInitialRotationX", &kFloat0, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/RotationSpeedX", &kFloat0, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/RandomRotationSpeedX", &kFloat0, Group_None},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsRotationRandomXEnabled", &kTrue, Group_None},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsFluctuationXEnabled", &kFalse, Group_None},
    {ValueKind::Int, "ParticleRotationEulerAngles/FluctuationWaveTypeX", &kIntZero, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/FluctuationAmplitudeX", &kFloat30, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/FluctuationFrequencyX", &kFloat60, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/FluctuationInitPhaseX", &kFloat0, Group_None},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsFluctuationPhaseRandomXEnabled", &kFalse, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/InitialRotationY", &kFloat0, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/RandomInitialRotationY", &kFloat0, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/RotationSpeedY", &kFloat0, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/RandomRotationSpeedY", &kFloat0, Group_None},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsRotationRandomYEnabled", &kTrue, Group_None},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsFluctuationYEnabled", &kFalse, Group_None},
    {ValueKind::Int, "ParticleRotationEulerAngles/FluctuationWaveTypeY", &kIntZero, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/FluctuationAmplitudeY", &kFloat30, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/FluctuationFrequencyY", &kFloat60, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/FluctuationInitPhaseY", &kFloat0, Group_None},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsFluctuationPhaseRandomYEnabled", &kFalse, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/InitialRotationZ", &kFloat0, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/RandomInitialRotationZ", &kFloat0, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/RotationSpeedZ", &kFloat0, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/RandomRotationSpeedZ", &kFloat0, Group_None},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsRotationRandomZEnabled", &kTrue, Group_None},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsFluctuationZEnabled", &kFalse, Group_None},
    {ValueKind::Int, "ParticleRotationEulerAngles/FluctuationWaveTypeZ", &kIntZero, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/FluctuationAmplitudeZ", &kFloat30, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/FluctuationFrequencyZ", &kFloat60, Group_None},
    {ValueKind::Float, "ParticleRotationEulerAngles/FluctuationInitPhaseZ", &kFloat0, Group_None},
    {ValueKind::Bool, "ParticleRotationEulerAngles/IsFluctuationPhaseRandomZEnabled", &kFalse, Group_None},
    {ValueKind::Float3, "ParticleScaleBasic/ParticleScaleBaseValue", &kOnes, Group_None},
    {ValueKind::Float3, "ParticleScaleBasic/ParticleScaleRandomness", &kZeros, Group_None},
};

// The scene's light kinds (LightType) and the pool each comes from (f_82bea580). The effects name them: type 1 the
// fire walls' "LineLight", type 3 "Spotlight" / "SpotLight_00", type 7 the light shafts' "VolumeBoost" / "LightVolume"
constexpr s32 LightType_Line = 1;     // a segment from the particle along its rotated y (or z) axis
constexpr s32 LightType_Spot = 3;     // a cone down the particle's rotated -y axis
constexpr s32 LightType_Navi = 6;
constexpr s32 LightType_Volume = 7;   // a box the scene draws, placed, turned and sized by the particle

s32 GetLightPool(s32 type) {
    switch (type) {
        case LightType_Line: return 2;
        case LightType_Spot: return 1;
        case LightType_Navi: return 3;
        case LightType_Volume: return 4;
        default: return 0;
    }
}

// A light of the scene's pools (the part the renderer sets for every kind)
struct VfxLight {
    u8 reserved000[0xf8];
    u64 unkF8;           // +0xf8: 0
    u8 reserved100[8];
    s32 unk108;          // +0x108: 3
    u8 reserved10c[0x130 - 0x10c];
    u8 intensity130;     // +0x130: 0xff while the set is shown, else 0
    u8 reserved131;
    u8 flags132;         // +0x132: Flag132_*
    u8 flags133;         // +0x133: bit 0: IsValidVolumeFog
};
static_assert(NN_OFFSETOF(VfxLight, unkF8) == 0xf8);
static_assert(NN_OFFSETOF(VfxLight, unk108) == 0x108);
static_assert(NN_OFFSETOF(VfxLight, flags132) == 0x132);

constexpr u8 Flag132_Shown = 1u << 0;
constexpr u8 Flag132_Exposure = 1u << 5;   // not IsDisableExposure
constexpr u8 Flag132_Snapshot = 1u << 7;   // ForSnapshot

// What a light's runtime cast (its vtable +0x20) returns for the kinds the renderer moves
struct VfxLightColor {
    u8 reserved00[0x18];
    nn::util::Float3 color;   // +0x18: by its luminance
    f32 alpha;                // +0x24
    f32 luminance;            // +0x28
    f32 radius;               // +0x2c
};
struct VfxPointLight : VfxLightColor {
    u8 reserved30[0x14c - 0x30];
    u32 flags;                    // +0x14c: bit 0: it moved
    nn::util::Float3 position;    // +0x150
};
struct VfxNaviLight : VfxLightColor {
    u8 reserved30[0x14c - 0x30];
    nn::util::Float3 position;    // +0x14c
    u8 reserved158[0x168 - 0x158];
    f32 attenuationStart;         // +0x168
};
struct VfxSpotLight : VfxLightColor {
    u8 reserved30[0x14c - 0x30];
    nn::util::Float3 position;    // +0x14c
    nn::util::Float3 direction;   // +0x158: unit
    f32 innerAngle;               // +0x164: radians, below the outer one
    f32 outerAngle;               // +0x168
    u32 unk16c;                   // +0x16c: 0
};
struct VfxLineLight : VfxLightColor {
    u8 reserved30[0x150 - 0x30];
    nn::util::Float3 start;   // +0x150
    nn::util::Float3 end;     // +0x15c
};
struct VfxLightVolume {
    u8 reserved000[0x238];
    nn::util::Float3 position;         // +0x238
    nn::util::Float3 rotation;         // +0x244: Euler angles (radians)
    nn::util::Float3 scale;            // +0x250
    nn::util::Float3 amplifierStart;   // +0x25c: AmplifierStartChangeDist
    nn::util::Float3 amplifierEnd;     // +0x268: AmplifierEndChangeDist
    f32 amplifierCoef;                 // +0x274: AmplifierInitAmplifyCoef
    u8 flags;                          // +0x278: bit 0: changed
};
static_assert(NN_OFFSETOF(VfxPointLight, position) == 0x150);
static_assert(NN_OFFSETOF(VfxSpotLight, direction) == 0x158);
static_assert(NN_OFFSETOF(VfxSpotLight, unk16c) == 0x16c);
static_assert(NN_OFFSETOF(VfxLineLight, end) == 0x15c);
static_assert(NN_OFFSETOF(VfxLightVolume, rotation) == 0x244);
static_assert(NN_OFFSETOF(VfxLightVolume, amplifierCoef) == 0x274);
static_assert(NN_OFFSETOF(VfxLightVolume, flags) == 0x278);
static_assert(NN_OFFSETOF(VfxNaviLight, attenuationStart) == 0x168);

constexpr usize kVirtual_Create = 2;    // a pool's +0x10
constexpr usize kVirtual_Release = 3;   // a pool's +0x18
constexpr usize kVirtual_Cast = 4;      // a light's +0x20
constexpr usize kVirtual_Pool = 6;      // a light's +0x30

// The type's object is made at its first use
const void** GetLightType(const void** pType) {
    if (*pType == nullptr) *pType = engine::pVfxLightTypeVtable + 2;
    return pType;
}

template <typename T>
T* CastLight(VfxLight* pLight, const void** pType) {
    return reinterpret_cast<T*>(engine::CallVirtual<u64>("vfx_light_cast", kVirtual_Cast, pLight, GetLightType(pType)));
}

RmScene* GetScene() { return s_pEnvPlayer != nullptr ? s_pEnvPlayer->pScene : nullptr; }

bool AreLightsOn() { return s_pVfxGsys->areLightsOn == 1; }

f32 Clamp01(f32 value) {   // a NaN gives 0
    const f32 low = 0.0f <= value ? value : 0.0f;
    return low <= 1.0f ? low : 1.0f;
}

bool IsNan3(const nn::util::Float3& v) { return std::isnan(v.x) || std::isnan(v.y) || std::isnan(v.z); }

// A particle's value by where it is kept
const u8* GetParticleValue(const nn::vfx::ParticleAccessor& particle, const nn::vfx::ParticleAttributeRef& attr) {
    const auto* pCpu = reinterpret_cast<const u8*>(particle.pCpuSlot);
    switch (attr.source) {
        case nn::vfx::ParticleAttributeSource_LifeSlot: return reinterpret_cast<const u8*>(particle.pLifeSlot);
        case nn::vfx::ParticleAttributeSource_CpuSlot00: return pCpu;
        case nn::vfx::ParticleAttributeSource_CpuSlot0c: return pCpu + 0x0c;
        case nn::vfx::ParticleAttributeSource_CpuSlot28: return pCpu + 0x28;
        case nn::vfx::ParticleAttributeSource_CpuSlot18: return pCpu + 0x18;
        case nn::vfx::ParticleAttributeSource_CpuSlot1c: return pCpu + 0x1c;
        case nn::vfx::ParticleAttributeSource_CpuSlot20: return pCpu + 0x20;
        case nn::vfx::ParticleAttributeSource_CpuSlot24: return pCpu + 0x24;
        default:
            return particle.pAttributes->pData + static_cast<s64>(particle.index) * particle.pAttributes->stride +
                   attr.offset;
    }
}

// A Float4's lane k (x, y or z)
f32 Lane(const nn::util::Float4& v, s32 k) { return k == 0 ? v.x : k == 1 ? v.y : v.z; }

// A point through a matrix, its columns added in turn (fused, as the engine's vector code does)
nn::util::Float3 TransformPoint(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& p) {
    const auto lane = [&](s32 k) {
        return std::fma(Lane(m.c[2], k), p.z, std::fma(Lane(m.c[1], k), p.y, std::fma(Lane(m.c[0], k), p.x, Lane(m.c[3], k))));
    };
    return {lane(0), lane(1), lane(2)};
}

// The light's colour by its luminance (f_82bea690's end, for every kind)
void WriteLightColor(VfxLightColor& light, f32 red, f32 green, f32 blue, f32 alpha, f32 radius) {
    constexpr f32 kRed = 0.298912f;
    constexpr f32 kGreen = 0.586611f;
    constexpr f32 kBlue = 0.114478f;
    constexpr f32 kMinRadius = 0.001f;
    const f32 sum = red * kRed + kGreen * green + kBlue * blue;
    const f32 luminance = 0.0f <= sum ? sum : 0.0f;
    if (luminance <= 0.0f) {
        light.color = {};
    } else {
        const f32 inverse = 1.0f / luminance;
        light.color = {red * inverse, green * inverse, blue * inverse};
    }
    light.alpha = alpha;
    light.luminance = luminance;
    light.radius = kMinRadius <= radius ? radius : kMinRadius;
}


constexpr f32 kDegreeToRadian = std::bit_cast<f32>(0x3c8efa36u);   // 0.017453294
constexpr f32 kLightPi = std::bit_cast<f32>(0x40490fdbu);
constexpr f32 kLightHalfPi = std::bit_cast<f32>(0x3fc90fdbu);
constexpr f32 kNearZeroLength = 9.094947e-14f;
constexpr f32 kInfiniteShrink = 3.1298223e-20f;

// A unit vector the engine's way: the squares summed in the order given (fused), a too-short vector zero, an infinite
// one shrunk first (f_82833410 and f_82bea690's inline copies)
void Normalize(f32& a, f32& b, f32& c) {
    f32 length = std::sqrt(std::fma(c, c, std::fma(b, b, a * a)));
    if (length <= kNearZeroLength) {
        a = b = c = 0.0f;
        return;
    }
    if (std::isinf(length)) {
        a *= kInfiniteShrink;
        b *= kInfiniteShrink;
        c *= kInfiniteShrink;
        length = std::sqrt(std::fma(c, c, std::fma(b, b, a * a)));
    }
    const f32 inverse = 1.0f / length;
    a *= inverse;
    b *= inverse;
    c *= inverse;
}

// The rotation z.y.x of three Euler angles (radians), its rows (f_82bea690's inline copies after sincosf)
struct Rotation3 {
    f32 m[3][3];
};
Rotation3 CalcRotation(const nn::util::Float3& angles) {
    f32 sx, cx, sy, cy, sz, cz;
    nn::util::SinCos(&sx, &cx, angles.x);
    nn::util::SinCos(&sy, &cy, angles.y);
    nn::util::SinCos(&sz, &cz, angles.z);
    const f32 czcx = cz * cx;
    const f32 sysx = sy * sx;
    const f32 szcx = sz * cx;
    const f32 sxcz = sx * cz;
    return {{{cy * cz, std::fma(sysx, cz, -szcx), std::fma(sz, sx, sy * czcx)},
             {cy * sz, std::fma(sysx, sz, czcx), std::fma(szcx, sy, -sxcz)},
             {-sy, cy * sx, cy * cx}}};
}

// A matrix of rows (3x3) to Euler angles, as sead's does it (atan2f / asinf from the host's library)
nn::util::Float3 CalcEulerAngles(const f32 (&m)[3][3]) {
    constexpr f32 kEpsilon = 1.1920929e-06f;
    const f32 size = m[2][0] < 0.0f ? -m[2][0] : m[2][0];
    if (1.0f - size < kEpsilon) return {0.0f, (m[2][0] * -kLightHalfPi) / size, std::atan2(-m[0][1], m[0][2] * -m[2][0])};
    nn::util::Float3 angles;
    angles.x = std::atan2(m[2][1], m[2][2]);
    if (m[2][0] > 1.0f) {
        angles.y = -kLightHalfPi;
    } else if (m[2][0] < -1.0f) {
        angles.y = kLightHalfPi;
    } else {
        angles.y = std::asin(-m[2][0]);
    }
    angles.z = std::atan2(m[1][0], m[0][0]);
    return angles;
}

// A spot's angles (radians): each kept in its range and the inner one below the outer one, the other moved when they
// meet (the engine's two setters call each other)
f32 ClampSpotAngle(f32 angle, f32 low, f32 high) {
    const f32 kept = angle > high ? high : angle;
    return angle < low ? low : kept;
}
void SetSpotOuterAngle(VfxSpotLight& light, f32 angle);
void SetSpotInnerAngle(VfxSpotLight& light, f32 angle) {
    light.innerAngle = ClampSpotAngle(angle, 0.005f, std::bit_cast<f32>(0x40486c04u));   // pi - 0.01
    if (light.innerAngle >= light.outerAngle) SetSpotOuterAngle(light, light.innerAngle + 0.005f);
}
void SetSpotOuterAngle(VfxSpotLight& light, f32 angle) {
    light.outerAngle = ClampSpotAngle(angle, 0.01f, std::bit_cast<f32>(0x4048bdefu));   // pi - 0.005
    if (light.innerAngle >= light.outerAngle) SetSpotInnerAngle(light, light.outerAngle + -0.005f);
}

// The sine of a rotation's fluctuation, its turn rounded to the nearest (f_82bec590)
f32 CalcSineWave(f32 age, f32 amplitude, f32 frequency, f32 phase, f32 isPhaseRandom, f32 random) {
    constexpr f32 kC0 = std::bit_cast<f32>(0x32d46a65u);
    constexpr f32 kC1 = std::bit_cast<f32>(0x36391b32u);
    constexpr f32 kC2 = std::bit_cast<f32>(0x39500fbdu);
    constexpr f32 kC3 = std::bit_cast<f32>(0x3c088896u);
    constexpr f32 kC4 = std::bit_cast<f32>(0x3e2aaaabu);
    const f32 turn = std::fma(random, isPhaseRandom, (phase + age) / frequency);
    f32 x = (turn - std::round(turn)) * std::bit_cast<f32>(0x40c90fdbu);
    if (x > kLightHalfPi) {
        x = kLightPi - x;
    } else if (x < -kLightHalfPi) {
        x = -kLightPi - x;
    }
    const f32 x2 = x * x;
    f32 p = std::fma(kC0, x2, -kC1);
    p = std::fma(p, x2, kC2);
    p = std::fma(p, x2, -kC3);
    p = std::fma(p, x2, kC4);
    return -(std::fma(p, x2, -1.0f) * (x * amplitude));
}

// A rotation's fluctuation: 0 a sine, 1 a saw, 2 a square, 3 a triangle (f_805e96b0)
f32 CalcRotationWave(s32 wave, f32 age, f32 amplitude, f32 frequency, f32 phase, f32 isPhaseRandom, f32 random) {
    const auto turnOf = [&](f32 offset) {
        f32 turn = (phase + age) / frequency;
        if (offset != 0.0f) turn += offset;
        turn = std::fma(random, isPhaseRandom, turn);
        return turn - std::floor(turn);
    };
    switch (wave) {
        case 0: return CalcSineWave(age, amplitude, frequency, phase, isPhaseRandom, random);
        case 1: return std::fma(turnOf(0.0f), 2.0f, -1.0f) * amplitude;
        case 2: return amplitude * (turnOf(0.0f) < 0.5f ? 1.0f : -1.0f);
        case 3: {
            const f32 turn = turnOf(0.25f);
            return std::fma(turn > 0.5f ? 1.0f - turn : turn, 4.0f, -1.0f) * amplitude;
        }
        default: return 0.0f;
    }
}

// A spot's direction (f_82bea690, type 3): from the light towards the point one unit down the particle's turned y axis
// through the emitter's matrix (the turned x and z axes join in times zero); straight up is nudged aside
nn::util::Float3 CalcSpotDirection(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& local,
                                   const nn::util::Float3& position, const Rotation3& r) {
    const auto lane = [&](s32 k, f32 from) {
        const f32 c0 = Lane(m.c[0], k);
        const f32 c1 = Lane(m.c[1], k);
        const f32 c2 = Lane(m.c[2], k);
        const f32 axisX = std::fma(r.m[2][0], c2, std::fma(r.m[1][0], c1, std::fma(r.m[0][0], c0, 0.0f)));
        const f32 axisY = std::fma(r.m[2][1], c2, std::fma(r.m[1][1], c1, std::fma(r.m[0][1], c0, 0.0f)));
        const f32 axisZ = std::fma(r.m[2][2], c2, std::fma(r.m[1][2], c1, std::fma(r.m[0][2], c0, 0.0f)));
        const f32 at = std::fma(local.z, c2, std::fma(local.y, c1, std::fma(local.x, c0, Lane(m.c[3], k))));
        return std::fma(axisZ + axisX, 0.0f, at - axisY) - from;
    };
    f32 x = lane(0, position.x);
    f32 y = lane(1, position.y);
    f32 z = lane(2, position.z);
    Normalize(x, y, z);
    if (std::isnan(x) || std::isnan(y) || std::isnan(z)) {   // (the engine logs the light's position and target too)
        x = 0.0f;
        y = 0.0f;
        z = 1.0f;
    }
    if (std::fabs(x) <= 0.01f && std::fabs(y + -1.0f) <= 0.01f && std::fabs(z) <= 0.01f) {
        x = 0.01f;
        y = 0.99f;
        z = -0.01f;
    }
    Normalize(y, x, z);
    return {x, y, z};
}

// A line light's end (f_82bea690, type 1): the particle through the emitter's unit matrix, then along its turned y
// axis by alongY or its turned z axis by alongZ (the turned x axis joins in times zero). The turn's sines and cosines
// are the vector polynomial's
nn::util::Float3 CalcLineEnd(const nn::util::MatrixColumnMajor4x3f& n, const nn::util::Float3& local,
                             const nn::util::Float3& angles, f32 alongY, f32 alongZ) {
    nn::util::Float3 s;
    nn::util::Float3 c;
    nn::util::VectorSinCosEst(&s, &c, angles);
    const f32 czcy = c.z * c.y;
    const f32 szcy = s.z * c.y;
    const f32 sycz = s.y * c.z;
    const f32 sysz = s.y * s.z;
    const f32 axisY[3] = {std::fma(sycz, s.x, -(c.x * s.z)), std::fma(sysz, s.x, c.x * c.z), std::fma(c.y, s.x, 0.0f)};
    const f32 axisZ[3] = {std::fma(sycz, c.x, s.x * s.z), std::fma(sysz, c.x, -(s.x * c.z)), std::fma(c.y, c.x, 0.0f)};
    const auto lane = [&](s32 k) {
        const f32 n0 = Lane(n.c[0], k);
        const f32 n1 = Lane(n.c[1], k);
        const f32 n2 = Lane(n.c[2], k);
        const f32 turnedX = std::fma(-n2, s.y, std::fma(n1, szcy, n0 * czcy));
        const f32 turnedY = std::fma(n2, axisY[2], std::fma(n1, axisY[1], n0 * axisY[0]));
        const f32 turnedZ = std::fma(n2, axisZ[2], std::fma(n1, axisZ[1], n0 * axisZ[0]));
        const f32 start = std::fma(n2, local.z, std::fma(n1, local.y, std::fma(n0, local.x, Lane(n.c[3], k))));
        return std::fma(turnedZ, alongZ, std::fma(turnedY, alongY, std::fma(turnedX, 0.0f, start)));
    };
    return {lane(0), lane(1), lane(2)};
}

/// The resource (vtable g_84b3cd80, 0x2c0 bytes in the engine): the values found once for its renderers
class LightResource final : public nn::vfx::ShaderResourceBase {
public:
    using nn::vfx::RendererResource::Init;
    bool Init(const char* pName, nn::vfx::RendererResourceInitInfo& info) override;   // f_8087fb10
    void Finalize(const nn::vfx::RendererFinalizeInfo& info) override {                // f_8087f9e0
        FinalizeModules(info);
        m_IsReady = 0;
    }
    nn::vfx::AlignedSize GetRendererSize() override;   // f_80c320f0
    nn::vfx::Renderer* CreateRenderer(nn::vfx::RendererCreateInfo& info) override;   // f_80c31f50
    s32 GetDrawPass() const override { return 0; }                // f_82bea550
    bool UsesFrameBuffer() const override { return false; }       // f_82bea530
    bool UsesDepthBuffer() const override { return false; }       // f_82bea540

    const void* GetValue(s32 value) const { return m_pValues[value]; }

private:
    const void* m_pValues[LightValue_Count] = {};
    u8 m_IsReady = 0;   // +0x38 in the engine (f_82bea520)
};

/// The renderer (vtable g_84b3d148, 0x4b8 bytes in the engine). It draws nothing
class LightRenderer final : public nn::vfx::Renderer {
public:
    bool OnStart(nn::vfx::RendererStartInfo& info) override;   // f_80836fd0
    bool OnParticleInit(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleInitInfo& info) override;   // f_82bea580
    void OnParticleCalc(f32 step, nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleCalcInfo& info) override;   // f_82bea690
    void OnParticleKill(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleKillInfo& info) override;   // f_82bec4b0
    bool HasStartEvent() const override { return true; }
    bool HasParticleInitEvent() const override { return true; }
    bool HasParticleCalcEvent() const override { return true; }
    bool HasParticleKillEvent() const override { return true; }

private:
    f32 Float(s32 value) const { return m_pValues[value] ? *static_cast<const f32*>(m_pValues[value]) : 0.0f; }
    s32 Int(s32 value) const { return m_pValues[value] ? *static_cast<const s32*>(m_pValues[value]) : 0; }
    u8 Bool(s32 value) const { return m_pValues[value] ? *static_cast<const u8*>(m_pValues[value]) : 0; }
    const nn::util::Float3& Float3Value(s32 value) const {
        return m_pValues[value] ? *static_cast<const nn::util::Float3*>(m_pValues[value]) : kZeros;
    }
    f32 CalcAlphaFluctuation(f32 time, f32 random) const;
    nn::util::Float3 CalcParticleRotation(const nn::vfx::ParticleAccessor& particle, nn::vfx::Emitter& emitter) const;
    nn::util::Float3 CalcLightScale(const nn::vfx::ParticleAccessor& particle, nn::vfx::Emitter& emitter,
                                    const nn::vfx::EmitterSet& set) const;
    void UpdateScaleAnimation(const nn::vfx::ChannelParticle& at) {
        m_ScaleAnimation = m_HasScale == 1 ? m_ScaleChannel.Evaluate(at) : kOnes;
    }

    const void* m_pValues[LightValue_Count] = {};   // +0x1a0 ... in the engine
    const s32* m_pAlphaFadeInType = nullptr;        // the emitter's FadeIn/AlphaFadeInType
    const s32* m_pScaleFadeInType = nullptr;
    const s32* m_pAlphaFadeOutType = nullptr;
    const s32* m_pScaleFadeOutType = nullptr;
    nn::vfx::Float3ChannelRef m_ColorChannel{};         // +0x270
    nn::vfx::FloatChannelRef m_AlphaChannel{};          // +0x290
    nn::vfx::Float3ChannelRef m_GlobalColorChannel{};   // +0x2a0
    nn::vfx::FloatChannelRef m_GlobalAlphaChannel{};    // +0x2c0
    nn::vfx::Float3ChannelRef m_ScaleChannel{};         // +0x460
    nn::util::Float3 m_Color{};                         // +0x480: this frame's
    f32 m_Alpha = 0.0f;
    nn::util::Float3 m_GlobalColor{};
    f32 m_GlobalAlpha = 0.0f;
    nn::util::Float3 m_ScaleAnimation{1.0f, 1.0f, 1.0f};   // +0x4a0: this frame's ParticleScaleAnimationValue
    u8 m_HasColor = 1;                // +0x4ac
    u8 m_HasAlpha = 1;
    u8 m_HasGlobalColor = 1;
    u8 m_HasGlobalAlpha = 1;
    u8 m_HasScale = 1;                // +0x4b0
    u8 m_IsNearAlphaOn = 1;
    u8 m_IsFarAlphaOn = 1;
    u8 m_IsAlphaFluctuationOn = 1;    // +0x4b3

    friend class LightResource;
};

bool LightResource::Init(const char* pName, nn::vfx::RendererResourceInitInfo& info) {
    if (!InitModules(*reinterpret_cast<const nn::vfx::RendererData*>(pName), info)) return false;
    for (s32 i = 0; i < LightValue_Count; ++i) {
        const LightValueDesc& desc = kLightValues[i];
        const void* pValue = nullptr;
        FindResult result = FindResult::NotFound;
        switch (desc.kind) {
            case ValueKind::Int: result = FindInt(reinterpret_cast<const s32**>(&pValue), desc.pName); break;
            case ValueKind::Bool: result = FindBool(reinterpret_cast<const u8**>(&pValue), desc.pName); break;
            case ValueKind::Float: result = FindFloat(reinterpret_cast<const f32**>(&pValue), desc.pName); break;
            case ValueKind::Float3:
                result = FindFloat3(reinterpret_cast<const nn::util::Float3**>(&pValue), desc.pName);
                break;
        }
        if (result == FindResult::Found) m_pValues[i] = pValue;
        else if (result == FindResult::NotFound) m_pValues[i] = nullptr;
    }
    m_IsReady = 1;
    return true;
}

nn::vfx::AlignedSize LightResource::GetRendererSize() { return {sizeof(LightRenderer), 0x10}; }

nn::vfx::Renderer* LightResource::CreateRenderer(nn::vfx::RendererCreateInfo& info) {
    void* pMemory = nullptr;
    if (info.pAllocator != nullptr) {
        const nn::vfx::AlignedSize size = GetRendererSize();
        pMemory = info.pAllocator->Allocate(size.size, size.alignment);
    } else {
        pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(LightRenderer), 0x10);
    }
    if (pMemory == nullptr) return nullptr;
    std::memset(pMemory, 0, sizeof(LightRenderer));
    LightRenderer* pRenderer = std::construct_at(static_cast<LightRenderer*>(pMemory));
    return pRenderer->Init(*this, info) ? pRenderer : nullptr;
}

// Each value from the resource, else by its name, else the engine's default (whose group then turns off)
bool LightRenderer::OnStart(nn::vfx::RendererStartInfo& info) {
    const auto& resource = static_cast<const LightResource&>(*m_pResource);
    for (s32 i = 0; i < LightValue_Count; ++i) {
        const LightValueDesc& desc = kLightValues[i];
        if (resource.GetValue(i) != nullptr) {
            m_pValues[i] = resource.GetValue(i);
            continue;
        }
        FindResult result = FindResult::NotFound;
        switch (desc.kind) {
            case ValueKind::Int: result = FindInt(reinterpret_cast<const s32**>(&m_pValues[i]), desc.pName); break;
            case ValueKind::Bool: result = FindBool(reinterpret_cast<const u8**>(&m_pValues[i]), desc.pName); break;
            case ValueKind::Float: result = FindFloat(reinterpret_cast<const f32**>(&m_pValues[i]), desc.pName); break;
            case ValueKind::Float3:
                result = FindFloat3(reinterpret_cast<const nn::util::Float3**>(&m_pValues[i]), desc.pName);
                break;
        }
        if (result == FindResult::Found || desc.pDefault == nullptr) continue;
        m_pValues[i] = desc.pDefault;
        if (desc.group == Group_NearAlpha) m_IsNearAlphaOn = 0;
        if (desc.group == Group_FarAlpha) m_IsFarAlphaOn = 0;
        if (desc.group == Group_AlphaFluctuation) m_IsAlphaFluctuationOn = 0;
    }
    nn::vfx::Emitter& emitter = *info.pEmitter;
    emitter.FindInt(&m_pAlphaFadeInType, "FadeIn/AlphaFadeInType");
    emitter.FindInt(&m_pScaleFadeInType, "FadeIn/ScaleFadeInType");
    emitter.FindInt(&m_pAlphaFadeOutType, "FadeOut/AlphaFadeOutType");
    emitter.FindInt(&m_pScaleFadeOutType, "FadeOut/ScaleFadeOutType");
    if (FindFloat3Channel(&m_ColorChannel, "ParticleColor0/ParticleColor") != FindResult::Found) m_HasColor = 0;
    if (FindFloatChannel(&m_AlphaChannel, "ParticleColor0/ParticleAlpha") != FindResult::Found) m_HasAlpha = 0;
    if (FindFloat3Channel(&m_GlobalColorChannel, "GlobalColor0/Color") != FindResult::Found) m_HasGlobalColor = 0;
    if (FindFloatChannel(&m_GlobalAlphaChannel, "GlobalColor0/Alpha") != FindResult::Found) m_HasGlobalAlpha = 0;
    if (FindFloat3Channel(&m_ScaleChannel, "ParticleScaleBasic/ParticleScaleAnimationValue") != FindResult::Found) {
        m_HasScale = 0;
    }
    return true;
}

bool LightRenderer::OnParticleInit(nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleInitInfo& info) {
    Renderer::OnParticleInit(particle, info);   // f_80c973b0
    RmScene* pScene = GetScene();
    if (pScene == nullptr || (pScene->renderFlags & EnvRenderFlag::Lights) == 0 || pScene->pBa0 == nullptr) return false;
    const s32 type = Int(LightValue_LightType);
    void* pPool = pScene->pBa0->pLightPools[GetLightPool(type)];
    VfxLight* pLight = engine::CallVirtual<VfxLight*>("vfx_light_create", kVirtual_Create, pPool);
    if (pLight == nullptr) {
        ReportVfxLightPools(pScene->pBa0);
    } else {
        pLight->unk108 = 3;
        pLight->unkF8 = 0;
        u8 flags = static_cast<u8>(((pLight->flags132 & ~Flag132_Exposure) | Bool(LightValue_IsDisableExposure) << 5) ^
                                   Flag132_Exposure);
        pLight->flags132 = flags;
        if (m_pValues[LightValue_ForSnapshot] != nullptr && Bool(LightValue_ForSnapshot) == 1) {
            pLight->flags132 = flags | Flag132_Snapshot;
        }
    }
    info.userData = reinterpret_cast<u64>(pLight);
    return true;
}

// The alpha's wave (AlphaFluctuation): 0 a cosine, 1 a saw, 2 a square, 3 a triangle
f32 LightRenderer::CalcAlphaFluctuation(f32 time, f32 random) const {
    constexpr f32 kTwoPi = 6.2831855f;
    const s32 wave = Int(LightValue_AlphaFluctuationWaveType);
    const f32 amplitude = Float(LightValue_AlphaFluctuationAmplitude);
    const f32 phase = (Float(LightValue_AlphaFluctuationInitPhase) + time) / Float(LightValue_AlphaFluctuationFrequency) +
                      static_cast<f32>(Bool(LightValue_AlphaFluctuationIsPhaseRandomEnabled)) * random;
    switch (wave) {
        case 0: return 1.0f - (std::cos(phase * kTwoPi) * 0.5f + 0.5f) * amplitude;
        case 1: return std::fabs(amplitude * (std::floor(phase) - phase) + 1.0f);
        case 2: return std::fabs(1.0f - amplitude * (0.5f <= phase - std::floor(phase) ? 0.0f : 1.0f));
        case 3: {
            const f32 shifted = phase + 0.25f;
            const f32 twice = (shifted - std::floor(shifted)) * 2.0f;
            return 1.0f - amplitude * (twice <= 1.0f ? twice : 2.0f - twice);
        }
        default: return 1.0f;
    }
}


// The particle's turn for its light (f_805e96b0), per axis: its first angle (plus pi times its fluctuation), turned the
// other way when IsRotationRandom and a random is at least a half, plus its speed (spread by the mean of two randoms)
// over the attenuated age, plus its first angle's spread by a random
nn::util::Float3 LightRenderer::CalcParticleRotation(const nn::vfx::ParticleAccessor& particle,
                                                     nn::vfx::Emitter& emitter) const {
    constexpr s32 kAxis = LightValue_InitialRotationY - LightValue_InitialRotationX;
    static_assert(LightValue_InitialRotationZ - LightValue_InitialRotationY == kAxis);
    const auto particleFloat = [&](const nn::vfx::ParticleAttributeRef& attr) {
        return *reinterpret_cast<const f32*>(GetParticleValue(particle, attr));
    };
    const f32 age = emitter.GetTime() - particleFloat(emitter.GetSortValueAttribute());
    const f32 random18 = particleFloat(emitter.GetSlot18Attribute());
    const f32 random1c = particleFloat(emitter.GetSlot1cAttribute());
    const f32 random20 = particleFloat(emitter.GetSlot20Attribute());
    const f32 attenuation = Float(LightValue_RotationAttenuation);
    const f32 power = attenuation != 0.0f ? nn::util::Pow(attenuation, age) : 1.0f;
    const f32 elapsed = attenuation != 1.0f ? (1.0f - power) / (1.0f - attenuation) : age;
    const f32 means[3] = {(random1c + random18) * 0.5f, (random20 + random1c) * 0.5f, (random20 + random18) * 0.5f};
    const f32 signRandoms[3] = {random20, random18, random1c};
    const f32 spreadRandoms[3] = {random18, random1c, random20};
    f32 angles[3];
    for (s32 axis = 0; axis < 3; ++axis) {
        const s32 at = axis * kAxis;
        f32 angle = Float(LightValue_InitialRotationX + at);
        if (Bool(LightValue_IsFluctuationXEnabled + at) == 1) {
            const f32 wave = CalcRotationWave(Int(LightValue_FluctuationWaveTypeX + at), age,
                                              Float(LightValue_FluctuationAmplitudeX + at),
                                              Float(LightValue_FluctuationFrequencyX + at),
                                              Float(LightValue_FluctuationInitPhaseX + at),
                                              static_cast<f32>(Bool(LightValue_IsFluctuationPhaseRandomXEnabled + at)), random18);
            angle = std::fma(wave, kLightPi, angle);
        }
        const f32 speed =
            std::fma(means[axis], Float(LightValue_RandomRotationSpeedX + at), Float(LightValue_RotationSpeedX + at));
        const bool isTurned = (Bool(LightValue_IsRotationRandomXEnabled + at) & 1) != 0 && signRandoms[axis] >= 0.5f;
        angle = std::fma(isTurned ? -speed : speed, elapsed, isTurned ? -angle : angle);
        angles[axis] = std::fma(Float(LightValue_RandomInitialRotationX + at), spreadRandoms[axis] + -0.5f, angle);
    }
    return {angles[0], angles[1], angles[2]};
}

// The light's size (f_82bec130): ParticleScaleBaseValue, less a random part (the engine spreads every axis by the
// randomness' x), times the set's, the emitter's and this frame's ParticleScaleAnimationValue, faded with the emitter
nn::util::Float3 LightRenderer::CalcLightScale(const nn::vfx::ParticleAccessor& particle, nn::vfx::Emitter& emitter,
                                               const nn::vfx::EmitterSet& set) const {
    const auto particleFloat = [&](const nn::vfx::ParticleAttributeRef& attr) {
        return *reinterpret_cast<const f32*>(GetParticleValue(particle, attr));
    };
    constexpr f32 kSame = 1.1920929e-07f;
    const nn::util::Float3& randomness = Float3Value(LightValue_ParticleScaleRandomness);
    const f32 random18 = particleFloat(emitter.GetSlot18Attribute());
    const f32 random1c = particleFloat(emitter.GetSlot1cAttribute());
    const f32 random20 = particleFloat(emitter.GetSlot20Attribute());
    f32 spread[3];
    if (std::fabs(randomness.x - randomness.y) < kSame && std::fabs(randomness.x - randomness.z) < kSame) {
        spread[0] = spread[1] = spread[2] = randomness.x * 0.01f * random18;
    } else {
        const f32 percent = randomness.x * 0.01f;
        spread[0] = random18 * percent;
        spread[1] = random1c * percent;
        spread[2] = random20 * percent;
    }
    const auto isOn = [](const s32* pType) { return pType != nullptr && *pType != 0; };   // (the engine reads them unchecked)
    f32 fade = isOn(m_pScaleFadeInType) ? emitter.GetFadeValue() : 1.0f;
    if (isOn(m_pScaleFadeOutType)) fade = emitter.GetFadeScale() * fade;
    const nn::util::Float4& axes = set.GetAxisLengths();
    const nn::util::Float4& particleScale = set.GetParticleScale();
    const f32* pSetScale = set.GetScale();
    const nn::util::Float3& emitterScale = emitter.GetScale();
    const f32 outer[3] = {pSetScale[0] * axes.x * particleScale.x * emitterScale.x,
                          pSetScale[1] * axes.y * particleScale.y * emitterScale.y,
                          pSetScale[2] * axes.z * particleScale.z * emitterScale.z};
    const nn::util::Float3& base = Float3Value(LightValue_ParticleScaleBaseValue);
    return {(1.0f - spread[0]) * fade * base.x * (outer[0] * m_ScaleAnimation.x),
            ((1.0f - spread[1]) * outer[1]) * (fade * m_ScaleAnimation.y * base.y),
            ((1.0f - spread[2]) * outer[2]) * (fade * m_ScaleAnimation.z * base.z)};
}

// The light at the particle (towards the camera by CameraOffset), coloured by the particle, the set and the fades
void LightRenderer::OnParticleCalc(f32, nn::vfx::ParticleAccessor& particle, nn::vfx::ParticleCalcInfo& info) {
    if (info.pEmitter == nullptr || info.pEmitterSet == nullptr || !AreLightsOn()) return;
    nn::vfx::Emitter& emitter = *info.pEmitter;
    nn::vfx::EmitterSet& set = *info.pEmitterSet;
    const f32 random = *reinterpret_cast<const f32*>(GetParticleValue(particle, emitter.GetSlot18Attribute()));
    auto* pLight = reinterpret_cast<VfxLight*>(info.userData);
    if (pLight == nullptr) return;
    const u8 lightFlags = pLight->flags132;
    if ((set.GetHandle() & 1) == 0) {
        pLight->intensity130 = 0;
        pLight->flags132 = lightFlags & ~Flag132_Shown;
        return;
    }
    pLight->flags132 = lightFlags | Flag132_Shown;
    pLight->intensity130 = 0xff;

    const auto& local =
        *reinterpret_cast<const nn::util::Float3*>(GetParticleValue(particle, emitter.GetPositionAttribute()));
    const nn::util::MatrixColumnMajor4x3f matrix = emitter.CalcParticleEmitterMatrix(particle);   // f_805eabe0
    nn::util::Float3 position = TransformPoint(matrix, local);
    const f32* pCamera = s_pVfxGsys->cameraEye;
    nn::util::Float3 toCamera{pCamera[0] - position.x, pCamera[1] - position.y, pCamera[2] - position.z};
    f32 length = std::sqrt(toCamera.x * toCamera.x + toCamera.y * toCamera.y + toCamera.z * toCamera.z);
    if (length <= 9.094947e-14f) {
        toCamera = {};
    } else {
        if (std::isinf(length)) {
            constexpr f32 kShrink = 3.1298223e-20f;
            toCamera = {toCamera.x * kShrink, toCamera.y * kShrink, toCamera.z * kShrink};
            length = std::sqrt(toCamera.x * toCamera.x + toCamera.y * toCamera.y + toCamera.z * toCamera.z);
        }
        const f32 inverse = 1.0f / length;
        toCamera = {toCamera.x * inverse, toCamera.y * inverse, toCamera.z * inverse};
    }
    const f32 cameraOffset = Float(LightValue_CameraOffset);

    // (the channels are curves per particle too: Navi's colour is one over its age)
    const nn::vfx::ChannelParticle at{&emitter, particle.index};
    m_Color = m_HasColor ? m_ColorChannel.Evaluate(at) : kOnes;
    m_Alpha = m_HasAlpha ? m_AlphaChannel.Evaluate(at) : 1.0f;
    m_GlobalColor = m_HasGlobalColor ? m_GlobalColorChannel.Evaluate(at) : kOnes;
    m_GlobalAlpha = m_HasGlobalAlpha ? m_GlobalAlphaChannel.Evaluate(at) : 1.0f;
    const f32 colorScale = Float(LightValue_ColorScaleValue);
    m_Color = {colorScale * m_GlobalColor.x * m_Color.x, colorScale * m_GlobalColor.y * m_Color.y,
               colorScale * m_GlobalColor.z * m_Color.z};
    const nn::util::Float4 setColor = set.GetColor();
    const auto isOn = [](const s32* pType) { return pType != nullptr && *pType != 0; };
    f32 fade = isOn(m_pAlphaFadeInType) ? emitter.GetFadeValue() : 1.0f;
    if (isOn(m_pAlphaFadeOutType)) fade = emitter.GetFadeScale() * fade;
    const auto* pSetData = static_cast<const VfxSetUserData*>(set.GetUserData());
    const f32 setAlpha = pSetData != nullptr && (pSetData->flags & VfxSetUserData::Flag_LightAlpha) != 0
                             ? pSetData->lightAlpha
                             : setColor.w;
    const f32 fluctuation = m_IsAlphaFluctuationOn ? CalcAlphaFluctuation(emitter.GetTime(), random) : 1.0f;

    position = {position.x + toCamera.x * cameraOffset, position.y + toCamera.y * cameraOffset,
                position.z + toCamera.z * cameraOffset};
    f32 alpha = m_Alpha * fluctuation * m_GlobalAlpha;
    f32 intensity = setAlpha * fade * alpha;
    const auto distanceToCamera = [&] {
        const f32 x = position.x - pCamera[0];
        const f32 y = position.y - pCamera[1];
        const f32 z = position.z - pCamera[2];
        return std::sqrt(x * x + y * y + z * z);
    };
    if (m_IsNearAlphaOn == 1) {
        const f32 near0 = Float(LightValue_NearAlpha0Distance);
        intensity = Clamp01((distanceToCamera() - near0) / (Float(LightValue_NearAlpha1Distance) - near0)) * intensity;
    }
    if (m_IsFarAlphaOn == 1) {
        const f32 far0 = Float(LightValue_FarAlpha0Distance);
        intensity = Clamp01((far0 - distanceToCamera()) / (far0 - Float(LightValue_FarAlpha1Distance))) * intensity;
    }
    f32 red = m_Color.x * setColor.x * intensity;
    f32 green = intensity * setColor.y * m_Color.y;
    f32 blue = intensity * setColor.z * m_Color.z;
    if (std::isnan(red) || std::isnan(green) || std::isnan(blue) || std::isnan(alpha)) {
        alpha = 1.0f;
        red = green = blue = 0.0f;
    }
    const f32 radius = Float(LightValue_LightSourceRadius);
    pLight->flags133 = static_cast<u8>(Bool(LightValue_IsValidVolumeFog) | (pLight->flags133 & 0xfe));

    const s32 type = Int(LightValue_LightType);
    if (type == LightType_Navi) {
        auto* pNavi = CastLight<VfxNaviLight>(pLight, &engine::pVfxNaviLightType);
        if (pNavi == nullptr) {
            pLight->flags132 = lightFlags & ~Flag132_Shown;
            return;
        }
        if (!IsNan3(position)) pNavi->position = position;
        if (const RmScene* pScene = GetScene()) {   // the scene's exposure picks Navi's intensity
            const f32 low = Float(LightValue_NaviEVLow);
            const f32 blend = Clamp01((pScene->ev - low) / (Float(LightValue_NaviEVHigh) - low));
            const f32 intensityLow = Float(LightValue_NaviIntensityLow);
            const f32 scale = intensityLow + blend * (Float(LightValue_NaviIntensityHigh) - intensityLow);
            red *= scale;
            green *= scale;
            blue *= scale;
            alpha *= scale;
        }
        WriteLightColor(*pNavi, red, green, blue, alpha, radius);
        pNavi->attenuationStart = Float(LightValue_AttenuationStartDistance);
        return;
    }
    if (type == LightType_Spot) {
        auto* pSpot = CastLight<VfxSpotLight>(pLight, &engine::pVfxSpotLightType);
        if (pSpot == nullptr) {
            pLight->flags132 = lightFlags & ~Flag132_Shown;
            return;
        }
        if (!IsNan3(position)) pSpot->position = position;
        WriteLightColor(*pSpot, red, green, blue, alpha, radius);
        const f32 inner = Float(LightValue_SpotlightInnerAngleDegree) * kDegreeToRadian;
        const f32 outer = Float(LightValue_SpotlightOuterAngleDegree) * kDegreeToRadian;
        SetSpotInnerAngle(*pSpot, inner);
        SetSpotOuterAngle(*pSpot, outer);
        pSpot->unk16c = 0;
        pSpot->direction = CalcSpotDirection(matrix, local, position, CalcRotation(CalcParticleRotation(particle, emitter)));
        return;
    }
    if (type == LightType_Line) {
        const nn::util::Float3 angles = CalcParticleRotation(particle, emitter);
        const nn::util::MatrixColumnMajor4x3f unit = emitter.CalcParticleEmitterRotation(particle);   // f_805ec920
        UpdateScaleAnimation(at);
        const nn::util::Float3 scale = CalcLightScale(particle, emitter, set);
        const bool isAlongY = Bool(LightValue_IsBindingLightToAxisYEnabled) != 0;
        auto* pLine = CastLight<VfxLineLight>(pLight, &engine::pVfxLineLightType);
        if (pLine == nullptr) return;   // (the engine leaves it shown)
        if (!IsNan3(position)) {
            const nn::util::Float3 end = CalcLineEnd(unit, local, angles, isAlongY ? scale.y : 0.0f, isAlongY ? 0.0f : scale.z);
            if (!IsNan3(end)) {
                pLine->start = position;
                pLine->end = end;
            }
        }
        WriteLightColor(*pLine, red, green, blue, alpha, radius);
        return;
    }
    if (type == LightType_Volume) {   // no colour: the scene draws the box by its own values
        auto* pVolume = CastLight<VfxLightVolume>(pLight, &engine::pVfxLightVolumeType);
        if (pVolume == nullptr) {
            pLight->flags132 = lightFlags & ~Flag132_Shown;
            return;
        }
        if (!IsNan3(position)) {
            pVolume->position = position;
            pVolume->flags |= 1;
        }
        // the particle's turn, then the emitter's matrix (as rows), its axes made unit length, back to angles
        const Rotation3 turn = CalcRotation(CalcParticleRotation(particle, emitter));
        f32 rows[3][3];
        for (s32 i = 0; i < 3; ++i) {
            for (s32 j = 0; j < 3; ++j) {
                const nn::util::Float4& column = matrix.c[j];
                rows[i][j] = std::fma(column.z, turn.m[i][2], std::fma(column.y, turn.m[i][1], column.x * turn.m[i][0]));
            }
        }
        for (s32 j = 0; j < 3; ++j) Normalize(rows[0][j], rows[1][j], rows[2][j]);   // f_82833410
        pVolume->rotation = CalcEulerAngles(rows);
        pVolume->flags |= 1;
        UpdateScaleAnimation(at);
        pVolume->scale = CalcLightScale(particle, emitter, set);
        pVolume->flags |= 1;
        if (m_pValues[LightValue_AmplifierStartChangeDist] != nullptr) {
            pVolume->amplifierStart = Float3Value(LightValue_AmplifierStartChangeDist);
        }
        if (m_pValues[LightValue_AmplifierEndChangeDist] != nullptr) {
            pVolume->amplifierEnd = Float3Value(LightValue_AmplifierEndChangeDist);
        }
        if (m_pValues[LightValue_AmplifierInitAmplifyCoef] != nullptr) {
            pVolume->amplifierCoef = Float(LightValue_AmplifierInitAmplifyCoef);
        }
        return;
    }
    auto* pPoint = CastLight<VfxPointLight>(pLight, &engine::pVfxPointLightType);
    if (pPoint == nullptr) {
        pLight->flags132 = lightFlags & ~Flag132_Shown;
        return;
    }
    if (!IsNan3(position)) {
        if (pPoint->position.x != position.x || pPoint->position.y != position.y || pPoint->position.z != position.z) {
            pPoint->flags |= 1;
        }
        pPoint->position = position;
    }
    WriteLightColor(*pPoint, red, green, blue, alpha, radius);
}

// The light back to its pool
void LightRenderer::OnParticleKill(nn::vfx::ParticleAccessor&, nn::vfx::ParticleKillInfo& info) {
    auto* pLight = reinterpret_cast<VfxLight*>(info.userData);
    if (AreLightsOn() && pLight != nullptr) {
        void** ppPools = GetScene()->pBa0->pLightPools;
        const u32 pool = engine::CallVirtual<u32>("vfx_light_pool", kVirtual_Pool, pLight);
        engine::CallVirtual<void>("vfx_light_release", kVirtual_Release, ppPools[pool > 4 ? 0 : pool], pLight);
    }
    info.userData = 0;
}

}  // namespace

nn::vfx::RendererResource* CreateVfxLightResource(nn::vfx::InitContext* pContext) {
    if (pContext == nullptr || pContext->GetHostHeap() == nullptr) return nullptr;
    void* pMemory = pContext->GetHostHeap()->Allocate(sizeof(LightResource), alignof(LightResource));
    return pMemory != nullptr ? std::construct_at(static_cast<LightResource*>(pMemory)) : nullptr;
}

}  // namespace gsys
