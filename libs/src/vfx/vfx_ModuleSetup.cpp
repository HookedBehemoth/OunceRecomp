// The modules' setup: where their values are, and what they read once.
#include <cstdlib>
#include <limits>

#include "engine/engine_System.h"
#include "nn/util/util_Math.h"
#include "nn/vfx/vfx_Channel.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_ModuleResource.h"
#include "ounce/ounce_Diagnostics.h"

namespace nn::vfx {
namespace {

constexpr f32 OneParticle = 1.0f;

// A float to an int as the engine's conversions: NaN gives 0, the ends saturate
s32 SaturateToInt(f32 value) {
    if (nn::util::math::isnan(value)) return 0;
    if (value >= 2147483648.0f) return std::numeric_limits<s32>::max();
    if (value <= -2147483648.0f) return std::numeric_limits<s32>::min();
    return static_cast<s32>(value);
}
s32 CeilToInt(f32 value) { return SaturateToInt(nn::util::math::ceil(value)); }
s32 TruncateToInt(f32 value) { return SaturateToInt(value); }

}  // namespace

bool EmissionTimeBasedModule::OnInit(ModuleInitInfo& info) {
    const auto& resource = static_cast<const EmissionTimeBasedResource&>(*GetResource());
    const u8* pIsOneTime = resource.pIsOneTime;
    if (pIsOneTime == nullptr) FindBool(&pIsOneTime, "IsOneTimeEnabled");
    m_IsOneTime = *pIsOneTime;
    const s32* pDuration = resource.pDuration;
    if (pDuration == nullptr) FindInt(&pDuration, "EmissionDuration");
    m_EmissionDuration = *pDuration;
    FindFloatChannel(&m_EmissionRateRange, resource.rateId);
    const s32* pInterval = resource.pInterval;
    if (pInterval == nullptr) FindInt(&pInterval, "EmissionInterval");
    m_EmissionInterval = static_cast<f32>(*pInterval);
    const u8* pIsInfiniteLifespan = info.pEmitter->GetOwner()->pIsInfiniteLifespan;
    if (pIsInfiniteLifespan == nullptr) {
        info.pEmitter->FindBool(&pIsInfiniteLifespan, "ParticleLifetime/IsInfiniteLifespanEnabled");
    }
    m_IsInfiniteLifespan = *pIsInfiniteLifespan;
    return true;
}

bool EmissionTimeBasedModule::OnStart(ModuleStartInfo& info) {
    const auto& resource = static_cast<const EmissionTimeBasedResource&>(*GetResource());
    const s32* pStartFrame = resource.pStartFrame;
    if (pStartFrame == nullptr) FindInt(&pStartFrame, "StartFrame");
    m_StartTime = static_cast<f32>(*pStartFrame);
    m_EndTime = static_cast<f32>(m_EmissionDuration + *pStartFrame);
    if (resource.pRate != nullptr) m_pEmissionRate = resource.pRate;
    else FindFloat(&m_pEmissionRate, "EmissionRate");
    const f32* pRateRandom = resource.pRateRandom;
    if (pRateRandom == nullptr) FindFloat(&pRateRandom, "EmissionRateRandom");
    m_EmissionRateRandom = *pRateRandom;
    if (info.isEmissionReplaced) {
        m_EmissionRateRandom = 0.0f;
        m_pEmissionRate = &OneParticle;
    }
    const s32* pRandomInterval = resource.pRandomInterval;
    if (pRandomInterval == nullptr) FindInt(&pRandomInterval, "RandomEmissionInterval");
    m_RandomEmissionInterval = static_cast<f32>(*pRandomInterval);
    m_Accumulator = 0.0f;
    m_CurrentInterval = m_EmissionInterval;
    m_Phase = m_EmissionInterval;
    return true;
}

bool EmissionDistanceBasedModule::OnInit(ModuleInitInfo& info) {
    const auto& resource = static_cast<const EmissionDistanceBasedResource&>(*GetResource());
    const s32* pMaxParticleCount = resource.pMaxParticleCount;
    if (pMaxParticleCount == nullptr) FindInt(&pMaxParticleCount, "MaxEmissionParticleCount");
    m_MaxParticleCount = *pMaxParticleCount;
    return true;
}

bool EmissionDistanceBasedModule::OnStart(ModuleStartInfo& info) {
    const auto& resource = static_cast<const EmissionDistanceBasedResource&>(*GetResource());
    const u8* pIsOneTime = resource.pIsOneTime;
    if (pIsOneTime == nullptr) FindBool(&pIsOneTime, "IsOneTimeEnabled");
    m_IsOneTime = *pIsOneTime;
    const s32* pDuration = resource.pDuration;
    if (pDuration == nullptr) FindInt(&pDuration, "EmissionDuration");
    const s32* pStartFrame = resource.pStartFrame;
    if (pStartFrame == nullptr) FindInt(&pStartFrame, "StartFrame");
    m_StartTime = static_cast<f32>(*pStartFrame);
    m_EndTime = static_cast<f32>(*pDuration + *pStartFrame);
    if (resource.pInterval != nullptr) m_pDistancePerParticle = resource.pInterval;
    else FindFloat(&m_pDistancePerParticle, "EmissionInterval");
    if (resource.pMaxDelta != nullptr) m_pMaxDistance = resource.pMaxDelta;
    else FindFloat(&m_pMaxDistance, "MaxDeltaDistance");
    if (resource.pMinDelta != nullptr) m_pMinDistance = resource.pMinDelta;
    else FindFloat(&m_pMinDistance, "MinDeltaDistance");
    if (resource.pCutOff != nullptr) m_pIgnoredDistance = resource.pCutOff;
    else FindFloat(&m_pIgnoredDistance, "CutOffThreshold");
    return true;
}

bool LifetimeModule::OnStart(ModuleStartInfo& info) {
    const auto& resource = static_cast<const LifetimeResource&>(*GetResource());
    FindParticleInt(&m_LifespanAttribute, resource.lifespanId);
    FindIntChannel(&m_Lifespan, resource.lifespanId);
    if (resource.pRandom != nullptr) m_pRandomPercent = resource.pRandom;
    else FindFloat(&m_pRandomPercent, "LifespanRandom");
    const u8* pIsInfinite = resource.pIsInfinite;
    if (pIsInfinite == nullptr) FindBool(&pIsInfinite, "IsInfiniteLifespanEnabled");
    m_IsInfinite = *pIsInfinite;
    return true;
}

bool StartingVelocityModule::OnStart(ModuleStartInfo& info) {
    const auto& resource = static_cast<const StartingVelocityResource&>(*GetResource());
    if (resource.pOutwardSpeed != nullptr) m_pOutwardSpeed = resource.pOutwardSpeed;
    else FindFloat(&m_pOutwardSpeed, "AllDirectionInitialVelocity");
    if (resource.pHorizontalSpeed != nullptr) m_pHorizontalSpeed = resource.pHorizontalSpeed;
    else FindFloat(&m_pHorizontalSpeed, "YAxisInitialDiffusionVelocity");
    if (resource.pSpread != nullptr) m_pSpread = resource.pSpread;
    else FindFloat3(&m_pSpread, "InitialDiffusionVelocity");
    if (resource.pDirectionalSpeed != nullptr) m_pDirectionalSpeed = resource.pDirectionalSpeed;
    else FindFloat(&m_pDirectionalSpeed, "SpecifiedDirectionInitialVelocity");
    if (resource.pDirection != nullptr) m_pDirection = resource.pDirection;
    else FindFloat3(&m_pDirection, "SpecifiedDirection");
    if (resource.pConeAngle != nullptr) m_pConeAngle = resource.pConeAngle;
    else FindFloat(&m_pConeAngle, "SpecifiedDirectionDispersionAngle");
    const u8* pIsWorldDirection = resource.pIsWorldDirection;
    if (pIsWorldDirection == nullptr) FindBool(&pIsWorldDirection, "IsApplyingInWorldCoordinatesEnabled");
    m_IsWorldDirection = *pIsWorldDirection;
    if (resource.pRandom != nullptr) m_pRandomPercent = resource.pRandom;
    else FindFloat(&m_pRandomPercent, "InitialVelocityRandom");
    return true;
}

void StartingVelocityModule::OnAttributeBind(AttributeBindInfo& info) {
    m_VelocityAttribute = info.pEmitter->GetDirectionAttribute();
}

bool InheritVelocityModule::OnStart(ModuleStartInfo& info) {
    const auto& resource = static_cast<const InheritVelocityResource&>(*GetResource());
    if (resource.pRate != nullptr) m_pRate = resource.pRate;
    else FindFloat(&m_pRate, "InheritedEmitterVelocityRatio");
    if (resource.pMaxSpeed != nullptr) m_pMaxSpeed = resource.pMaxSpeed;
    else FindFloat(&m_pMaxSpeed, "MaxInheritedEmitterVelocity");
    return true;
}

void InheritVelocityModule::OnAttributeBind(AttributeBindInfo& info) {
    m_VelocityAttribute = info.pEmitter->GetDirectionAttribute();
}

void InheritVelocityModule::OnCalcBegin(f32 step, ModuleCalcBeginInfo& info) {
    m_Step = info.pEmitter->GetTimeSinceCopy();
}

// f_81288f30: whether it fades anything
bool FadeOutModule::OnInit(ModuleInitInfo& info) {
    const auto& resource = static_cast<const FadeOutResource&>(*GetResource());
    const s32* pAlphaType = resource.pAlphaFadeOutType;
    if (pAlphaType == nullptr) FindInt(&pAlphaType, "AlphaFadeOutType");
    m_AlphaFadeOutType = *pAlphaType;
    const s32* pScaleType = resource.pScaleFadeOutType;
    if (pScaleType == nullptr) FindInt(&pScaleType, "ScaleFadeOutType");
    m_ScaleFadeOutType = *pScaleType;
    *info.pIsEmissionStopped = m_AlphaFadeOutType != 0 || m_ScaleFadeOutType != 0 ? 1 : 0;
    return true;
}

// f_81289020
bool FadeOutModule::OnStart(ModuleStartInfo&) {
    const auto& resource = static_cast<const FadeOutResource&>(*GetResource());
    const s32* pTime = resource.pFadeOutTime;
    if (pTime == nullptr) FindInt(&pTime, "FadeOutTime");
    m_FadeOutTime = static_cast<f32>(*pTime);
    const u8* pIsStopping = resource.pIsStoppingEmission;
    if (pIsStopping == nullptr) FindBool(&pIsStopping, "IsStoppingEmissionEnabled");
    m_IsStoppingEmission = *pIsStopping;
    return true;
}

// f_812890f0: once the emitter stops, it may emit no more, and its fade scale goes to 0 over the fade time
void FadeOutModule::OnCalc(f32 step, ModuleCalcInfo& info) {
    Emitter& emitter = *info.pEmitter;
    if (!emitter.IsStopping()) return;
    if (m_IsStoppingEmission == 1) *const_cast<u8*>(info.pIsEmissionEnabled) = 0;
    if (!emitter.IsEmissionStopped()) return;
    if (m_FadeOutTime <= 0.0f) *info.pFadeScale = 0.0f;
    else *info.pFadeScale = *info.pFadeScale - step / m_FadeOutTime;
    if (*info.pFadeScale <= 1.1920929e-07f) emitter.Finish();
}

// The module's random numbers become the emitter's
bool RandomnessModule::OnCreate(ModuleResource&, ModuleCreateInfo& info) {
    const auto& resource = static_cast<const RandomnessResource&>(*GetResource());
    if (resource.pRandomType != nullptr) m_pRandomType = resource.pRandomType;
    else FindInt(&m_pRandomType, "RandomType");
    switch (*m_pRandomType) {
    case RandomType_System:
        m_Seed = info.pContext->random.GetU32Below(~0u);
        ounce::StableVfxModuleSeed(info.pEmitterSet, &m_Seed);   // DEVIATION(rand-vfx-seeds)
        break;
    case RandomType_Set:
        m_Seed = info.pEmitterSet->GetRandomSeed();
        break;
    case RandomType_Fixed: {
        const s32* pSeed = resource.pSeed;
        if (pSeed == nullptr) FindInt(&pSeed, "RandomSeed");
        m_Seed = static_cast<u32>(*pSeed);
        break;
    }
    default:
        engine::Fatal("vfx: RandomnessModule::OnCreate: an unknown random type");
        std::abort();
    }
    m_Random.Seed(m_Seed);
    info.pEmitter->SetRandom(&m_Random);
    return true;
}

// The emitter's own four random numbers
bool RandomnessModule::OnStart(ModuleStartInfo& info) {
    for (const char* pName :
         {"EmitterRandomValueX", "EmitterRandomValueY", "EmitterRandomValueZ", "EmitterRandomValueW"}) {
        f32* pValue = nullptr;
        FindWritableFloat(&pValue, pName);
        *pValue = m_Random.GetF32();
    }
    return true;
}

void RandomnessModule::OnAttributeBind(AttributeBindInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    m_ValueAttributes[0] = emitter.GetRandom0Attribute();
    m_ValueAttributes[1] = emitter.GetRandom1Attribute();
    m_ValueAttributes[2] = emitter.GetRandom2Attribute();
    m_ValueAttributes[3] = emitter.GetRandom3Attribute();
}

namespace {

// A value the resource finds once (Found: it, NotFound: null; else unchanged)
template <typename T, typename Fn>
void CacheOptional(ModuleResource& resource, const T** ppOut, std::string_view name, Fn findFn) {
    const T* pFound = nullptr;
    const FindResult result = (resource.*findFn)(&pFound, name);
    if (result == FindResult::Found) *ppOut = pFound;
    else if (result == FindResult::NotFound) *ppOut = nullptr;
}

}  // namespace

bool EmissionTimeBasedResource::OnInit(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(*this, &pDuration, "EmissionDuration", &ModuleResource::FindInt);
    CacheOptional(*this, &pInterval, "EmissionInterval", &ModuleResource::FindInt);
    CacheOptional(*this, &pStartFrame, "StartFrame", &ModuleResource::FindInt);
    CacheOptional(*this, &pRandomInterval, "RandomEmissionInterval", &ModuleResource::FindInt);
    CacheOptional(*this, &pIsOneTime, "IsOneTimeEnabled", &ModuleResource::FindBool);
    CacheOptional(*this, &pRate, "EmissionRate", &ModuleResource::FindFloat);
    CacheOptional(*this, &pRateRandom, "EmissionRateRandom", &ModuleResource::FindFloat);

    // f_8128ad20: the rest
    rateId = CalcChannelId("EmissionRate");
    const u8* pOneTime = pIsOneTime;
    if (pOneTime == nullptr && FindBool(&pOneTime, "IsOneTimeEnabled") != FindResult::Found) return false;
    *info.pIsEndless &= *pOneTime;
    // The ranges: the owner's channel, else the emitters' channel of that name
    const AttributeLayout& layout = GetOwner()->pState->emitterLayout;
    if (FindFloatChannel(&rateRange, "EmissionRate") != FindResult::Found) {
        for (s32 i = 0; i < layout.count; ++i) {
            if (layout[i]->id == rateId) ReadFloatRange(rateRange.range, *layout[i]);
        }
    }
    if (FindIntChannel(&intervalRange, "EmissionInterval") != FindResult::Found) {
        const u64 intervalId = CalcChannelId("EmissionInterval");
        for (s32 i = 0; i < layout.count; ++i) {
            if (layout[i]->id == intervalId) ReadIntRange(intervalRange.range, *layout[i]);
        }
    }
    return GetOwner()->FindBool(&pIsInfiniteLifespan, "ParticleLifetime/IsInfiniteLifespanEnabled") == FindResult::Found;
}

// Two batches, and a batch for every emission a particle lives through (or the emission lasts)
s32 EmissionTimeBasedResource::CalcMaxParticleCount(const MaxParticleArgs& args) const {
    const f32 rate = args.isRateIgnored != 0 ? 1.0f : rateRange.range[0];
    const s32 duration = *pDuration;
    const f32 interval = static_cast<f32>(intervalRange.range[1]);
    const s32 durationEmissions = CeilToInt((duration == 0 ? 1.0f : static_cast<f32>(duration)) / interval);
    const s32 lifespanEmissions = CeilToInt(static_cast<f32>(args.lifespan) / interval);
    const u8 isOneTime = *pIsOneTime;
    const bool isLimitedByDuration =
        (((*pIsInfiniteLifespan & isOneTime) | (isOneTime & (durationEmissions < lifespanEmissions ? 1 : 0))) & 1) != 0;
    const s32 emissions = isLimitedByDuration ? durationEmissions : lifespanEmissions;
    return TruncateToInt(nn::util::math::fma(nn::util::math::ceil(rate), 2.0f, nn::util::math::ceil(rate * static_cast<f32>(emissions))));
}

bool EmissionDistanceBasedResource::OnInit(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(*this, &pMaxParticleCount, "MaxEmissionParticleCount", &ModuleResource::FindInt);
    CacheOptional(*this, &pDuration, "EmissionDuration", &ModuleResource::FindInt);
    CacheOptional(*this, &pStartFrame, "StartFrame", &ModuleResource::FindInt);
    CacheOptional(*this, &pIsOneTime, "IsOneTimeEnabled", &ModuleResource::FindBool);
    CacheOptional(*this, &pInterval, "EmissionInterval", &ModuleResource::FindFloat);
    CacheOptional(*this, &pMaxDelta, "MaxDeltaDistance", &ModuleResource::FindFloat);
    CacheOptional(*this, &pMinDelta, "MinDeltaDistance", &ModuleResource::FindFloat);
    CacheOptional(*this, &pCutOff, "CutOffThreshold", &ModuleResource::FindFloat);
    // f_81289f80: one time or not decides whether its owner ends
    const u8* pOneTime = pIsOneTime;
    if (pOneTime == nullptr && FindBool(&pOneTime, "IsOneTimeEnabled") != FindResult::Found) return false;
    *info.pIsEndless &= *pOneTime;
    return true;
}

bool LifetimeResource::OnInit(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(*this, &pIsInfinite, "IsInfiniteLifespanEnabled", &ModuleResource::FindBool);
    CacheOptional(*this, &pRandom, "LifespanRandom", &ModuleResource::FindFloat);
    lifespanId = CalcChannelId("ParticleLifespan");
    if (pIsInfinite != nullptr && info.pIsEndlessIgnored != nullptr) *info.pIsEndlessIgnored |= *pIsInfinite;
    return true;
}

bool StartingVelocityResource::OnInit(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(*this, &pIsWorldDirection, "IsApplyingInWorldCoordinatesEnabled", &ModuleResource::FindBool);
    CacheOptional(*this, &pOutwardSpeed, "AllDirectionInitialVelocity", &ModuleResource::FindFloat);
    CacheOptional(*this, &pHorizontalSpeed, "YAxisInitialDiffusionVelocity", &ModuleResource::FindFloat);
    CacheOptional(*this, &pDirectionalSpeed, "SpecifiedDirectionInitialVelocity", &ModuleResource::FindFloat);
    CacheOptional(*this, &pConeAngle, "SpecifiedDirectionDispersionAngle", &ModuleResource::FindFloat);
    CacheOptional(*this, &pRandom, "InitialVelocityRandom", &ModuleResource::FindFloat);
    CacheOptional(*this, &pDirection, "SpecifiedDirection", &ModuleResource::FindFloat3);
    CacheOptional(*this, &pSpread, "InitialDiffusionVelocity", &ModuleResource::FindFloat3);
    return true;
}

bool InheritVelocityResource::OnInit(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(*this, &pRate, "InheritedEmitterVelocityRatio", &ModuleResource::FindFloat);
    CacheOptional(*this, &pMaxSpeed, "MaxInheritedEmitterVelocity", &ModuleResource::FindFloat);
    return true;
}

// f_81288c60, then: a fade out that changes something and lasts under a frame makes a stop finish the emitter
bool FadeOutResource::OnInit(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(*this, &pAlphaFadeOutType, "AlphaFadeOutType", &ModuleResource::FindInt);
    CacheOptional(*this, &pScaleFadeOutType, "ScaleFadeOutType", &ModuleResource::FindInt);
    CacheOptional(*this, &pFadeOutTime, "FadeOutTime", &ModuleResource::FindInt);
    CacheOptional(*this, &pIsStoppingEmission, "IsStoppingEmissionEnabled", &ModuleResource::FindBool);
    if (info.pIsFinishedByStop != nullptr && pAlphaFadeOutType != nullptr && pScaleFadeOutType != nullptr &&
        pFadeOutTime != nullptr && (*pAlphaFadeOutType != 0 || *pScaleFadeOutType != 0)) {
        *info.pIsFinishedByStop = *pFadeOutTime < 1 ? 1 : 0;
    }
    return true;
}

bool RandomnessResource::OnInit(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(*this, &pRandomType, "RandomType", &ModuleResource::FindInt);
    CacheOptional(*this, &pSeed, "RandomSeed", &ModuleResource::FindInt);
    return true;
}

}  // namespace nn::vfx
