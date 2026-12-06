#include "nn/vfx/vfx_StatefulModules.h"

#include <algorithm>
#include <cmath>

#include "nn/util/util_Matrix.h"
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

template <typename T, typename Fn>
void CacheOptional(EmitterOwner* pOwner, const T** ppOut, const char* pName, Fn fn) {
    if (pOwner != nullptr) (pOwner->*fn)(ppOut, pName);
}

}  // namespace

// --- RandomEmissionPositionResource ---

bool RandomEmissionPositionResource::Init(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(info.pOwner, &pRandomPositionRadius, "RandomEmissionPositionRadius", &ValueSource::FindFloat);
    return true;
}

// --- FadeInResource / FadeInModule ---

bool FadeInResource::Init(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(info.pOwner, &pAlphaFadeInType, "AlphaFadeInType", &ValueSource::FindInt);
    CacheOptional(info.pOwner, &pScaleFadeInType, "ScaleFadeInType", &ValueSource::FindInt);
    CacheOptional(info.pOwner, &pFadeInTime, "FadeInTime", &ValueSource::FindFloat);
    return true;
}

bool FadeInModule::OnStart(ModuleStartInfo&) {
    const auto& res = static_cast<const FadeInResource&>(*GetResource());
    m_pAlphaFadeInType = res.pAlphaFadeInType;
    if (m_pAlphaFadeInType == nullptr) FindInt(&m_pAlphaFadeInType, "AlphaFadeInType");
    m_pScaleFadeInType = res.pScaleFadeInType;
    if (m_pScaleFadeInType == nullptr) FindInt(&m_pScaleFadeInType, "ScaleFadeInType");
    m_pFadeInTime = res.pFadeInTime;
    if (m_pFadeInTime == nullptr) FindFloat(&m_pFadeInTime, "FadeInTime");
    return m_pAlphaFadeInType != nullptr && m_pScaleFadeInType != nullptr && m_pFadeInTime != nullptr;
}

void FadeInModule::OnCalc(f32, ModuleCalcInfo& info) {
    if (!info.pEmitter->IsFadingIn() || info.pFadeValue == nullptr || m_pFadeInTime == nullptr) return;
    if (*m_pFadeInTime <= 0.0f) {
        *info.pFadeValue = 1.0f;
        return;
    }
    *info.pFadeValue = std::min(1.0f, info.pEmitter->GetTime() / (*m_pFadeInTime));
}

// --- GravityResource / GravityModule ---

bool GravityResource::Init(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(info.pOwner, &pIsWorldCoordinates, "IsApplyingInWorldCoordinatesEnabled", &ValueSource::FindBool);
    CacheOptional(info.pOwner, &pGravity, "Gravity", &ValueSource::FindFloat);
    CacheOptional(info.pOwner, &pAirResistance, "AirResistance", &ValueSource::FindFloat);
    CacheOptional(info.pOwner, &pGravityDirection, "GravityDirection", &ValueSource::FindFloat3);
    return true;
}

bool GravityModule::OnStart(ModuleStartInfo&) {
    const auto& res = static_cast<const GravityResource&>(*GetResource());
    const u8* pWorld = res.pIsWorldCoordinates;
    if (pWorld == nullptr) FindBool(&pWorld, "IsApplyingInWorldCoordinatesEnabled");
    m_pGravity = res.pGravity;
    if (m_pGravity == nullptr) FindFloat(&m_pGravity, "Gravity");
    m_pAirResistance = res.pAirResistance;
    if (m_pAirResistance == nullptr) FindFloat(&m_pAirResistance, "AirResistance");
    m_pGravityDirection = res.pGravityDirection;
    if (m_pGravityDirection == nullptr) FindFloat3(&m_pGravityDirection, "GravityDirection");
    if (!pWorld || !m_pGravity || !m_pAirResistance || !m_pGravityDirection) return false;
    m_IsWorldCoordinates = *pWorld != 0;
    return true;
}

void GravityModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    nn::util::Float3 pos = particle.pCpuSlot->position;
    nn::util::Float3 vel = particle.pCpuSlot->velocity;
    const f32 g = *m_pGravity;
    const f32 air = *m_pAirResistance;
    nn::util::Float3 dir = *m_pGravityDirection;
    if (m_IsWorldCoordinates) {
        const nn::util::MatrixColumnMajor4x3f& m = info.pEmitter->GetSetMatrix();
        dir = TransformVec3(m, dir);
    }
    const f32 damp = std::max(0.0f, 1.0f - air * step);
    vel.x = vel.x * damp + dir.x * g * step;
    vel.y = vel.y * damp + dir.y * g * step;
    vel.z = vel.z * damp + dir.z * g * step;
    pos.x += vel.x * step;
    pos.y += vel.y * step;
    pos.z += vel.z * step;
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), pos);
    particle.SetFloat3(info.pEmitter->GetDirectionAttribute(), vel);
}

