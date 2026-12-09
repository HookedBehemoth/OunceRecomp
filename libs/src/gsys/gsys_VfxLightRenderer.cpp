// gsys' light renderer: a light of the scene for each particle (Navi's glow, the effects' point lights)
#include "gsys/gsys_VfxLightRenderer.h"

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

// The scene's light kinds (LightType) and the pool each comes from (f_82bea580)
constexpr s32 LightType_Spot = 1;
constexpr s32 LightType_Directional = 3;   // (?) the type 3 lights' direction comes from the particle's rotation
constexpr s32 LightType_Navi = 6;
constexpr s32 LightType_Ring = 7;

s32 GetLightPool(s32 type) {
    switch (type) {
        case LightType_Spot: return 2;
        case LightType_Directional: return 1;
        case LightType_Navi: return 3;
        case LightType_Ring: return 4;
        default: return 0;
    }
}

// The kinds whose calc is not in libs yet (their direction and shape come from the particle's rotation,
// f_805e96b0): they make no light
bool IsLightTypePorted(s32 type) {
    return type != LightType_Spot && type != LightType_Directional && type != LightType_Ring;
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
static_assert(NN_OFFSETOF(VfxPointLight, position) == 0x150);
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

nn::util::Float3 TransformPoint(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& p) {
    return {m.c[3].x + m.c[0].x * p.x + m.c[1].x * p.y + m.c[2].x * p.z,
            m.c[3].y + m.c[0].y * p.x + m.c[1].y * p.y + m.c[2].y * p.z,
            m.c[3].z + m.c[0].z * p.x + m.c[1].z * p.y + m.c[2].z * p.z};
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
    f32 CalcAlphaFluctuation(f32 time, f32 random) const;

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
    VfxLight* pLight = nullptr;
    if (IsLightTypePorted(type)) {
        void* pPool = pScene->pBa0->pLightPools[GetLightPool(type)];
        pLight = engine::CallVirtual<VfxLight*>("vfx_light_create", kVirtual_Create, pPool);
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
    nn::util::Float3 position = TransformPoint(emitter.CalcParticleEmitterMatrix(particle), local);   // f_805eabe0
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
