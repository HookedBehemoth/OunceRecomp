#include "nn/vfx/vfx_StatefulModules.h"

#include <string>

#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Trigonometric.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

nn::util::Float3 TransformVec3(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& v) {
    return {
        m.c[0].x * v.x + m.c[1].x * v.y + m.c[2].x * v.z,
        m.c[0].y * v.x + m.c[1].y * v.y + m.c[2].y * v.z,
        m.c[0].z * v.x + m.c[1].z * v.y + m.c[2].z * v.z,
    };
}

// A value the resource finds once: "<its name>/<name>" among its owner's
template <typename T, typename Fn>
void CacheOptional(ModuleResource& resource, const T** ppOut, const char* pName, Fn fn) {
    (resource.*fn)(ppOut, pName);
}

}  // namespace

// --- RandomEmissionPositionResource ---

bool RandomEmissionPositionResource::OnInit(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(*this, &pRandomPositionRadius, "RandomEmissionPositionRadius", &ModuleResource::FindFloat);
    return true;
}

// --- FadeInResource / FadeInModule ---

bool FadeInResource::OnInit(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(*this, &pAlphaFadeInType, "AlphaFadeInType", &ModuleResource::FindInt);
    CacheOptional(*this, &pScaleFadeInType, "ScaleFadeInType", &ModuleResource::FindInt);
    CacheOptional(*this, &pFadeInTime, "FadeInTime", &ModuleResource::FindInt);
    return true;
}

// f_8127c650: the two types, and whether the emitter fades in
bool FadeInModule::OnInit(ModuleInitInfo& info) {
    const auto& res = static_cast<const FadeInResource&>(*GetResource());
    const s32* pAlphaType = res.pAlphaFadeInType;
    if (pAlphaType == nullptr) FindInt(&pAlphaType, "AlphaFadeInType");
    m_AlphaFadeInType = *pAlphaType;
    const s32* pScaleType = res.pScaleFadeInType;
    if (pScaleType == nullptr) FindInt(&pScaleType, "ScaleFadeInType");
    m_ScaleFadeInType = *pScaleType;
    *info.pIsFadingIn = (m_AlphaFadeInType | m_ScaleFadeInType) != 0;
    return true;
}

// f_8127c740: the fade-in time (an Int channel)
bool FadeInModule::OnStart(ModuleStartInfo&) {
    const auto& res = static_cast<const FadeInResource&>(*GetResource());
    const s32* pTime = res.pFadeInTime;
    if (pTime == nullptr) FindInt(&pTime, "FadeInTime");
    m_FadeInTime = static_cast<f32>(*pTime);
    return true;
}

// f_8127c7c0
void FadeInModule::OnCalc(f32, ModuleCalcInfo& info) {
    if (!info.pEmitter->IsFadingIn()) return;
    const f32 time = info.pEmitter->GetTime();
    *info.pFadeValue = (time < m_FadeInTime && m_FadeInTime > 0.0f) ? time / m_FadeInTime : 1.0f;
}

// --- Vfx2PhysicsResource (f_812812b0) ---

bool Vfx2PhysicsResource::OnInit(const char*, ModuleResourceInitInfo&) {
    CacheOptional(*this, &pIsWorldCoordinates, "IsApplyingInWorldCoordinatesEnabled", &ModuleResource::FindBool);
    CacheOptional(*this, &pGravity, "Gravity", &ModuleResource::FindFloat);
    CacheOptional(*this, &pAirResistance, "AirResistance", &ModuleResource::FindFloat);
    CacheOptional(*this, &pGravityDirection, "GravityDirection", &ModuleResource::FindFloat3);
    return true;
}

// --- VelocityDeltaResource / VelocityDeltaModule ---

// f_8128bdb0: "<owner>/<this resource's name>/ParticleVelocityDelta"
bool VelocityDeltaResource::OnInit(const char*, ModuleResourceInitInfo& info) {
    if (info.pOwner != nullptr) {
        std::string path(GetName());
        path.append("/ParticleVelocityDelta");
        velocityDeltaId = info.pOwner->CalcChannelId(path);
    }
    return true;
}

// f_8128c020
bool VelocityDeltaModule::OnStart(ModuleStartInfo&) {
    const auto& res = static_cast<const VelocityDeltaResource&>(*GetResource());
    GetEmitter()->FindParticleFloat3(&m_VelocityDeltaAttr, res.velocityDeltaId);
    return true;
}

// f_8128c070: after the modules' and the renderers' per-particle calc. A young particle's zero is overwritten.
void VelocityDeltaModule::OnParticleCalc(f32, ParticleAccessor& particle, ParticleCalcInfo& info) {
    const f32 age = info.pEmitter->GetTime() - particle.pLifeSlot->birthTime;
    if (age < 1.0f) particle.SetFloat3(m_VelocityDeltaAttr, {0.0f, 0.0f, 0.0f});
    const nn::util::Float3 vel = particle.pCpuSlot->velocity;
    const nn::util::Float3& prev = info.velocity;
    particle.SetFloat3(m_VelocityDeltaAttr, {vel.x - prev.x, vel.y - prev.y, vel.z - prev.z});
}