// --- VelocityDeltaResource / VelocityDeltaModule ---

bool VelocityDeltaResource::Init(const char*, ModuleResourceInitInfo& info) {
    if (info.pOwner != nullptr) {
        velocityDeltaId = info.pOwner->CalcChannelId("ParticleVelocityDelta");
    }
    return true;
}

bool VelocityDeltaModule::OnStart(ModuleStartInfo&) { return true; }

void VelocityDeltaModule::OnAttributeBind(AttributeBindInfo& info) {
    const auto& res = static_cast<const VelocityDeltaResource&>(*GetResource());
    if (info.pAttributes != nullptr && res.velocityDeltaId != 0) {
        info.pAttributes->FindChannel(&m_VelocityDeltaAttr, res.velocityDeltaId, AttributeType_Float3, 1);
    }
}

void VelocityDeltaModule::OnParticleCalc(f32, ParticleAccessor& particle, ParticleCalcInfo& info) {
    const f32 age = info.pEmitter->GetTime() - particle.pLifeSlot->birthTime;
    if (age < 1.0f) {
        particle.SetFloat3(m_VelocityDeltaAttr, {0.0f, 0.0f, 0.0f});
        return;
    }
    const nn::util::Float3 vel = particle.pCpuSlot->velocity;
    const nn::util::Float3& prev = info.velocity;
    particle.SetFloat3(m_VelocityDeltaAttr, {vel.x - prev.x, vel.y - prev.y, vel.z - prev.z});
}

// --- FluctuationResource / FluctuationModule ---

bool FluctuationResource::Init(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(info.pOwner, &pFundamentalPeriod, "FundamentalPeriod", &ValueSource::FindFloat);
    CacheOptional(info.pOwner, &pIsAirResistanceEnabled, "IsAirResistanceEnabled", &ValueSource::FindBool);
    CacheOptional(info.pOwner, &pSpeed, "Speed", &ValueSource::FindFloat);
    CacheOptional(info.pOwner, &pDistribution, "Distribution", &ValueSource::FindFloat);
    CacheOptional(info.pOwner, &pNoiseStrength, "NoiseStrength", &ValueSource::FindFloat);
    return true;
}

bool FluctuationModule::OnStart(ModuleStartInfo&) {
    const auto& res = static_cast<const FluctuationResource&>(*GetResource());
    m_pSpeed = res.pSpeed;
    if (m_pSpeed == nullptr) FindFloat(&m_pSpeed, "Speed");
    m_pNoiseStrength = res.pNoiseStrength;
    if (m_pNoiseStrength == nullptr) FindFloat(&m_pNoiseStrength, "NoiseStrength");
    return m_pSpeed != nullptr && m_pNoiseStrength != nullptr;
}

void FluctuationModule::OnParticleCalc(f32 step, ParticleAccessor& particle, ParticleCalcInfo& info) {
    const f32 t = info.pEmitter->GetTime() * (*m_pSpeed) + particle.pCpuSlot->random0 * 6.2831853f;
    const f32 s = (*m_pNoiseStrength) * step;
    nn::util::Float3 pos = particle.pCpuSlot->position;
    pos.x += std::sin(t) * s;
    pos.y += std::cos(t * 1.3f) * s;
    pos.z += std::sin(t * 0.7f) * s;
    particle.SetFloat3(info.pEmitter->GetPositionAttribute(), pos);
}

// --- EmissionDivideResource ---

bool EmissionDivideResource::Init(const char*, ModuleResourceInitInfo& info) {
    CacheOptional(info.pOwner, &pEmissionType, "EmitterEmissionType", &ValueSource::FindInt);
    if (pEmissionType == nullptr) {
        CacheOptional(info.pOwner, &pEmissionType, "EmitterDivide64EmissionType", &ValueSource::FindInt);
    }
    CacheOptional(info.pOwner, &pDivisionNum, "EmitterDivideNum", &ValueSource::FindInt);
    if (pDivisionNum == nullptr) {
        CacheOptional(info.pOwner, &pDivisionNum, "EmitterDivisionNum", &ValueSource::FindInt);
    }
    if (pDivisionNum == nullptr) {
        CacheOptional(info.pOwner, &pDivisionNum, "EmitterDivisionNumType", &ValueSource::FindInt);
    }
    return true;
}