// --- GpuNoiseResource / GpuNoiseModule ---

namespace {

constexpr const char* WaveCycleRateNames[4] = {"WaveCycleRate0", "WaveCycleRate1", "WaveCycleRate2", "WaveCycleRate3"};
constexpr const char* WaveAddParamNames[4] = {"WaveAddParam0", "WaveAddParam1", "WaveAddParam2", "WaveAddParam3"};

// Each axis' phase, in fundamental periods (g_83e40320)
constexpr f32 AxisPhases[3] = {0.0f, 0.31415f, 0.92653f};

f32 Sin(f32 radian) { return nn::util::VectorSinEst(radian); }

// The change of one fixed wave between two of its phases' pairs (f_81286ed0)
f32 CalcWaveStep(f32 from, f32 to, f32 startFrom, f32 startTo, f32 rate, f32 weight) {
    return weight * (((Sin(to * rate) - Sin(from * rate)) + Sin(startFrom * rate)) - Sin(startTo * rate));
}

// The change of the four fixed waves between two phases (f_81287130)
f32 CalcFixedWavesStep(f32 from, f32 to) {
    const auto step = [&](f32 rate) { return Sin(to * rate) - Sin(from * rate); };
    const f32 third = step(4.347826f);
    // (the doubled third wave is added as one value)
    return ((step(1.6666666f) * 4.0f + step(2.3809524f) * 3.0f) + (third + third)) + step(6.6666665f) * 1.5f;
}

}  // namespace

bool GpuNoiseResource::OnInit(const char*, ModuleResourceInitInfo&) {
    CacheOptional(*this, &pFundamentalPeriod, "FundamentalPeriod", &ModuleResource::FindInt);
    CacheOptional(*this, &pIsAirResistanceEnabled, "IsAirResistanceEnabled", &ModuleResource::FindBool);
    CacheOptional(*this, &pIsRandomUnifiedPhaseEnabled, "IsRandomUnifiedPhaseEnabled", &ModuleResource::FindBool);
    CacheOptional(*this, &pIsRandomDetailedOptionEnabled, "IsRandomDetailedOptionEnabled", &ModuleResource::FindBool);
    for (s32 i = 0; i < 4; ++i) CacheOptional(*this, &pWaveCycleRates[i], WaveCycleRateNames[i], &ModuleResource::FindFloat);
    for (s32 i = 0; i < 4; ++i) CacheOptional(*this, &pWaveAddParams[i], WaveAddParamNames[i], &ModuleResource::FindFloat);
    CacheOptional(*this, &pSpeed, "Speed", &ModuleResource::FindFloat);
    CacheOptional(*this, &pDistribution, "Distribution", &ModuleResource::FindFloat);
    CacheOptional(*this, &pNoiseStrength, "NoiseStrength", &ModuleResource::FindFloat3);
    return true;
}

bool GpuNoiseModule::OnStart(ModuleStartInfo& info) {
    const auto& resource = static_cast<const GpuNoiseResource&>(*GetResource());
    if (resource.pNoiseStrength != nullptr) m_pNoiseStrength = resource.pNoiseStrength;
    else FindFloat3(&m_pNoiseStrength, "NoiseStrength");
    const s32* pPeriod = resource.pFundamentalPeriod;
    if (pPeriod == nullptr) FindInt(&pPeriod, "FundamentalPeriod");
    m_FundamentalPeriod = *pPeriod;
    const u8* pFlag = resource.pIsAirResistanceEnabled;
    if (pFlag == nullptr) FindBool(&pFlag, "IsAirResistanceEnabled");
    m_IsAirResistanceEnabled = *pFlag;
    pFlag = resource.pIsRandomUnifiedPhaseEnabled;
    if (pFlag == nullptr) FindBool(&pFlag, "IsRandomUnifiedPhaseEnabled");
    m_IsRandomUnifiedPhaseEnabled = *pFlag;
    pFlag = resource.pIsRandomDetailedOptionEnabled;
    if (pFlag == nullptr) FindBool(&pFlag, "IsRandomDetailedOptionEnabled");
    m_IsRandomDetailedOptionEnabled = *pFlag;
    for (s32 i = 0; i < 4; ++i) {
        if (resource.pWaveCycleRates[i] != nullptr) m_pWaveCycleRates[i] = resource.pWaveCycleRates[i];
        else FindFloat(&m_pWaveCycleRates[i], WaveCycleRateNames[i]);
    }
    for (s32 i = 0; i < 4; ++i) {
        if (resource.pWaveAddParams[i] != nullptr) m_pWaveAddParams[i] = resource.pWaveAddParams[i];
        else FindFloat(&m_pWaveAddParams[i], WaveAddParamNames[i]);
    }
    if (resource.pSpeed != nullptr) m_pSpeed = resource.pSpeed;
    else FindFloat(&m_pSpeed, "Speed");
    if (resource.pDistribution != nullptr) m_pDistribution = resource.pDistribution;
    else FindFloat(&m_pDistribution, "Distribution");
    Emitter& emitter = *info.pEmitter;
    m_pAirResistance = emitter.GetOwner()->pAirResistance;
    if (m_pAirResistance == nullptr) emitter.FindFloat(&m_pAirResistance, "Vfx2Physics/AirResistance");
    return FindFloat3Channel(&m_NoiseStrength, "NoiseStrength") == FindResult::Found;
}

f32 GpuNoiseModule::CalcWaveSum(f32 phase, f32 frequency) const {
    const f32 angle = phase * frequency;
    f32 s[4];
    for (s32 i = 0; i < 4; ++i) s[i] = Sin(angle / *m_pWaveCycleRates[i]);
    // (fused from the first)
    const f32 sum = nn::util::math::fma(s[3], *m_pWaveAddParams[3],
                             nn::util::math::fma(s[2], *m_pWaveAddParams[2], nn::util::math::fma(s[1], *m_pWaveAddParams[1], *m_pWaveAddParams[0] * s[0])));
    return sum;
}

void GpuNoiseModule::OnParticlePreCalc(f32 step, ParticleAccessor& particle, ParticlePreCalcInfo& info) {
    const ParticleCpuSlot& slot = *particle.pCpuSlot;
    const nn::util::Float3 strength = m_NoiseStrength.Evaluate({info.pEmitter, particle.index});
    const f32 time = info.pEmitter->GetTime();
    const f32 speed = *m_pSpeed;
    const f32 distribution = *m_pDistribution;
    // the particle's age; with air resistance, the distance a unit speed goes in it
    f32 age = time - particle.pLifeSlot->birthTime;
    if (m_IsAirResistanceEnabled == 1) {
        const f32 air = *m_pAirResistance;
        const f32 damping = nn::util::math::fma(1.0f - air, 1.0f - step, air);
        if (damping != 1.0f) age = (1.0f - nn::util::math::pow(damping, age)) / (1.0f - damping);
    }
    const f32 period = static_cast<f32>(m_FundamentalPeriod);
    const f32 random[3] = {slot.random0, slot.random1, slot.random2};
    f32 delta[3];
    if (m_IsRandomUnifiedPhaseEnabled == 1) {
        // the phases: the axis' own, the speed's share of the time, and a random spread around them
        const f32 speedPeriods = speed / 100.0f * period;
        const f32 spread = distribution / 100.0f * period;
        const f32 speedStep = step * speedPeriods;
        const f32 shift = speedPeriods * time - spread;
        const f32 frequency = 6.2831855f / period;
        for (s32 axis = 0; axis < 3; ++axis) {
            const f32 start = nn::util::math::fma(spread + spread, random[axis], AxisPhases[axis] * period + shift);
            const f32 phase = age + start;
            if (m_IsRandomDetailedOptionEnabled == 1) {
                delta[axis] = (CalcWaveSum(speedStep + (step + phase), frequency) - CalcWaveSum(phase, frequency)) -
                              (CalcWaveSum(speedStep + start, frequency) - CalcWaveSum(start, frequency));
            } else {
                const f32 from = frequency * phase;
                const f32 to = speedStep * frequency + nn::util::math::fma(step, frequency, from);
                const f32 startFrom = frequency * start;
                const f32 startTo = speedStep * frequency + startFrom;
                // the engine passes the second wave's rate to the last three
                delta[axis] = CalcWaveStep(from, to, startFrom, startTo, 1.6666666f, 4.0f) +
                              CalcWaveStep(from, to, startFrom, startTo, 2.3809524f, 3.0f) +
                              CalcWaveStep(from, to, startFrom, startTo, 2.3809524f, 2.0f) +
                              CalcWaveStep(from, to, startFrom, startTo, 2.3809524f, 1.5f);
            }
        }
    } else {
        const f32 frequency = 6.2831855f / period;
        for (s32 axis = 0; axis < 3; ++axis) {
            const f32 phase = random[axis] * period + age;
            if (m_IsRandomDetailedOptionEnabled == 1) {
                delta[axis] = CalcWaveSum(step + phase, frequency) - CalcWaveSum(phase, frequency);
            } else {
                const f32 from = frequency * phase;
                delta[axis] = CalcFixedWavesStep(from, nn::util::math::fma(step, frequency, from));
            }
        }
    }
    const nn::util::Float3 position{nn::util::math::fma(delta[0], strength.x, slot.position.x),
                                    nn::util::math::fma(delta[1], strength.y, slot.position.y),
                                    nn::util::math::fma(delta[2], strength.z, slot.position.z)};
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), position);
}

}  // namespace nn::vfx