bool EmissionDivideModule::OnStart(ModuleStartInfo&) {
    const auto& res = static_cast<const EmissionDivideResource&>(*GetResource());
    m_EmissionType = res.pEmissionType != nullptr ? *res.pEmissionType : 0;
    m_DivisionNum = (res.pDivisionNum != nullptr && *res.pDivisionNum > 0) ? *res.pDivisionNum : 1;
    m_Index = 0;
    FindFloat3(&m_pScale, "EmitterScale");
    FindFloat(&m_pRandomRadius, "RandomRadius");
    return true;
}

s32 EmissionDivideModule::ModifyEmitCount(EmitBatchInfo&, s32 count) {
    return (m_EmissionType == 0 && m_DivisionNum > 0) ? count * m_DivisionNum : count;
}

bool EmissionDivideModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                       EmitShapeInfo& info) {
    const s32 n = m_DivisionNum > 0 ? m_DivisionNum : 1;
    s32 idx = m_Index;
    if (m_EmissionType == 1 && info.pRandom != nullptr) {
        idx = static_cast<s32>(info.pRandom->GetF32() * static_cast<f32>(n)) % n;
    } else {
        m_Index = (m_Index + 1) % n;
    }

    nn::util::Float3 pt{0.0f, 1.0f, 0.0f};
    if (m_Kind == DivideShapeKind::Divide16) {
        const f32 t = n > 1 ? (static_cast<f32>(idx) / static_cast<f32>(n - 1)) - 0.5f : 0.0f;
        pt = {0.0f, 0.0f, t};
    } else if (m_Kind == DivideShapeKind::DivideCircle) {
        const f32 angle = (6.2831853f * static_cast<f32>(idx)) / static_cast<f32>(n);
        pt = {std::sin(angle), 0.0f, std::cos(angle)};
    } else {
        // Fibonacci sphere distribution matching f_81464bc0 / f_81464ec0
        const f32 y = 1.0f - (2.0f * (static_cast<f32>(idx) + 0.5f)) / static_cast<f32>(n);
        const f32 r = std::sqrt(std::max(1.0f - y * y, 0.0f));
        const f32 phi = static_cast<f32>(idx) * 2.39996323f;
        pt = {std::cos(phi) * r, y, std::sin(phi) * r};
    }

    const nn::util::Float3 scale = m_pScale != nullptr ? *m_pScale : nn::util::Float3{1.0f, 1.0f, 1.0f};
    nn::util::Float3 pos{pt.x * scale.x, pt.y * scale.y, pt.z * scale.z};
    if (m_pRandomRadius != nullptr && *m_pRandomRadius != 0.0f && info.pRandom != nullptr) {
        const f32 u = info.pRandom->GetF32() * 6.2831853f;
        const f32 r = *m_pRandomRadius * info.pRandom->GetF32();
        pos.x += std::cos(u) * r;
        pos.z += std::sin(u) * r;
    }
    *pOutPosition = pos;

    nn::util::Float3 dir = m_Kind == DivideShapeKind::Divide16 ? nn::util::Float3{0.0f, 0.0f, 1.0f} : pt;
    const f32 len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (len > 1e-6f) {
        dir.x /= len;
        dir.y /= len;
        dir.z /= len;
    } else {
        dir = {0.0f, 1.0f, 0.0f};
    }
    *pOutDirection = dir;
    return true;
}

// --- EmitterEventModule ---

bool EmitterEventModule::OnStart(ModuleStartInfo&) {
    const s32* pType = nullptr;
    FindInt(&pType, "EmitterEmissionType");
    m_EmissionType = pType != nullptr ? *pType : 0;
    FindFloat3(&m_pScale, "EmitterScale");
    FindFloat(&m_pRandomOffset, "RandomOffset");
    return true;
}

bool EmitterEventModule::OnEmitShape(nn::util::Float3* pOutPosition, nn::util::Float3* pOutDirection,
                                     EmitShapeInfo& info) {
    nn::util::Float3 pos{0.0f, 0.0f, 0.0f};
    if (m_pRandomOffset != nullptr && *m_pRandomOffset != 0.0f && info.pRandom != nullptr) {
        const f32 a = info.pRandom->GetF32() * 6.2831853f;
        pos.x = std::cos(a) * (*m_pRandomOffset);
        pos.z = std::sin(a) * (*m_pRandomOffset);
    }
    if (m_pScale != nullptr) {
        pos.x *= m_pScale->x;
        pos.y *= m_pScale->y;
        pos.z *= m_pScale->z;
    }
    *pOutPosition = pos;
    *pOutDirection = {0.0f, 1.0f, 0.0f};
    return true;
}

}  // namespace nn::vfx
